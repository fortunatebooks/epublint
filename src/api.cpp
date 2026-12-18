#include <epublint/epublint.h>
#include "resources.hpp"
#include <filesystem>
#include "book.hpp"
#include <new>

struct epublint_session {
    lint::Cache cache;
};

struct epublint_report : lint::Report {};

namespace {
template <class F>
epublint_report* run(epublint_session* session, uint32_t flags, F make_input,
                     const char* loose = nullptr) noexcept {
    try {
        auto result = std::make_unique<epublint_report>();
        try {
            result->loose_input = loose;
            const auto unknown =
                flags & ~uint32_t(EPUBLINT_EXCERPTS | EPUBLINT_ACCESSIBILITY | EPUBLINT_DEPENDENCIES);
            result->accessibility = !unknown && (flags & EPUBLINT_ACCESSIBILITY);
            result->coverage.configure(loose != nullptr, result->accessibility);
            if (unknown) throw lint::Stop{"LINT-002", "Unsupported validation flags."};
            result->excerpts = (flags & EPUBLINT_EXCERPTS) != 0;
            if (flags & EPUBLINT_DEPENDENCIES)
                result->dependencies = std::make_unique<lint::Dependencies>();
            auto source = make_input();
            lint::validate(source, *result, session ? &session->cache : nullptr);
        } catch (const std::filesystem::filesystem_error&) {
            result->failure = true;
            result->stopped({"LINT-002", "Cannot read the publication directory."});
            if (result->dependencies) result->dependencies->truncated = true;
            if (session) session->cache = {};
        } catch (const lint::Stop& e) {
            result->failure = lint::View(e.code) == "LINT-002";
            result->stopped(e);
            if (result->dependencies) result->dependencies->truncated = true;
            if (session) session->cache = {};
        }
        if (result->dependencies) {
            if (!result->complete()) result->dependencies->truncated = true;
            result->dependencies->finish();
        }
        return result.release();
    } catch (...) {
        if (session) session->cache.resources.clear();
        return nullptr;
    }
}
} // namespace

extern "C" {
uint32_t epublint_abi_version(void) {
    return EPUBLINT_ABI_VERSION;
}

const char* epublint_version(void) {
    return EPUBLINT_VERSION;
}

epublint_session* epublint_session_new(void) {
    try {
        return new epublint_session{};
    } catch (...) {
        return nullptr;
    }
}

void epublint_session_reset(epublint_session* session) {
    if (session) session->cache = {};
}

void epublint_session_free(epublint_session* session) {
    delete session;
}

epublint_report* epublint_validate_file(epublint_session* session, const char* path) {
    return epublint_validate_file_ex(session, path, 0);
}

epublint_report* epublint_validate_file_ex(epublint_session* session, const char* path, uint32_t flags) {
    return run(session, flags, [&] { return lint::Input(path); });
}

epublint_report* epublint_validate_bytes(epublint_session* session, const void* data, size_t size) {
    return epublint_validate_bytes_ex(session, data, size, 0);
}

epublint_report* epublint_validate_bytes_ex(epublint_session* session, const void* data, size_t size,
                                            uint32_t flags) {
    return run(session, flags, [&] {
        if (!data && size) throw lint::Stop{"LINT-002", "Null input with nonzero length."};
        return lint::Input(size ? lint::View(static_cast<const char*>(data), size) : lint::View{});
    });
}

epublint_report* epublint_validate_resources(epublint_session* session, const epublint_resource* resources,
                                             size_t count, uint32_t flags) {
    return run(
        session, flags, [&] { return lint::Input(std::make_shared<lint::Resources>(resources, count)); },
        "resources");
}

epublint_report* epublint_validate_directory(epublint_session* session, const char* directory,
                                             uint32_t flags) {
    return run(
        session, flags, [&] { return lint::Input(std::make_shared<lint::Resources>(directory)); },
        "directory");
}

size_t epublint_dependency_count(const epublint_report* report) {
    return report && report->dependencies ? report->dependencies->links.size() : 0;
}

int epublint_dependency(const epublint_report* report, size_t index, const char** source,
                        const char** target) {
    if (!source || !target || index >= epublint_dependency_count(report)) return 0;
    auto& deps = *report->dependencies;
    auto [from, to] = deps.links[index];
    *source = deps.paths[from]->c_str();
    *target = deps.paths[to]->c_str();
    return 1;
}

int epublint_dependencies_truncated(const epublint_report* report) {
    return report && report->dependencies && report->dependencies->truncated;
}

int epublint_status(const epublint_report* report) {
    return report ? report->status() : EPUBLINT_FAILURE;
}

int epublint_complete(const epublint_report* report) {
    return report && report->complete();
}

const char* epublint_check_state(const epublint_report* report, const char* name) {
    return report && name ? report->coverage.lookup(name) : nullptr;
}

int epublint_get_totals(const epublint_report* report, epublint_totals* out, size_t out_size) {
    if (!report || !out || out_size != sizeof(*out)) return 0;
    const auto& n = report->totals;
    *out = {n[0],
            n[1],
            n[2],
            n[3],
            report->accessibility_errors,
            report->accessibility_warnings,
            report->truncated ? 1u : 0u};
    return 1;
}

const char* epublint_json(epublint_report* report) {
    try {
        return report ? report->json() : nullptr;
    } catch (...) {
        return nullptr;
    }
}

size_t epublint_count(const epublint_report* report) {
    return report ? report->issues.size() : 0;
}

int epublint_get(const epublint_report* report, size_t index, epublint_finding* out) {
    if (!report || !out || index >= report->issues.size()) return 0;
    auto& i = report->issues[index];
    *out = {i.code, lint::name(i.severity), i.text.c_str(), i.path.c_str(), i.pos.line, i.pos.column};
    return 1;
}

int epublint_get_detail(const epublint_report* report, size_t index, epublint_detail* out,
                        size_t out_size) {
    if (!report || !out || out_size != sizeof(epublint_detail) || index >= report->issues.size()) return 0;
    const auto& i = report->issues[index];
    auto tip = lint::guidance(i.code);
    *out = {i.target.c_str(),  i.fragment.c_str(), i.suggestion.c_str(),
            i.excerpt.c_str(), tip.help,           tip.reference};
    return 1;
}

uint32_t epublint_cache_hits(const epublint_report* report) {
    return report ? report->cache_hits : 0;
}

void epublint_report_free(epublint_report* report) {
    delete report;
}
}
