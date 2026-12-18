// Exercise the bounded decoder directly. The validator's fallback could hide
// a decoder that failed to accelerate valid streams.
#include "epublint_scan.h"
#include <libdeflate.h>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <span>
#include <string_view>
#include <vector>

namespace {
using Bytes = std::vector<unsigned char>;

void check(bool ok, int line) {
    if (!ok) {
        std::fprintf(stderr, "Window regression at line %d\n", line);
        std::exit(1);
    }
}

#define CHECK(expr) check((expr), __LINE__)

Bytes encode(const Bytes& input, int level, int strategy) {
    z_stream z{};
    CHECK(deflateInit2(&z, level, Z_DEFLATED, -MAX_WBITS, 8, strategy) == Z_OK);
    Bytes data(deflateBound(&z, static_cast<uLong>(input.size())));
    z.next_in = const_cast<Bytef*>(input.data());
    z.avail_in = static_cast<uInt>(input.size());
    z.next_out = data.data();
    z.avail_out = static_cast<uInt>(data.size());
    CHECK(deflate(&z, Z_FINISH) == Z_STREAM_END);
    data.resize(z.total_out);
    CHECK(deflateEnd(&z) == Z_OK);
    return data;
}

void exercise(libdeflate_decompressor* decoder, const Bytes& input, int level, int strategy,
              bool expect_dense_fixed = false) {
    auto data = encode(input, level, strategy);
    if (expect_dense_fixed) {
        CHECK((data.front() & 6) == 2); // First block uses fixed Huffman codes.
        CHECK(data.size() >= input.size() - input.size() / 10);
    }
    const auto crc = static_cast<std::uint32_t>(crc32(0, input.data(), static_cast<uInt>(input.size())));
    std::array<unsigned char, 64> header{};
    Bytes out(256 * 1024);
    auto scan = [&](size_t packed, size_t size, std::uint32_t checksum) {
        return epublint_scan(decoder, data.data(), packed, out.data(), out.size(), size, checksum,
                             header.data(), nullptr);
    };
    // Run the same stream with a reusable input window. Include a refill
    // failure and both early EOF and unused trailing input.
    auto streamed = [&](size_t loaded, size_t packed, bool fail) {
        Bytes buffer(data.begin(), data.begin() + loaded);
        auto pending = std::span<const unsigned char>(data).subspan(loaded, fail ? 0 : packed - loaded);
        epublint_input source{buffer.data(), packed - loaded, &pending,
                              [](void* ctx, unsigned char* dest, size_t n) -> int {
                                  auto& left = *static_cast<std::span<const unsigned char>*>(ctx);
                                  if (left.size() < n) return 0;
                                  std::copy_n(left.data(), n, dest);
                                  left = left.subspan(n);
                                  return 1;
                              }};
        header.fill(0);
        return epublint_scan(decoder, buffer.data(), loaded, out.data(), out.size(), input.size(), crc,
                             header.data(), &source);
    };
    if (data.size() > 262144) {
        for (size_t loaded : {131072, 177777, 262144}) {
            CHECK(streamed(loaded, data.size(), false));
            CHECK(std::equal(header.begin(), header.end(), input.begin()));
            CHECK(!streamed(loaded, data.size(), true));
            CHECK(!streamed(loaded, data.size() - 1, false));
            data.push_back(0);
            CHECK(!streamed(loaded, data.size(), false));
            data.pop_back();
        }
    }
    CHECK(scan(data.size(), input.size(), crc));
    CHECK(std::equal(header.begin(), header.end(), input.begin()));
    CHECK(!scan(data.size(), input.size() + 1, crc));
    CHECK(!scan(data.size(), input.size() - 1, crc));
    CHECK(!scan(data.size(), input.size(), crc ^ 1));
    CHECK(!scan(data.size() - 1, input.size(), crc));
    data.push_back(0);
    CHECK(!scan(data.size(), input.size(), crc));
    data.pop_back();

    // XML uses a smaller output window. Compare every byte, not just its
    // checksum, and fail in the middle of a delivery before reusing the decoder.
    struct Stream {
        std::span<const unsigned char> remaining;
        size_t calls = 0;
        size_t fail_at = 0;

        static int emit(void* context, const unsigned char* chunk, size_t size) {
            auto& stream = *static_cast<Stream*>(context);
            CHECK(size && size <= stream.remaining.size());
            CHECK(std::equal(chunk, chunk + size, stream.remaining.begin()));
            stream.remaining = stream.remaining.subspan(size);
            return ++stream.calls != stream.fail_at;
        }
    } stream{input};

    epublint_output sink{&stream, Stream::emit};
    Bytes small(128 * 1024);
    auto deliver = [&](size_t packed, size_t size, std::uint32_t checksum, size_t stop = 0) {
        stream = {input, 0, stop};
        return epublint_inflate(decoder, data.data(), packed, small.data(), small.size(), size, checksum,
                                nullptr, nullptr, &sink);
    };
    CHECK(deliver(data.size(), input.size(), crc) == EPUBLINT_INFLATE_OK);
    CHECK(stream.remaining.empty());
    if (input.size() > 2 * small.size()) {
        CHECK(stream.calls >= 3);
        CHECK(deliver(data.size(), input.size(), crc, 2) == EPUBLINT_INFLATE_DAMAGED);
        CHECK(stream.calls == 2 && !stream.remaining.empty());
    }
    CHECK(deliver(data.size(), input.size(), crc ^ 1) == EPUBLINT_INFLATE_INTEGRITY);
    CHECK(deliver(data.size(), input.size() + 1, crc) == EPUBLINT_INFLATE_INTEGRITY);
    CHECK(deliver(data.size(), input.size() - 1, crc) == EPUBLINT_INFLATE_OVERSIZE);
    // The single-block fixture fits in one window. No callback may
    // observe its last bytes before the decoder accepts the stream.
    CHECK(deliver(data.size() - 1, input.size(), crc) == EPUBLINT_INFLATE_DAMAGED);
    if (input.size() == 65536) CHECK(stream.calls == 0);
    if (data.size() > 512) CHECK(deliver(data.size() - 512, input.size(), crc) == EPUBLINT_INFLATE_DAMAGED);
    CHECK(deliver(data.size() / 2, input.size(), crc) == EPUBLINT_INFLATE_DAMAGED);
    data.push_back(0);
    CHECK(deliver(data.size(), input.size(), crc) == EPUBLINT_INFLATE_TRAILING);
    if (input.size() == 65536) CHECK(stream.calls == 0);
    data.pop_back();
    // A failed windowed operation must leave an ordinary decoder usable.
    out.resize(input.size());
    CHECK(libdeflate_deflate_decompress(decoder, data.data(), data.size(), out.data(), out.size(),
                                        nullptr) == LIBDEFLATE_SUCCESS);
    CHECK(out == input);
}
} // namespace

