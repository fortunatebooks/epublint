#pragma once
#include "common.hpp"
#include <cstdio>
#include <functional>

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

class Input {
    std::unique_ptr<std::FILE, decltype(&std::fclose)> file_{nullptr, &std::fclose};
    Scratch small_;
    View data_;
    u64 length_ = 0, position_ = 0;

  public:
    explicit Input(const char* path);

    explicit Input(View data) : data_(data), length_(data.size()) {}

    u64 size() const { return length_; }

    // Valid until scratch is reused. For memory input this directly borrows the caller's bytes.
    View read(u64 offset, size_t length, Scratch& scratch);
};

struct Entry {
    std::string path;
    u64 local = 0, start = 0;
    u32 size = 0, packed = 0, crc = 0;
    uint16_t flags = 0, method = 0;

    bool directory() const { return path.ends_with('/'); }
};

class Archive {
    Input& file_;
    Log& log_;
    Map<u32> index_;
    std::vector<Entry> entries_;
    Scratch compressed_, plain_, header_;

    struct ReleaseDecoder {
        void operator()(libdeflate_decompressor* p) const noexcept;
    };

    std::unique_ptr<libdeflate_decompressor, ReleaseDecoder> decoder_;
    void directory();
    void locals();

  public:
    Archive(Input& file, Log& log);
    Archive(const Archive&) = delete;
    Archive& operator=(const Archive&) = delete;

    const std::vector<Entry>& entries() const { return entries_; }

    const Entry* find(View path) const;
    // Each callback consumes immutable bytes before the next read reuses storage.
    using Consumer = std::function<void(View)>;
    View packed(const Entry& e);
    void consume(const Entry& e, const Consumer& sink, std::optional<View> loaded = {});
};
} // namespace lint
