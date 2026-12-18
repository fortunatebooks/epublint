#pragma once
#include "identifiers.hpp"
#include "url.hpp"
#include "xml.hpp"

namespace lint {
enum Property : u32 {
    Nav = 1u,
    Cover = 2u,
    Script = 4u,
    Math = 8u,
    InlineSvg = 16u,
    Switch = 32u,
    Remote = 64u,
    DataNav = 128u,
    Index = 256u
};
enum class Role : unsigned char {
    picture_image,
    picture_source,
    video,
    audio_source,
    video_source,
    region,
    link,
    image,
    sheet,
    import,
    background,
    font,
    script,
    media,
    source,
    poster,
    object,
    frame,
    use,
    nav,
    landmark,
    page,
    overlay_text,
    overlay_audio,
    ncx_link,
    search,
    metadata,
    other
};

// Refer to slices by offset so moving the character buffer invalidates no
// references. A reference with no media type costs no second string object.
struct Ref {
    u32 start, end;
    Pos pos;
    std::uint16_t length;
    Role role;
    bool fallback;
    u32 group = 0;
};

struct Summary : Log {
    Identifiers ids;
    std::vector<Ref> refs;
    std::string targets;
    std::string ncx_uid, base, viewport;
    Pos viewport_pos;
    size_t base_from = 0;
    Set classes;
    u32 features = 0, toc = 0, page_lists = 0, landmarks = 0, viewports = 0;
    bool page_break = false, dictionary = false, viewbox = false, parsed = true, v3 = true;
    bool index = false, index_entries = false, microdata = false, rdfa = false;
    bool region = false, decoding_failed = false;
    Budget cost;

    void save(std::string& slot, View text) {
        if (text.size() > max_token) limit("Resource metadata value exceeds 8192 bytes.");
        cost.charge(text.size());
        slot = text;
    }

    View url_of(const Ref& ref) const { return View(targets).substr(ref.start, ref.length); }

    View type_of(const Ref& ref) const {
        const auto split = ref.start + ref.length;
        return View(targets).substr(split, ref.end - split);
    }

    // An ordinary hyperlink to an existing ID in this document has no effect
    // on reading order or cross-file dependencies. Leave special characters,
    // base URLs and navigation links to the full URL and publication checks.
    bool known_local(View url, Role role, View media, View hint) const {
        if (role != Role::link || !url.starts_with('#') || url.size() < 2 || url.size() > max_token ||
            !hint.empty() || !base.empty() || !content_type(media))
            return false;
        auto key = url.substr(1);
        return std::all_of(key.begin(), key.end(),
                           [](unsigned char ch) {
                               return ch >= 128 || alpha(ch) || digit(ch) || ch == '-' || ch == '_' ||
                                      ch == '.';
                           }) &&
               ids.contains(key);
    }

    void ref(View url, Pos pos, Role role, View type = {}, bool fallback = false) {
        // Data URLs can be megabytes long. Only the scheme and media type are useful.
        url = trim(url);
        if (url.size() > max_token) {
            if (!ieq(url.substr(0, 5), "data:")) limit("URL exceeds validation limit.");
            url = url.substr(0, std::min<size_t>(256, url.find(',')));
        }
        cost.charge(url.size() + type.size());
        // cost.charge bounds the combined text well below the 32-bit offset limit.
        const auto start = u32(targets.size());
        targets += url;
        targets += type;
        static_assert(max_token <= UINT16_MAX);
        refs.push_back({start, u32(targets.size()), pos, std::uint16_t(url.size()), role, fallback});
    }
};

constexpr u32 missing = UINT32_MAX;

struct Item {
    std::string id, path, type, fallback, overlay;
    Pos pos;
    u32 properties = 0, order = missing, next = missing;
    bool remote = false, linear = true, fixed = false, linked = false, in_spine = false;
    bool fallback_content = false, fallback_core = false, supported = false;
    const Entry* entry = nullptr;
    std::shared_ptr<const Summary> doc;
};

struct SpineRef {
    std::string id;
    Pos pos;
    bool linear;
    std::optional<bool> fixed;
};

struct PackageLink {
    std::string path;
    Pos pos;
    bool guide, embedded;
};

struct CollectionLink {
    std::string path, fragment;
    Pos pos;
    bool local;
};

struct Collection {
    std::string role;
    Pos pos;
    std::vector<CollectionLink> links;
    bool manifest = false, identifier = false;
};

struct Package {
    std::string path, uid, toc, active_class, playback_class;
    bool v3 = true, fixed = false, dictionary = false, edupub = false;
    bool preview = false, index = false, pagination_source = false;
    std::string source;
    std::vector<Collection> collections;
    Map<u32> by_id, by_path;
    std::vector<Item> items;
    std::vector<SpineRef> spine;
    std::vector<PackageLink> links;

    Item* find(View target) {
        auto i = by_path.find(target);
        return i == by_path.end() ? nullptr : &items[i->second];
    }

    Item* identifier(View id) {
        auto i = by_id.find(id);
        return i == by_id.end() ? nullptr : &items[i->second];
    }
};

struct Container {
    std::vector<std::string> roots;
    Set encrypted, obfuscated;
    std::string mapping;
    std::vector<Pos> unqualified;
    std::optional<Pos> alternate;
    bool edupub = false, metadata = false, incomplete = false, missing_package = false;
};

Container read_container(Archive&, Xml&, Log&);
bool read_package(Archive&, Xml&, Report&, Budget&, const Entry&, Package&);
void read_content(Archive&, Xml&, const Item&, bool v3, Summary&, std::optional<View>);
void check_stylesheet(Summary&, View path, View bytes);
void check_css(Summary&, View path, View source, Pos start, bool declarations = false);

struct Cached {
    std::string packed, type;
    u32 size, crc, method;
    bool v3;
    u32 navigation;
    bool unpacked;
    std::shared_ptr<const Summary> summary;
};

struct Cache {
    Map<Cached> resources;
    size_t bytes = 0;
};

void add_excerpts(Archive& zip, Report& report, const Container& ocf);
void suggest(Issue& issue, const Package& book, const Item* destination, Map<std::string>& tips,
             size_t& remaining);

void validate(Input& source, Report& report, Cache* cache);
} // namespace lint
