#include "archive.hpp"
#include "resources.hpp"
#ifdef EPUBLINT_WINDOWED_INFLATE
#include "epublint_scan.h"
#include <exception>
#endif
#include <libdeflate.h>
#include <utf8proc.h>
#include <zlib.h>
#include <bit>
#include <cstring>
#include <filesystem>
#include <numeric>
#ifndef _WIN32
#include <cerrno>
#include <unistd.h>
#endif

namespace lint {
namespace {
constexpr u32 u16(View s, size_t i) {
    return static_cast<unsigned char>(s[i]) | (u32(static_cast<unsigned char>(s[i + 1])) << 8);
}

constexpr u32 le32(View s, size_t i) {
    return u16(s, i) | (u16(s, i + 2) << 16);
}

constexpr u64 le64(View s, size_t i) {
    return le32(s, i) | (u64(le32(s, i + 4)) << 32);
}

[[noreturn]] void bad(const char* reason, View path = {}) {
    throw Stop{"PKG-004", reason, std::string(path)};
}

void bounds(u64 offset, u64 length, u64 total) {
    if (offset > total || length > total - offset) bad("ZIP record extends beyond its enclosing region.");
}

// Expand only those ZIP64 fields whose original slots contain the sentinel.
bool extended(View extra, u64& size, u64& compressed, u64& offset, u32& disk) {
    while (extra.size() >= 4) {
        u32 id = u16(extra, 0), n = u16(extra, 2);
        extra.remove_prefix(4);
        bounds(0, n, extra.size());
        if (id == 1) {
            auto data = extra.substr(0, n);
            for (auto* field : {&size, &compressed, &offset}) {
                if (*field != UINT32_MAX) continue;
                bounds(0, 8, data.size());
                *field = le64(data, 0);
                data.remove_prefix(8);
            }
            if (disk == UINT16_MAX) {
                bounds(0, 4, data.size());
                disk = le32(data, 0);
            }
            return true;
        }
        extra.remove_prefix(n);
    }
    if (size == UINT32_MAX || compressed == UINT32_MAX || offset == UINT32_MAX || disk == UINT16_MAX)
        bad("Missing ZIP64 extra field.");
    return false;
}

std::string folded(View path) {
    if (std::all_of(path.begin(), path.end(), [](unsigned char c) { return c < 128; }))
        return lowercase(path);
    utf8proc_uint8_t* value = nullptr;
    auto n = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(path.data()), path.size(), &value,
                          utf8proc_option_t(UTF8PROC_STABLE | UTF8PROC_COMPOSE | UTF8PROC_CASEFOLD));
    std::unique_ptr<void, decltype(&std::free)> storage(value, &std::free);
    if (n < 0) throw Stop{"PKG-027", "Invalid UTF-8 file name."};
    return std::string(reinterpret_cast<const char*>(value), size_t(n));
}

void check_path(Context c) {
    auto path = c.path;
    if (path.empty() || path.front() == '/' || path.find('\0') != View::npos ||
        path.find('\\') != View::npos || path.find("//") != View::npos)
        throw Stop{"PKG-009", "Unsafe or empty archive path.", std::string(path)};
    if (!utf8(path)) throw Stop{"PKG-027", "Invalid UTF-8 archive path."};
    if (path.size() > max_token) limit("Archive path is too long.", path);
    if (path.find(' ') != View::npos)
        c.warn("PKG-010", "Spaces in file names can cause compatibility problems.");
    for (View rest = path; !rest.empty();) {
        auto cut = rest.find('/');
        auto part = rest.substr(0, cut);
        if (part == "." || part == "..")
            throw Stop{"PKG-009", "Path traversal in archive name.", std::string(path)};
        if (part.size() > 255) c.err("PKG-009", "File name exceeds 255 UTF-8 bytes.");
        if (part.ends_with('.')) c.err("PKG-011", "File names cannot end in a period.");
        if (part.find_first_of("\"*:<>?|") != View::npos ||
            std::any_of(part.begin(), part.end(), [](unsigned char ch) { return ch < 32 || ch == 127; }))
            c.err("PKG-009", "Disallowed character in file name.");
        if (cut == View::npos) break;
        rest.remove_prefix(cut + 1);
    }
}

#ifdef EPUBLINT_WINDOWED_INFLATE
// For a long chapter with a small packed representation, feed the parser
// directly from the sliding window. No XML or CRC work needs to be repeated.
void stream_xml(libdeflate_decompressor* decoder, const Entry& e, View bytes, Scratch& scratch,
                const Archive::Consumer& sink) {
    struct Output {
        const Archive::Consumer& callback;
        std::exception_ptr pending;

        static int emit(void* p, const unsigned char* data, size_t size) noexcept {
            auto& self = *static_cast<Output*>(p);
            try {
                self.callback({reinterpret_cast<const char*>(data), size});
                return 1;
            } catch (...) {
                self.pending = std::current_exception();
                return 0;
            }
        }
    } state{sink, {}};

    epublint_output output{&state, Output::emit};
    constexpr auto capacity = 128 * KiB;
    const auto result = epublint_inflate(decoder, bytes.data(), bytes.size(), scratch.acquire(capacity),
                                         capacity, e.size, e.crc, nullptr, nullptr, &output);
    if (state.pending) std::rethrow_exception(state.pending);
    switch (result) {
    case EPUBLINT_INFLATE_OK:
        return;
    case EPUBLINT_INFLATE_OVERSIZE:
        bad("Resource exceeds its declared size.", e.path);
    case EPUBLINT_INFLATE_TRAILING:
        bad("Trailing bytes after Deflate stream.", e.path);
    case EPUBLINT_INFLATE_INTEGRITY:
        bad("ZIP size or CRC check failed.", e.path);
    case EPUBLINT_INFLATE_DAMAGED:
        bad("Damaged Deflate stream.", e.path);
    }
}
#endif

constexpr size_t slab = 64 * KiB;

// Independent caps keep the two reusable payload buffers within 9 MiB even
// when the largest packed and expanded members are different entries.
bool contiguous(const Entry& e) {
    if (!e.method) return e.size <= slab;
    return e.size <= 6 * MiB && e.packed <= 3 * MiB &&
           (e.size <= 2 * MiB || e.packed * 20ULL <= e.size * 19ULL);
}
} // namespace

