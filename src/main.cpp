#include <epublint/epublint.hpp>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace {
using namespace std::string_view_literals;
using Strings = std::vector<std::string>;
namespace fs = std::filesystem;

constexpr auto usage = R"(Usage: epublint [options] FILE.epub [FILE.epub ...]
  --json PATH    Write a report to PATH. Use - for standard output.
                 Multiple files produce one JSON object per line in input order.
  --quiet        Suppress the human-readable report.
  --jobs N       Validate up to N books concurrently (default 1, maximum 64).
  --incremental  Reuse summaries across successive versions of one book.
  --directory    Check unpacked folders. ZIP integrity requires the final EPUB.
  --dependencies Include local file relationships in the JSON report.
  --excerpts     Include short source lines (may expose book text in JSON).
  --accessibility  Also check accessibility markup and list questions for review.
  --language LANG  Add repair suggestions in German (de), Spanish (es) or French (fr).
  --stats        Print time and reused resource count to standard error.
  --version      Print the version.
  --help         Show this help.
  --             End options.

Exit 0 for no errors, 1 for findings at error or fatal level, 2 for a tool failure.
)";

std::string safe(std::string_view s) {
    // Keep ordinary RTL text intact. Make direction controls and Unicode
    // line separators visible so book text cannot rearrange the report.
    std::string out;
    for (size_t i = 0; i < s.size();) {
        auto c = static_cast<unsigned char>(s[i++]);
        if (c < 32 || c == 127) {
            out += c == '\t' ? ' ' : '?';
            continue;
        }
        unsigned point = 0;
        if ((c == 0xc2 || c == 0xd8) && i < s.size()) {
            auto b = static_cast<unsigned char>(s[i]);
            if ((c == 0xc2 && b >= 0x80 && b <= 0x9f) || (c == 0xd8 && b == 0x9c)) {
                point = (c == 0xc2 ? b : 0x61cu);
                ++i;
            }
        } else if (c == 0xe2 && i + 1 < s.size()) {
            auto b = static_cast<unsigned char>(s[i]);
            auto d = static_cast<unsigned char>(s[i + 1]);
            if ((b == 0x80 && (d == 0x8e || d == 0x8f || (d >= 0xa8 && d <= 0xae))) ||
                (b == 0x81 && d >= 0xa6 && d <= 0xa9)) {
                point = 0x2000u + ((b & 63u) << 6) + (d & 63u);
                i += 2;
            }
        }
        if (!point)
            out += char(c);
        else {
            out += "\\u";
            for (int shift : {12, 8, 4, 0}) out += "0123456789ABCDEF"[(point >> shift) & 15];
        }
    }
    return out;
}

