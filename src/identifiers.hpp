#pragma once
#include "common.hpp"

namespace lint {
// A chapter can have one ID for each word of synchronized narration. Keep the
// characters together and refer to them by offset so growth never leaves a
// dangling view. Summary::cost bounds the entry count and bytes well below 2^32.
// The reader owns the first location at the same index until the chapter ends.
class Identifiers {
    struct Entry {
        u32 end;
        u32 order;
        u32 hash;
        u32 previous;
    };

    std::string names_;
    std::vector<Entry> entries_;
    std::vector<u32> heads_; // One-based links. Zero terminates a chain.

    u32 find(View value, u32 hash) const {
        if (entries_.empty()) return 0;
        auto link = heads_.empty() ? u32(entries_.size()) : heads_[hash & (heads_.size() - 1)];
        while (link) {
            const auto& entry = entries_[link - 1];
            if (entry.hash == hash && name(link - 1) == value) return link;
            link = entry.previous;
        }
        return 0;
    }

    void grow() {
        heads_.assign(entries_.size() * 2, 0);
        for (u32 i = 0; i < entries_.size(); ++i) {
            auto& entry = entries_[i];
            auto& head = heads_[entry.hash & (heads_.size() - 1)];
            entry.previous = head;
            head = i + 1;
        }
    }

  public:
    size_t size() const { return entries_.size(); }

    View name(size_t i) const {
        const auto start = i ? entries_[i - 1].end : 0;
        return View(names_).substr(start, entries_[i].end - start);
    }

    std::pair<u32, bool> insert(View key, u32 order) {
        const auto hash = u32(StringHash{}(key));
        if (auto found = find(key, hash)) return {found - 1, false};
        // For a handful of IDs a single short chain needs no bucket allocation.
        const auto index = u32(entries_.size());
        if (index == 8 || (index > 8 && index == heads_.size())) grow();
        names_.append(key);
        u32 previous = index;
        if (!heads_.empty()) {
            auto& head = heads_[hash & (heads_.size() - 1)];
            previous = head;
            head = index + 1;
        }
        entries_.push_back({u32(names_.size()), order, hash, previous});
        return {index, true};
    }

    // XML element numbers start at one. Two IDs on one element share its order.
    u32 order(View key) const {
        const auto link = find(key, u32(StringHash{}(key)));
        return link ? entries_[link - 1].order : 0;
    }

    bool contains(View key) const { return order(key) != 0; }
};
} // namespace lint