char* Scratch::acquire(size_t length) {
    // An empty deflated member still needs a valid output pointer.
    if (!bytes_ || length > capacity_) {
        constexpr size_t chunk = 64 * KiB;
        auto capacity = length < chunk ? std::bit_ceil(std::max<size_t>(length, 64))
                                       : ((length + chunk - 1) / chunk) * chunk;
        bytes_.reset();
        bytes_ = std::make_unique_for_overwrite<char[]>(capacity);
        capacity_ = capacity;
    }
    return bytes_.get();
}

void normalize_path(std::string& s) {
    if (std::all_of(s.begin(), s.end(), [](unsigned char c) { return c < 128; })) return;
    utf8proc_uint8_t* value = nullptr;
    auto n = utf8proc_map(reinterpret_cast<const utf8proc_uint8_t*>(s.data()), s.size(), &value,
                          utf8proc_option_t(UTF8PROC_STABLE | UTF8PROC_COMPOSE));
    std::unique_ptr<void, decltype(&std::free)> storage(value, &std::free);
    if (n < 0) throw Stop{"PKG-027", "Invalid Unicode container path."};
    s.assign(reinterpret_cast<const char*>(value), size_t(n));
}

Input::Input(const char* path) {
    if (!path || !*path || !utf8(path)) throw Stop{"LINT-002", "Expected a UTF-8 file path."};
    auto file = std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(path)));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file, ec))
        throw Stop{"LINT-002", "Input is not a readable regular file."};
#ifdef _WIN32
    file_.reset(_wfopen(file.c_str(), L"rb"));
#else
    file_.reset(std::fopen(path, "rb"));
