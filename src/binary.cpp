#include "archive.hpp"
#include "epublint_scan.h"
#include <libdeflate.h>
#include <atomic>
#include <exception>
#include <thread>

namespace lint {
namespace {
constexpr unsigned max_workers = 4;
constexpr size_t window = 256 * KiB;
// Share the helper allowance between simultaneous validations in this process.
std::atomic<unsigned> helpers{0};

struct Reader {
    Input& file;
    u64 offset;

    static int refill(void* context, unsigned char* target, size_t length) noexcept {
        auto& r = *static_cast<Reader*>(context);
        try {
            r.file.read_at(r.offset, length, target);
            r.offset += length;
            return 1;
        } catch (...) {
            // Let the ordinary reader report the error in manifest order.
            return 0;
        }
    }
};

bool verify(BinaryScan& scan, Input& file, libdeflate_decompressor* decoder, Scratch& input, char* output) {
    const auto& e = *scan.entry;
    if (!file.borrowed().empty()) {
        auto data = file.borrowed().substr(size_t(e.start), e.packed);
        return epublint_scan(decoder, data.data(), data.size(), output, window, e.size, e.crc,
                             scan.prefix.data(), nullptr);
    }
    const auto loaded = std::min<size_t>(e.packed, window);
    auto data = reinterpret_cast<unsigned char*>(input.acquire(loaded));
    Reader reader{file, e.start};
    if (!Reader::refill(&reader, data, loaded)) return false;
    epublint_input source{data, e.packed - loaded, &reader, Reader::refill};
    return epublint_scan(decoder, data, loaded, output, window, e.size, e.crc, scan.prefix.data(),
                         source.unread ? &source : nullptr);
}
} // namespace

void Archive::scan_binaries(std::span<BinaryScan> scans, const std::function<void()>& leading) {
    std::vector<BinaryScan*> queue;
    queue.reserve(scans.size());
    u64 total = 0;
    for (auto& scan : scans) {
        queue.push_back(&scan);
        total += scan.entry->size;
    }
    unsigned count = 1;
    if (total >= 4 * MiB && scans.size() > 1) {
        count = std::min({max_workers, unsigned(scans.size()), std::thread::hardware_concurrency()});
        std::sort(queue.begin(), queue.end(),
                  [](auto a, auto b) { return a->entry->size > b->entry->size; });
    }

    std::atomic<size_t> cursor{0};
    auto worker = [&]() noexcept {
        try {
            std::unique_ptr<libdeflate_decompressor, ReleaseDecoder> decoder(
                libdeflate_alloc_decompressor());
            if (!decoder) return;
            Scratch input, output;
            auto buffer = output.acquire(window);
            for (;;) {
                auto i = cursor.fetch_add(1);
                if (i >= queue.size()) return;
                auto& scan = *queue[i];
                scan.verified = verify(scan, file_, decoder.get(), input, buffer);
                if (!scan.verified) {
                    cursor = queue.size();
                    return;
                }
            }
        } catch (...) {
            // Unverified entries will be handled by the regular reader.
            cursor = queue.size();
        }
    };
    std::array<std::thread, max_workers - 1> threads;
    unsigned started = 0;
    while (started + 1 < count) {
        if (helpers.fetch_add(1) >= max_workers - 1) {
            --helpers;
            break;
        }
        try {
            threads[started] = std::thread(worker);
            ++started;
        } catch (...) {
            --helpers;
            break; // The calling thread can complete the whole queue.
        }
    }
    std::exception_ptr error;
    try {
        // Parse leading manifest items while the helpers check large assets.
        leading();
        worker();
    } catch (...) {
        cursor = queue.size();
        error = std::current_exception();
    }
    for (unsigned i = 0; i < started; ++i) threads[i].join();
    helpers -= started;
    if (error) std::rethrow_exception(error);
}
} // namespace lint
