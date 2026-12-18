#pragma once
#include "common.hpp"
#include <cstdio>
#include <functional>
#include <mutex>

struct libdeflate_decompressor;

namespace lint {
// No old contents are needed after a growth. Capacity, unlike string::size(),
// never implies initialized bytes. Readers only expose the span they filled.
class Scratch {
    std::unique_ptr<char[]> bytes_;
    size_t capacity_ = 0;

  public:
    char* acquire(size_t length);
};

class Resources;

class Input {
    std::unique_ptr<std::FILE, decltype(&std::fclose)> file_{nullptr, &std::fclose};
#ifdef _WIN32
    std::mutex cursor_;
    u64 position_ = 0;
#endif
    std::shared_ptr<Resources> resources_;
    Scratch small_;
    View data_;
    u64 length_ = 0;

  public:
    explicit Input(std::shared_ptr<Resources> files) : resources_(std::move(files)) {}

    const Resources* resources() const { return resources_.get(); }

    explicit Input(const char* path);

    explicit Input(View data) : data_(data), length_(data.size()) {}

    u64 size() const { return length_; }

    // Valid until scratch is reused. For memory input this directly borrows the caller's bytes.
    View read(u64 offset, size_t length, Scratch& scratch);

    View borrowed() const { return data_; }

    void read_at(u64 offset, size_t length, void* target);
};

struct Entry {
    std::string path;
    u64 local = 0, start = 0;
    u32 size = 0, packed = 0, crc = 0;
    uint16_t flags = 0, method = 0;

    bool directory() const { return path.ends_with('/'); }
};

struct BinaryScan {
    const Entry* entry;
    std::array<unsigned char, 64> prefix{};
    bool verified = false;
};

class Archive {
    Input& file_;
    Log& log_;
    Map<u32> index_;
    std::vector<Entry> entries_;
    Scratch compressed_, plain_, header_;
    u64 expanded_ = 0;

    struct ReleaseDecoder {
        void operator()(libdeflate_decompressor* p) const noexcept;
    };

    std::unique_ptr<libdeflate_decompressor, ReleaseDecoder> decoder_;
    void unpacked(const Resources& files);
    void index_path(View path, u32 index, Set& paths);
    void directory();
    void locals();

  public:
    Archive(Input& file, Log& log);
    Archive(const Archive&) = delete;
    Archive& operator=(const Archive&) = delete;

    const std::vector<Entry>& entries() const { return entries_; }

    bool unpacked() const { return file_.resources() != nullptr; }

    u64 expanded_size() const { return expanded_; }

    const Entry* find(View path) const;
    void scan_binaries(std::span<BinaryScan> scans, const std::function<void()>& leading);
    // Each callback consumes immutable bytes before the next read reuses storage.
    using Consumer = std::function<void(View)>;
    // Loose media has no CRC to compute. Only fetch the header the rules need.
    View loose_header(const Entry& e);
    View packed(const Entry& e);
    enum class Delivery { general, xml };
    void consume(const Entry& e, const Consumer& sink, std::optional<View> loaded = {},
                 Delivery mode = Delivery::general);
};
} // namespace lint