#endif
    if (!file_) throw Stop{"LINT-002", "Could not open the input file."};
    length_ = std::filesystem::file_size(file, ec);
    if (ec) throw Stop{"LINT-002", "Could not determine input size."};
    // The first directory search must read the last 65,557 bytes anyway.
    // Reuse those bytes for small files instead of seeking through them again.
    if (length_ <= 65535 + 22) {
        data_ = read(0, size_t(length_), small_);
        file_.reset();
    }
}

View Input::read(u64 offset, size_t length, Scratch& scratch) {
    bounds(offset, length, length_);
    if (!file_) return data_.substr(size_t(offset), length);
    if (!length) return {};
    auto out = scratch.acquire(length);
    read_at(offset, length, out);
    return View(out, length);
}

void Input::read_at(u64 offset, size_t length, void* out) {
#ifdef _WIN32
    std::lock_guard lock(cursor_);
    const auto previous = position_;
    position_ = std::numeric_limits<u64>::max();
    if (offset != previous && _fseeki64(file_.get(), static_cast<__int64>(offset), SEEK_SET))
        throw Stop{"LINT-002", "Cannot seek in the input file."};
    if (std::fread(out, 1, length, file_.get()) != length)
        throw Stop{"LINT-002", "Short read. The input may have changed during validation."};
    position_ = offset + length;
#else
    auto fd = fileno(file_.get());
    size_t done = 0;
    while (done < length) {
        auto n =
            pread(fd, static_cast<char*>(out) + done, length - done, static_cast<off_t>(offset + done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) throw Stop{"LINT-002", "Short read. The input may have changed during validation."};
        done += size_t(n);
    }
#endif
}

Archive::Archive(Input& file, Log& log) : file_(file), log_(log) {
    if (auto files = file.resources()) {
        unpacked(*files);
        return;
    }
    directory();
    locals();
}

void Archive::ReleaseDecoder::operator()(libdeflate_decompressor* p) const noexcept {
    libdeflate_free_decompressor(p);
}

void Archive::index_path(View path, u32 i, Set& paths) {
    check_path({log_, path});
    auto normalized = std::string(path);
    normalize_path(normalized);
    if (!index_.emplace(std::move(normalized), i).second)
        throw Stop{"OPF-060", "Duplicate archive entry. Resource selection is ambiguous.",
                   std::string(path), Severity::error};
    if (!paths.insert(folded(path)).second)
        Context{log_, path}.err("OPF-060", "File names collide after normalization and case folding.");
}

void Archive::unpacked(const Resources& files) {
    Set paths;
    entries_.reserve(files.items.size());
    index_.reserve(files.items.size());
    for (u32 i = 0; i < files.items.size(); ++i) {
        auto& item = files.items[i];
        index_path(item.path, i, paths);
        expanded_ += item.size;
        entries_.push_back({item.path, i, 0, item.size, item.size});
    }
    // A draft may not have a mimetype file until packaging. When it exists,
    // check its contents without imposing ZIP ordering or compression rules.
    if (auto mime = find("mimetype")) {
        bool correct = mime->size == mimetype.size();
        if (correct) consume(*mime, [&](View bytes) { correct = bytes == mimetype; });
        if (!correct) Context{log_, "mimetype"}.err("PKG-007", "Use exactly application/epub+zip.");
    }
}

void Archive::directory() {
    if (file_.size() < 22) {
        Context{log_, {}}.err("PKG-003", "File is too short to contain a ZIP directory.");
        throw Stop{"PKG-008", "Unable to read the ZIP directory."};
    }
    if (file_.size() > 4ULL * 1024 * MiB) limit("Container exceeds 4 GiB.");
    size_t n = size_t(std::min<u64>(65535 + 22, file_.size()));
    View tail = file_.read(file_.size() - n, n, header_);
    size_t p = n - 22;
    for (;;) {
        if (le32(tail, p) == 0x06054b50 && u16(tail, p + 20) == n - p - 22) break;
        if (!p--) {
            if (file_.read(0, 4, header_) != "PK\x03\x04"sv)
                Context{log_, {}}.fatal("PKG-004", "Missing local ZIP header.");
            throw Stop{"PKG-008", "Missing end of ZIP directory."};
        }
    }
    u64 end = file_.size() - n + p;
    if (u16(tail, p + 4) || u16(tail, p + 6) || u16(tail, p + 8) != u16(tail, p + 10))
        bad("Split ZIP archives are not supported.");
    u64 count = u16(tail, p + 10), length = le32(tail, p + 12), offset = le32(tail, p + 16);
    // A classic ZIP may have exactly 65,535 entries. At that boundary the
    // count alone is ambiguous. A directory ending at the classic end record
    // leaves no room for a ZIP64 record and locator.
    const bool needs64 =
        (count == UINT16_MAX && offset + length != end) || length == UINT32_MAX || offset == UINT32_MAX;
    // Some writers include a ZIP64 record even when all values still fit
    // the classic fields. Don't mistake bytes inside a directory for a locator.
    View locator;
    if (end >= 20 && (needs64 || offset + length <= end - 20)) locator = file_.read(end - 20, 20, header_);
    if (needs64 || (!locator.empty() && le32(locator, 0) == 0x07064b50)) {
        if (locator.empty()) bad("Missing ZIP64 locator.");
        if (le32(locator, 0) != 0x07064b50 || le32(locator, 4) || le32(locator, 16) != 1)
            bad("Invalid ZIP64 locator.");
        u64 at = le64(locator, 8);
        bounds(at, 56, end - 20);
        auto z = file_.read(at, 56, header_);
        if (le32(z, 0) != 0x06064b50 || le64(z, 4) < 44 || le64(z, 4) != end - 20 - at - 12 ||
            le32(z, 16) || le32(z, 20) || le64(z, 24) != le64(z, 32))
            bad("Invalid ZIP64 directory.");
        if ((count != UINT16_MAX && count != le64(z, 32)) ||
            (length != UINT32_MAX && length != le64(z, 40)) ||
            (offset != UINT32_MAX && offset != le64(z, 48)))
            bad("Classic and ZIP64 directory records disagree.");
        count = le64(z, 32);
        length = le64(z, 40);
        offset = le64(z, 48);
        end = at;
    }
    if (count > max_entries || length > 16 * MiB) limit("ZIP directory exceeds validation limits.");
    bounds(offset, length, end);
    if (count > length / 46) bad("Inconsistent entry count.");
    entries_.reserve(size_t(count));
    index_.reserve(size_t(count));
    Set paths;
    paths.reserve(size_t(count));
    Scratch buffer;
    auto dir = file_.read(offset, size_t(length), buffer);
    u64 total = 0;
    for (u32 i = 0; i < count; ++i) {
        if (dir.size() < 46 || le32(dir, 0) != 0x02014b50) bad("Invalid ZIP directory entry.");
        u32 names = u16(dir, 28), extras = u16(dir, 30), comments = u16(dir, 32);
        bounds(46, names + extras + comments, dir.size());
        auto path = dir.substr(46, names);
        index_path(path, i, paths);
        u64 size = le32(dir, 24), compressed = le32(dir, 20), at = le32(dir, 42);
        u32 disk = u16(dir, 34);
        extended(dir.substr(46 + names, extras), size, compressed, at, disk);
        if (disk) bad("Multi-disk ZIP entry.", path);
        if (size > 256 * MiB || compressed > 257 * MiB || (total += size) > 2048ULL * MiB)
            limit("Expanded ZIP exceeds the per-entry or total byte budget.", path);
        bounds(at, 30 + compressed, offset);
        u32 flags = u16(dir, 8), method = u16(dir, 10);
        if (flags & (1u | 32u | 64u | 8192u))
            throw Stop{"PKG-015", "Encrypted or patched ZIP entry.", std::string(path)};
        if (method != 0 && method != 8)
            throw Stop{"PKG-015", "Only Store and Deflate are permitted.", std::string(path)};
        if (method == 0 && compressed != size) bad("Stored file has inconsistent sizes.", path);
        if (method == 8 && !compressed) bad("Missing Deflate stream.", path);
        if (path.ends_with('/') && size) bad("Directory contains file data.", path);
        entries_.push_back({std::string(path), at, offset, u32(size), u32(compressed), le32(dir, 16),
                            uint16_t(flags), uint16_t(method)});
        dir.remove_prefix(46 + names + extras + comments);
    }
    expanded_ = total;
    if (!dir.empty()) bad("Trailing data in ZIP directory.");
    // Only collect the sorted views when the archive explicitly lists directories.
    // One prefix search per directory keeps a directory-heavy ZIP subquadratic.
    if (std::any_of(entries_.begin(), entries_.end(), [](const Entry& e) { return e.directory(); })) {
        std::vector<View> files;
        files.reserve(entries_.size());
        for (const auto& e : entries_)
            if (!e.directory()) files.push_back(e.path);
        std::sort(files.begin(), files.end());
        for (const auto& e : entries_)
            if (e.directory()) {
                auto it = std::lower_bound(files.begin(), files.end(), View(e.path));
                if (it == files.end() || !it->starts_with(e.path))
                    Context{log_, e.path}.warn("PKG-014", "The ZIP contains an empty directory.");
            }
    }
}

void Archive::locals() {
    std::vector<u32> order(entries_.size());
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(),
              [&](u32 a, u32 b) { return entries_[a].local < entries_[b].local; });
    auto mime = find("mimetype");
    if (!mime || mime->local != 0)
        Context{log_, "mimetype"}.err("PKG-006", "The first local ZIP entry must be mimetype.");
    for (size_t j = 0; j < order.size(); ++j) {
        auto& e = entries_[order[j]];
        u64 end = j + 1 < order.size() ? entries_[order[j + 1]].local : e.start;
        size_t header_size = 30 + e.path.size();
        bounds(e.local, header_size, end);
        auto head = file_.read(e.local, header_size, header_);
        if (le32(head, 0) != 0x04034b50 || u16(head, 6) != e.flags || u16(head, 8) != e.method)
            bad("Local and central ZIP headers disagree.", e.path);
        u32 ver = u16(head, 4), names = u16(head, 26), extra = u16(head, 28), crc = le32(head, 14);
        u64 packedSize = le32(head, 18), expanded = le32(head, 22);
        if (ver != 10 && ver != 20 && ver != 45)
            Context{log_, e.path}.err("PKG-004", "Invalid version needed to extract this ZIP entry.");
        e.start = e.local + 30 + names + extra;
        bounds(e.start, e.packed, end);
        if (names != e.path.size() || head.substr(30) != e.path)
            bad("Entry names differ between ZIP headers.", e.path);
        auto fields = file_.read(e.local + header_size, extra, header_);
        u64 unused = 0;
        u32 disk = 0;
        // Streaming writers can set both sizes to zero and still announce
        // 64-bit descriptor fields through a ZIP64 extra block.
        bool zip64 = extended(fields, expanded, packedSize, unused, disk);
        if (e.flags & 8u) {
            u64 descriptor = e.start + e.packed;
            size_t bytes = zip64 ? 20 : 12;
            bounds(descriptor, bytes, end);
            auto d = file_.read(descriptor, size_t(std::min<u64>(bytes + 4, end - descriptor)), header_);
            auto unpack = [&](View body) {
                crc = le32(body, 0);
                packedSize = zip64 ? le64(body, 4) : le32(body, 4);
                expanded = zip64 ? le64(body, 12) : le32(body, 8);
            };
            unpack(d);
            // The optional descriptor signature may itself be a valid CRC.
            if (d.size() >= bytes + 4 && crc == 0x08074b50 &&
                (crc != e.crc || expanded != e.size || packedSize != e.packed))
                unpack(d.substr(4));
        }
        if (crc != e.crc || expanded != e.size || packedSize != e.packed)
            bad("Inconsistent ZIP entry size or CRC.", e.path);
        if (&e == mime) {
            Context context{log_, e.path};
            if (extra) context.err("PKG-005", "mimetype must have no extra field in its local header.");
            bool correct = !e.method && e.size == mimetype.size();
            consume(e, [&](View bytes) { correct = correct && bytes == mimetype; });
            if (!correct)
                context.err("PKG-007",
                            "Store exactly application/epub+zip without compression or whitespace.");
        }
    }
}