fs::path utf8_path(const std::string& s) {
    return fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

int error(const char* message) {
    std::cerr << "epublint: " << message << '\n';
    return 2;
}

struct Options {
    Strings files;
    std::string json, language;
    uint32_t flags = 0;
    unsigned jobs = 1;
    bool quiet = false, incremental = false, stats = false, directory = false;
};

int parse(const Strings& args, Options& o) {
    bool flags = true;
    for (size_t i = 1; i < args.size(); ++i) {
        auto& a = args[i];
        if (!flags || !a.starts_with('-')) {
            o.files.push_back(a);
            continue;
        }
        if (a == "--")
            flags = false;
        else if (a == "--version") {
            std::cout << "EPUBLint " << epublint_version() << '\n';
            return 0;
        } else if (a == "--help" || a == "-h") {
            std::cout << usage;
            return 0;
        } else if (a == "--quiet" || a == "-q")
            o.quiet = true;
        else if (a == "--excerpts")
            o.flags |= EPUBLINT_EXCERPTS;
        else if (a == "--accessibility")
            o.flags |= EPUBLINT_ACCESSIBILITY;
        else if (a == "--directory")
            o.directory = true;
        else if (a == "--dependencies")
            o.flags |= EPUBLINT_DEPENDENCIES;
        else if (a == "--stats")
            o.stats = true;
        else if (a == "--incremental")
            o.incremental = true;
        else if (a == "--language") {
            if (++i == args.size() || !o.language.empty() ||
                (args[i] != "de" && args[i] != "es" && args[i] != "fr"))
                return error("Expected one --language de, es or fr.");
            o.language = args[i];
        } else if (a == "--json") {
            if (++i == args.size() || args[i].empty() || !o.json.empty())
                return error("Expected one --json PATH.");
            o.json = args[i];
        } else if (a == "--jobs" || a == "-j") {
            if (++i == args.size()) return error("Expected --jobs N.");
            const auto& n = args[i];
            auto [end, ec] = std::from_chars(n.data(), n.data() + n.size(), o.jobs);
            if (ec != std::errc{} || end != n.data() + n.size() || o.jobs < 1 || o.jobs > 64)
                return error("Job count must be between 1 and 64.");
        } else
            return error("Unknown option. See --help.");
    }
    if (o.files.empty()) return error("Expected at least one EPUB. See --help.");
    if (o.incremental && o.jobs != 1) return error("Incremental validation requires --jobs 1.");
    if ((o.flags & EPUBLINT_DEPENDENCIES) && o.json.empty())
        return error("Use --dependencies with --json PATH or --json -.");
    return -1;
}

// Creating a report in a draft would add a publication resource. Compare
// actual parent directories too, so aliases and case variations don't hide it.
bool outside_folder(const fs::path& root, const fs::path& output) {
    std::error_code ec;
    auto dir = fs::canonical(fs::absolute(output).parent_path(), ec);
    if (ec) return false;
    auto status = fs::status(root, ec);
    if (status.type() == fs::file_type::not_found) return true; // report the missing input via LINT-002
    if (ec) return false;
    for (;;) {
        if (fs::equivalent(dir, root, ec) || ec) return false;
        auto parent = dir.parent_path();
        if (dir == parent) return true;
        dir = std::move(parent);
    }
}

int execute(const Strings& args) {
    Options opts;
    if (int code = parse(args, opts); code >= 0) return code;
    std::ofstream file;
    std::ostream* json = nullptr;
    if (opts.json == "-")
        json = &std::cout;
    else if (!opts.json.empty()) {
        auto output = utf8_path(opts.json);
        if (opts.directory) {
            std::error_code ec;
            auto status = fs::symlink_status(output, ec);
            if (ec && status.type() != fs::file_type::not_found)
                return error("Cannot inspect the JSON report destination.");
            if (fs::exists(status) &&
                (!fs::is_regular_file(status) || fs::hard_link_count(output, ec) != 1))
                return error("Use a separate regular file for the report.");
        }
        for (const auto& input : opts.files) {
            if (opts.directory && !outside_folder(utf8_path(input), output))
                return error("Use an accessible report destination outside the publication folder.");
            std::error_code ec;
            if (fs::equivalent(utf8_path(input), output, ec) ||
                fs::absolute(utf8_path(input)).lexically_normal() ==
                    fs::absolute(output).lexically_normal())
                return error("A report cannot overwrite an input book.");
        }
        file.open(output, std::ios::binary | std::ios::trunc);
        if (!file) return error("Could not open the JSON output file.");
        json = &file;
    }
    int worst = 0;
    std::optional<epublint::Session> session;
    if (opts.incremental) session.emplace();
    std::atomic<size_t> next = 0;
    std::mutex output;
    std::condition_variable changed;
    size_t turn = 0;
    auto worker = [&] {
        for (;;) {
            auto i = next.fetch_add(1, std::memory_order_relaxed);
            if (i >= opts.files.size()) return;
            auto& path = opts.files[i];
            auto begin = std::chrono::steady_clock::now();
            epublint::Report report(nullptr, &epublint_report_free);
            const char* payload = nullptr;
            try {
                if (opts.directory) {
                    report = session ? session->validate_directory(path.c_str(), opts.flags)
                                     : epublint::validate_directory(path.c_str(), nullptr, opts.flags);
                } else {
                    report = session ? session->validate(path.c_str(), opts.flags)
                                     : epublint::validate(path.c_str(), nullptr, opts.flags);
                }
                if (json) payload = epublint_json(report.get());
            } catch (...) {
            }
            auto elapsed =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin);
            // Each worker holds at most one report. Slow inputs cannot grow an
            // unbounded queue of completed reports behind them.
            std::unique_lock lock(output);
            changed.wait(lock, [&] { return turn == i; });
            int result = epublint_status(report.get());
            if (!report || (json && !payload))
                result = error("Unable to allocate a validation report.");
            else {
                if (json) *json << payload << '\n';
                if (result == 2 || (!opts.quiet && json != &std::cout)) {
                    auto& stream = result == 2 ? std::cerr : std::cout;
                    stream << safe(path) << ": "
                           << (result != 2 && !epublint_complete(report.get()) ? "check incomplete"
                               : result == 0                                   ? "no errors"
                               : result == 1
                                   ? (opts.flags & EPUBLINT_ACCESSIBILITY ? "errors in selected checks"
                                                                          : "invalid")
                                   : "failed")
                           << '\n';
                    if (result != 2 && opts.directory)
                        stream << "  Unpacked book. Check ZIP integrity after export.\n";
                    if (result != 2 && (opts.flags & EPUBLINT_ACCESSIBILITY))
                        stream << "  Accessibility checks requested. Human review is still needed.\n";
                    epublint_totals counts{};
                    if (epublint_get_totals(report.get(), &counts, sizeof counts) &&
                        counts.messages_truncated)
                        stream << "  Showing " << epublint_count(report.get()) << " of "
                               << (counts.fatal + counts.errors + counts.warnings + counts.reviews)
                               << " findings.\n";
                    epublint_finding f{};
                    for (size_t j = 0; epublint_get(report.get(), j, &f); ++j) {
                        stream << "  " << f.severity << ' ' << f.code;
                        if (*f.path) stream << ' ' << safe(f.path);
                        if (f.line) stream << ':' << f.line << ':' << f.column;
                        stream << "  " << safe(f.message) << '\n';
                        if (!opts.language.empty()) {
                            if (auto tip = epublint_advice(f.code, opts.language.c_str()))
                                stream << "    " << tip << '\n';
                        }
                        epublint_detail detail{};
                        if (epublint_get_detail(report.get(), j, &detail, sizeof detail)) {
                            if (*detail.suggestion)
                                stream << "    Possible " << (*detail.target_id ? "ID" : "archive path")
                                       << "  " << safe(detail.suggestion) << '\n';
                            if (*detail.excerpt) stream << "    | " << safe(detail.excerpt) << '\n';
                        }
                    }
                }
                if (opts.stats)
                    std::cerr << "book=" << i + 1 << " ms=" << elapsed.count()
                              << " reused=" << epublint_cache_hits(report.get()) << '\n';
            }
            worst = std::max(worst, result);
            ++turn;
            lock.unlock();
            changed.notify_all();
        }
    };
    // Let the calling thread share the work. Some Apple SDKs with C++23
    // support still lack jthread. A partial pool is sufficient if the OS
    // cannot start another thread.
    const size_t count = std::min<size_t>(opts.jobs, opts.files.size());
    std::vector<std::thread> workers;
    workers.reserve(count - 1);
    for (size_t i = 1; i < count; ++i) {
        try {
            workers.emplace_back(worker);
        } catch (...) {
            break;
        }
    }
    worker();
    for (auto& thread : workers) thread.join();
    if (json && !json->flush()) return error("Could not write the JSON report.");
    if (file.is_open()) {
        file.close();
        if (file.fail()) return error("Could not close the JSON report.");
    }
    return worst;
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) try {
    Strings args;
    for (int i = 0; i < argc; ++i) {
        auto value = fs::path(argv[i]).u8string();
        args.emplace_back(reinterpret_cast<const char*>(value.data()), value.size());
    }
    return execute(args);
#else
int main(int argc, char** argv) try {
    return execute(Strings(argv, argv + argc));
#endif
} catch (...) {
    return error("Unexpected command-line failure.");
}