int main() {
    std::unique_ptr<libdeflate_decompressor, decltype(&libdeflate_free_decompressor)> decoder(
        libdeflate_alloc_decompressor(), &libdeflate_free_decompressor);
    CHECK(decoder != nullptr);
    std::mt19937 rng(2026);
    Bytes data(1024 * 1024 + 11);
    for (auto& c : data) c = static_cast<unsigned char>(rng());
    exercise(decoder.get(), data, 0, Z_DEFAULT_STRATEGY);
    exercise(decoder.get(), data, 6, Z_DEFAULT_STRATEGY);
    for (size_t i = 32000; i < data.size(); ++i) data[i] = data[i - 32000];
    exercise(decoder.get(), data, 6, Z_DEFAULT_STRATEGY);
    exercise(decoder.get(), data, 9, Z_FIXED);
    for (auto& c : data) c &= 15;
    exercise(decoder.get(), data, 1, Z_HUFFMAN_ONLY);
    exercise(decoder.get(), data, 9, Z_FIXED);
    // Many eight-bit literals with occasional short or long codes. Vary
    // their position relative to input refills and the output window.
    for (size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<unsigned char>(i % 31 == 0 ? 3 : rng() % 240);
    exercise(decoder.get(), data, 6, Z_HUFFMAN_ONLY);
    exercise(decoder.get(), data, 6, Z_DEFAULT_STRATEGY);
    // Frequent pairs of a short code can take eight bits together. Those
    // table entries must never be consumed as single eight-bit literals.
    for (size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<unsigned char>(i % 32 < 2 ? 3 : rng() % 240);
    exercise(decoder.get(), data, 6, Z_HUFFMAN_ONLY);
    // A fixed block with a mix of single-byte and nine-bit literals, then
    // a copy of the preceding window that needs back-references.
    for (size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<unsigned char>(i % 2048 < 1952 ? rng() % 145 : data[i - 1952]);
    exercise(decoder.get(), data, 9, Z_FIXED, true);
    // A dynamic block with long matches. Truncate it both in the middle
    // and near the end. The sink checks every byte it receives.
    constexpr std::string_view paragraph = "<p>More text.</p>";
    for (size_t i = 0; i < data.size(); ++i) data[i] = paragraph[i % paragraph.size()];
    exercise(decoder.get(), data, 6, Z_DEFAULT_STRATEGY);
    for (size_t n : {262145, 262144, 262143, 131072, 65536}) {
        data.assign(n, 42);
        exercise(decoder.get(), data, 6, Z_DEFAULT_STRATEGY);
    }
}
