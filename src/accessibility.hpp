#pragma once
#include "xml.hpp"

namespace lint {
// One small stack per audited document. Text is observed only while looking
// for a heading or header label. No DOM or computed styles are required.
class Accessibility {
    struct Frame {
        Pos at;
        unsigned table = 0;
        bool hidden = false, named = false, needs_text = false;
        bool heading = false, header = false, data_table = false;
        bool contains_header = false, contains_cell = false, empty_header = false;
    };

    Visitor& reader;
    std::array<Frame, 257> stack{};
    unsigned last_level = 0, mains = 0;
    bool image_review = false, decoration_review = false, graphic_review = false;
    void image(Attrs a, Frame& frame);

  public:
    explicit Accessibility(Visitor& doc) : reader(doc) {}

    void open(size_t depth, QName n, Attrs a);
    void text(size_t depth, View s);
    void close(size_t depth);
    void finish(bool navigation, u32 landmarks);
};

struct AccessMetadata {
    Set aliases;
    bool schema_rebound = false;
    unsigned present = 0;
    Pos at;

    void bind(View prefix, View uri);
    void observe(View term, View value);
    void finish(Context c) const;
};
} // namespace lint