const Entry* Archive::find(View path) const {
    auto it = index_.find(path);
    return it == index_.end() ? nullptr : &entries_[it->second];
}

View Archive::loose_header(const Entry& e) {
    return file_.resources()->read(size_t(e.local), header_, 64);
}

View Archive::packed(const Entry& e) {
    if (auto files = file_.resources()) return files->read(size_t(e.local), compressed_);
    return file_.read(e.start, e.packed, compressed_);
}

void Archive::consume(const Entry& e, const Consumer& sink, std::optional<View> loaded, Delivery mode) {
    if (auto files = file_.resources()) {
        if (loaded)
            sink(*loaded);
        else
            files->stream(size_t(e.local), plain_, sink);
        return;
    }
    u32 produced = 0, crc = 0;
    auto send = [&](View part) {
        if (part.size() > e.size - produced) bad("Resource exceeds its declared size.", e.path);
        produced += u32(part.size());
        crc = libdeflate_crc32(crc, part.data(), part.size());
        sink(part);
    };
    const bool large_xml = mode == Delivery::xml && e.size > MiB;
#ifdef EPUBLINT_WINDOWED_INFLATE
    if (large_xml && e.method && e.packed <= 256 * KiB) {
        if (!decoder_) decoder_.reset(libdeflate_alloc_decompressor());
        if (!decoder_) throw std::bad_alloc();
        return stream_xml(decoder_.get(), e, loaded ? *loaded : packed(e), plain_, sink);
    }
#endif
    if (!large_xml && contiguous(e)) {
        auto bytes = loaded ? *loaded : packed(e);
        if (!e.method)
            send(bytes);
        else {
            if (!decoder_) decoder_.reset(libdeflate_alloc_decompressor());
            if (!decoder_) throw std::bad_alloc();
            auto output = plain_.acquire(e.size);
            size_t used = 0, out = 0;
            if (libdeflate_deflate_decompress_ex(decoder_.get(), bytes.data(), bytes.size(), output, e.size,
                                                 &used, &out) != LIBDEFLATE_SUCCESS ||
                used != bytes.size() || out != e.size)
                bad("Damaged Deflate stream.", e.path);
            send(View(output, e.size));
        }
    } else if (!e.method) {
        for (size_t i = 0; i < e.size; i += slab) {
            auto n = std::min<size_t>(slab, e.size - i);
            send(loaded ? loaded->substr(i, n) : file_.read(e.start + i, n, compressed_));
        }
    } else {
        z_stream z{};
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK) throw std::bad_alloc();

        struct End {
            z_stream* z;

            ~End() { inflateEnd(z); }
        } end{&z};

        auto output = plain_.acquire(slab);
        size_t read = 0;
        for (;;) {
            if (z.avail_in == 0 && read < e.packed) {
                auto n = std::min<size_t>(slab, e.packed - read);
                auto block = loaded ? loaded->substr(read, n) : file_.read(e.start + read, n, compressed_);
                z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(block.data()));
                z.avail_in = uInt(n);
                read += n;
            }
            z.next_out = reinterpret_cast<Bytef*>(output);
            z.avail_out = uInt(slab);
            int result = inflate(&z, Z_NO_FLUSH);
            if (result != Z_OK && result != Z_STREAM_END) bad("Damaged Deflate stream.", e.path);
            if (result == Z_STREAM_END && z.total_in != e.packed)
                bad("Trailing bytes after Deflate stream.", e.path);
            if (z.avail_out != slab) send(View(output, slab - z.avail_out));
            if (result == Z_STREAM_END) break;
        }
        if (!produced && !e.size) send({});
    }
    if (produced != e.size || crc != e.crc) bad("ZIP size or CRC check failed.", e.path);
}
} // namespace lint
