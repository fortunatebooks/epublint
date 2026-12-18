#pragma once
#include "archive.hpp"
#include <epublint/epublint.h>

namespace lint {
// An editor supplies an immutable list, or a directory that stays stable for
// one synchronous check. The archive layer indexes both without making a ZIP.
class Resources {
    struct Root;
    std::shared_ptr<Root> root_;
    size_t path_bytes_ = 0, nodes_ = 0;
    u64 bytes_ = 0;

    struct Member {
        std::string path;
        u32 size;
        View bytes;
        u64 device = 0, file = 0, stamp = 0;
    };

    Member& add(View name, u64 size, View data = {});
    View load(size_t index, Scratch& scratch, const Archive::Consumer* sink, size_t maximum) const;

  public:
    std::vector<Member> items;
    explicit Resources(const char* directory);
    Resources(const epublint_resource* sources, size_t count);

    View read(size_t index, Scratch& scratch, size_t maximum = SIZE_MAX) const {
        return load(index, scratch, nullptr, maximum);
    }

    void stream(size_t index, Scratch& scratch, const Archive::Consumer& sink) const {
        load(index, scratch, &sink, SIZE_MAX);
    }
};
} // namespace lint
