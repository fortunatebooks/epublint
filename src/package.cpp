#include "book.hpp"

namespace lint {
namespace {
bool uuid(View s) {
    if (s.size()!=36) return false;
    for (size_t i=0;i<s.size();++i) {
        if (i==8 || i==13 || i==18 || i==23) { if (s[i]!='-') return false; }
        else if (!digit(s[i]) && !(lower(s[i])>='a' && lower(s[i])<='f')) return false;
    }
    return true;
}
bool media_syntax(View type) {
    type=trim(type.substr(0,type.find(';')));
    auto slash=type.find('/');
    return slash && slash!=View::npos && slash+1<type.size() && type.find('/',slash+1)==View::npos &&
        type.find_first_of("\t\r\n ;")==View::npos;
}
constexpr std::pair<View,u32> properties[] = {
    {"nav",Nav},{"cover-image",Cover},{"mathml",Math},{"scripted",Script},{"svg",InlineSvg},
    {"remote-resources",Remote},{"switch",Switch},{"data-nav",DataNav}
};
struct PackageReader final : Visitor {
    Package& book;
    Budget& budget;
    Set ids, prefixes, durations;
    Map<std::string> refinements;
    std::vector<std::pair<std::string,Pos>> refined;
    std::string unique, element, value, id, property, refines, scheme, section, page_map;
    Pos at;
    unsigned titles=0, languages=0, identifiers=0, modified=0, nav=0, covers=0, phase=0;
    unsigned metadata=0, manifest=0, spine=0, layouts=0, children=0, data_nav=0;
    bool duration=false, unknown_version=false;

    PackageReader(Context c,Package& pkg,Budget& b)
        : Visitor(c,opf,true),book(pkg),budget(b) {}

    void prefixes_in(View s) {
        if (s.empty()) return;
        if (trim(s)!=s) err("OPF-004","Unexpected whitespace around prefix declarations.",pos());
        s=trim(s);
        while (!s.empty()) {
            auto colon=s.find(':');
            if (colon==View::npos) {err("OPF-004c","Expected a colon after a prefix.",pos());break;}
            auto key=s.substr(0,colon);
            if (key.empty()) err("OPF-004a","Missing vocabulary prefix.",pos());
            else if (!ncname(key)) err("OPF-004b","Invalid vocabulary prefix.",pos());
            if (key=="_") err("OPF-007a","The underscore prefix is reserved.",pos());
            if (key=="xsd") warn("OPF-086c","The xsd prefix is deprecated.",pos());
            s.remove_prefix(colon+1);
            if (!s.empty() && !space(s[0])) err("OPF-004d","Separate a prefix from its URI with a space.",pos());
            while (!s.empty() && space(s[0])) s.remove_prefix(1);
            auto uri=s.substr(0,s.find_first_of(" \t\r\n"));
            if (uri.empty()) err("OPF-005","A vocabulary URI is required.",pos());
            else if (uri.find(':')==View::npos) err("OPF-006","Use an absolute vocabulary URI.",pos());
            if (uri==ns_dc) err("OPF-007c","Do not bind a prefix to the Dublin Core elements namespace.",pos());
            else if (!uri.empty()) prefixes.emplace(key);
            s.remove_prefix(uri.size());
            while (!s.empty() && space(s[0])) s.remove_prefix(1);
        }
    }
    void check_prefix(View term) {
        auto n=term.find(':');
        if (n==View::npos) return;
        auto key=term.substr(0,n);
        if (!prefixes.contains(key) && !one_of(key,"a11y","dcterms","marc","media","onix","rendition",
            "schema","xsd","calibre","msv","prism"))
            err("OPF-028","Undefined vocabulary prefix "+quote(key)+".",pos());
    }
    void package(QName n,Attrs a) {
        auto ver=a.get("version");
        if (!n.is(ns_opf,"package") || (ver!="3.0" && ver!="2.0")) {
            err("OPF-001","Expected an OPF package with version 2.0 or 3.0.",pos());
            unknown_version=true;
        }
        book.v3=v3=ver!="2.0";
        unique=trim(a.get("unique-identifier"));
        if (unique.empty()) err("OPF-048","The package needs a unique-identifier.",pos());
        if (v3) prefixes_in(a.get("prefix"));
        if (a.contains("lang",ns_xml) && !language(a.get("lang",ns_xml)))
            err("OPF-092","Invalid language tag on package.",pos());
        if (a.contains("dir") && !one_of(a.get("dir"),"auto","ltr","rtl")) syntax("Invalid package direction.");
    }
    void group(QName n,Attrs a) {
        section=n.local;
        children=0;
        if (n.uri!=ns_opf) {syntax("A package child uses the wrong namespace.");return;}
        if (section=="metadata") {
            if (++metadata!=1 || phase) syntax("Metadata must appear once, before the manifest.");
            phase=1;
        } else if (section=="manifest") {
            if (++manifest!=1 || phase!=1) syntax("The manifest must follow metadata.");
            phase=2;
        } else if (section=="spine") {
            if (++spine!=1 || phase!=2) syntax("The spine must follow the manifest.");
            phase=3;
            book.toc=trim(a.get("toc"));
            if (!v3 && book.toc.empty()) syntax("EPUB 2 requires a spine toc attribute.");
            if (!v3 && a.contains("page-progression-direction")) syntax("Page progression direction requires EPUB 3.");
            if (a.contains("page-map")) {page_map=a.get("page-map");syntax("Non-standard page-map attribute.");}
            if (a.contains("page-progression-direction") &&
                !one_of(a.get("page-progression-direction"),"ltr","rtl","default"))
                syntax("Unknown page progression direction.");
        } else if (section=="guide" || section=="tours" || section=="collection" || section=="bindings") {
            if (phase<3) syntax("This element must follow the spine.");
            if (section=="tours" && v3) syntax("Tours are not supported in EPUB 3.");
            if (section=="bindings") {
                if (v3) warn("RSC-017","The bindings element is deprecated.",pos());
                else syntax("Bindings require EPUB 3.");
            }
            if (section=="collection") {
                auto role=required(a,"role");
                budget.charge(role.size());
                book.collections.push_back({std::string(role),pos(),{},false});
            }
        } else syntax("Unexpected package element "+quote(section)+".");
    }
    void start_metadata(QName n,Attrs a) {
        at=pos(); id=trim(a.get("id")); value.clear(); property.clear(); refines.clear(); scheme.clear();
        if (n.uri==ns_dc) {
            element=n.local;
            if (!one_of(n.local,"title","identifier","language","date","subject","source","creator",
                "contributor","description","publisher","rights","format","relation","coverage","type"))
                syntax("Unknown Dublin Core metadata element.");
            scheme=a.get("scheme",ns_opf);
            if (a.contains("file-as",ns_opf) && (v3 || !one_of(element,"creator","contributor")))
                syntax("The file-as attribute is only allowed for EPUB 2 creators and contributors.");
            return;
        }
        if (n.is(ns_opf,"link") && v3) {
            link(a,false);
            return;
        }
        if (!n.is(ns_opf,"meta")) {syntax("Unexpected metadata child.");return;}
        element="meta";
        if (a.contains("property") && v3) {
            property=required(a,"property");
            if (a.get("scheme").starts_with("xsd:")) warn("OPF-086c","The xsd prefix is deprecated.",pos());
            check_prefix(property);
            if (property.find(' ')!=View::npos) err("OPF-025","A meta element must describe one property.",at);
            refines=a.get("refines");
            if (a.contains("refines")) {
                if (refines.size()<2 || refines[0]!='#') syntax("refines must point to a package ID.");
                else {
                    refined.emplace_back(refines.substr(1),at);
                    if (!id.empty()) refinements.emplace(id,refines.substr(1));
                }
            }
        } else {
            required(a,"name");
            if (!a.contains("content") || a.contains("value")) syntax("Expected a content attribute on meta.");
        }
    }
    void metadata_value() {
        auto s=trim(value);
        if (element=="title") ++titles;
        else if (element=="language") {
            ++languages;
            if (!s.empty() && !language(s)) err("OPF-092","Malformed publication language "+quote(s)+".",at);
        } else if (element=="identifier") {
            ++identifiers;
            if (id==unique && !id.empty()) book.uid=s;
            bool urn=s.size()>=9 && ieq(s.substr(0,9),"urn:uuid:");
            if ((urn || ieq(scheme,"uuid")) && !uuid(urn ? s.substr(9) : s))
                warn("OPF-085","The identifier is labelled as a UUID but does not have UUID syntax.",at);
        } else if (element=="date" && !s.empty() && !date_time(s,false)) {
            // Older export tools have emitted hour 24 with nonzero minutes. Flag
            // these legacy timestamps for review even where readers accept them.
            auto corrected=std::string(s);
            bool day_end=s.size()>13 && s.substr(10,3)=="T24";
            if (day_end) corrected.replace(11,2,"00");
            if (v3 || (day_end && date_time(corrected,false))) warn("OPF-053","Use an ISO date in dc:date.",at);
            else err("OPF-054","Invalid EPUB 2 date.",at);
        } else if (element=="type") {
            book.dictionary|=s=="dictionary";
            book.edupub|=s=="edupub";
            book.preview|=s=="preview";
            book.index|=s=="index";
        } else if (element=="source") book.source=s;
        else if (element=="meta") {
            if (property.empty()) return;
            if (property=="dcterms:modified") {
                if (refines.empty()) ++modified;
                if (!date_time(s,true)) err("RSC-005","Use UTC YYYY-MM-DDThh:mm:ssZ for dcterms:modified.",at);
            } else if (property=="rendition:layout") {
                book.fixed=s=="pre-paginated" || s=="roll";
                if (++layouts>1 || !one_of(s,"pre-paginated","reflowable","roll") || !refines.empty())
                    err("RSC-005","Invalid rendition:layout metadata.",at);
            } else if (property=="rendition:orientation" && !one_of(s,"landscape","portrait","auto"))
                err("RSC-005","Invalid rendition orientation.",at);
            else if (property=="rendition:spread" && !one_of(s,"none","landscape","portrait","both","auto"))
                err("RSC-005","Invalid rendition spread.",at);
            else if (property=="source-of" && s=="pagination") book.pagination_source=true;
            else if (property=="media:duration") {
                if (refines.empty()) duration=true;
                else durations.insert(refines.substr(1));
            } else if (property=="media:active-class") book.active_class=s;
            else if (property=="media:playback-active-class") book.playback_class=s;
        }
        if (s.empty() && (v3 || one_of(element,"title","language","identifier"))) err("RSC-005","Empty "+quote(element)+" metadata.",at);
    }
    void item(Attrs a) {
        if (book.items.size()>=max_entries) limit("Too many manifest items.");
        auto key=trim(required(a,"id")), href=required(a,"href"), type=required(a,"media-type");
        if (!media_syntax(type)) syntax("Invalid media-type.");
        if (!v3 && type=="text/html") warn("OPF-035","Use application/xhtml+xml for XHTML.",pos());
        auto target=resolve(*this,pos(),path,href,v3);
        if (target.has_hash) err("OPF-091","A manifest URL must not have a fragment.",pos());
        if (target.scheme==Scheme::data) err("RSC-029","A data URL cannot be a manifest entry.",pos());
        if (target.path==path) err("OPF-099","The package cannot list itself in the manifest.",pos());
        if (target.path.starts_with("META-INF/")) err("PKG-025","Move publication resources out of META-INF.",pos());
        Item resource;
        resource.id=key; resource.path=std::move(target.path); resource.type=lowercase(type);
        resource.remote=!target.local(); resource.pos=pos();
        resource.fallback=trim(a.get("fallback"));
        resource.overlay=trim(a.get("media-overlay"));
        if (!v3 && (a.contains("properties") || a.contains("media-overlay"))) syntax("EPUB 3 attribute in EPUB 2 manifest.");
        words(a.get("properties"),[&](View token){
            for (auto [keyword,bit]:properties) {
                if (keyword!=token) continue;
                if (resource.properties&bit) syntax("Repeated manifest property.");
                resource.properties|=bit;
                if (bit==Nav) ++nav;
                if (bit==Cover) ++covers;
                if (bit==DataNav) ++data_nav;
                if (((bit==Nav || bit==InlineSvg || bit==DataNav) && type!=xhtml) ||
                    (bit==Cover && !type.starts_with("image/")) ||
                    ((bit==Math || bit==Script || bit==Switch) && !content_type(type)))
                    err("OPF-012","Property "+quote(token)+" does not apply to "+quote(type)+".",pos());
                return;
            }
            if (one_of(token,"dictionary","glossary","index","search-key-map")) {
                if (token=="index") resource.properties|=Index;
                if (token=="search-key-map" && !resource.path.ends_with(".xml"))
                    warn("OPF-080","Use the .xml extension for search key maps.",pos());
                return;
            }
            if (token.find(':')==View::npos || token.starts_with("rendition:")) err("OPF-027","Unknown manifest property "+quote(token)+".",pos());
            else check_prefix(token);
        });
        auto index=u32(book.items.size());
        if (!book.by_path.emplace(resource.path,index).second)
            err("OPF-074","Repeated manifest resource "+quote(resource.path)+".",pos());
        book.by_id.emplace(key,index);
        budget.charge(resource.path.size()+resource.id.size()+resource.type.size()+resource.overlay.size()+resource.fallback.size());
        book.items.push_back(std::move(resource));
    }
    void itemref(Attrs a) {
        auto key=trim(required(a,"idref"));
        if (!ncname(key)) syntax("Invalid spine idref.");
        auto linear=a.get("linear");
        if (linear.data() && !one_of(linear,"yes","no")) syntax("linear must be yes or no.");
        auto props=a.get("properties");
        words(props,[&](View property_name){
            if (property_name=="rendition:align-x-center") warn("OPF-086","The align-x-center override is deprecated.",pos());
            if (!one_of(property_name,"page-spread-left","page-spread-right") && property_name.find(':')==View::npos)
                err("OPF-027","Unknown spine property "+quote(property_name)+".",pos());
            else check_prefix(property_name);
        });
        if (has(props,"page-spread-left") && has(props,"page-spread-right"))
            err("OPF-011","An item cannot be on both facing pages.",pos());
        std::optional<bool> fixed;
        if (has(props,"rendition:layout-pre-paginated") || has(props,"rendition:layout-roll")) fixed=true;
        if (has(props,"rendition:layout-reflowable")) {
            if (fixed.has_value()) syntax("Contradictory layout overrides.");
            fixed=false;
        }
        budget.charge(key.size());
        book.spine.push_back({std::string(key),pos(),linear!="no",fixed});
    }
    void link(Attrs a,bool guide) {
        auto href=required(a,"href");
        auto target=resolve(*this,pos(),path,href,v3);
        if (!guide) {
            auto rel=required(a,"rel");
            if (has(rel,"alternate") && rel!="alternate") err("OPF-089","Use alternate alone.",pos());
            if (target.local() && !a.contains("media-type"))
                err("OPF-093","Local metadata links need a media-type.",pos());
            if (target.path==path) err("OPF-098","Metadata links cannot target the package.",pos());
            if (one_of(rel,"onix-record","marc21xml-record","mods-record","xmp-record","xml-signature"))
                warn("OPF-086","Deprecated metadata link relation.",pos());
        }
        if (target.local()) {
            budget.charge(target.path.size());
            book.links.push_back({std::move(target.path),pos(),guide,target.has_hash});
        }
    }
    void open(QName n,Attrs a) override {
        if (auto key=trim(a.get("id"));key.data()) {
            if (!ncname(key)) syntax("An OPF id must be an XML name without a colon.");
            if (!ids.emplace(key).second) syntax("Duplicate package ID "+quote(key)+".");
            budget.charge(key.size());
        }
        if (depth==1) {package(n,a);return;}
        if (unknown_version) return;
        if (depth==2) {group(n,a);return;}
        if (depth==3) {
            ++children;
            if (section=="metadata") start_metadata(n,a);
            else if (section=="collection" && !book.collections.empty()) {
                auto& collection=book.collections.back();
                if (n.is(ns_opf,"link")) {
                    auto target=resolve(*this,pos(),path,required(a,"href"));
                    if (collection.role=="preview" && target.fragment.starts_with("epubcfi("))
                        err("OPF-076","Preview links cannot use EPUB CFI fragments.",pos());
                    budget.charge(target.path.size());
                    collection.links.emplace_back(std::move(target.path));
                } else if (n.is(ns_opf,"collection") && a.get("role")=="manifest")
                    collection.manifest=true;
            }
            else if (section=="manifest") {
                if (n.is(ns_opf,"item")) item(a);
                else syntax("Expected item in manifest.");
            } else if (section=="spine") {
                if (n.is(ns_opf,"itemref")) itemref(a);
                else syntax("Expected itemref in spine.");
            } else if (section=="guide") {
                if (n.is(ns_opf,"reference")) link(a,true);
                else syntax("Expected guide reference.");
            }
        } else if (one_of(section,"manifest","spine","metadata","guide"))
            syntax("Unexpected nested element in "+quote(section)+".");
    }
    void text(View s) override {
        if (depth==3 && section=="metadata") {
            if (value.size()+s.size()>MiB) limit("Metadata value exceeds 1 MiB.");
            value+=s;
        } else if (!trim(s).empty() && depth<=3 && one_of(section,"manifest","spine","guide"))
            syntax("Unexpected text in the package structure.");
    }
    void close(QName) override {
        if (depth==3 && section=="metadata" && !element.empty()) {metadata_value();element.clear();}
        if (depth==2) {
            if (!children && one_of(section,"guide","tours")) syntax("Empty "+section+" element.");
            section.clear();
        }
    }
    void finish() override;
};

void PackageReader::finish() {
    if (unknown_version) return;
    if (!metadata || !manifest || !spine) syntax("A package needs metadata, manifest and spine, in that order.");
    if (!titles || !languages || !identifiers) syntax("Include dc:title, dc:language and dc:identifier.");
    if (!unique.empty() && book.uid.empty()) err("OPF-030","unique-identifier must select a dc:identifier.");
    if (book.items.empty() || book.spine.empty()) syntax("Manifest and spine must not be empty.");
    if (v3 && modified!=1) syntax("Provide exactly one unrefined dcterms:modified timestamp.");
    if (v3 && nav!=1) syntax("Exactly one manifest item must have the nav property.");
    if (data_nav>1) syntax("At most one data navigation document is allowed.");
    if (book.preview) {
        if (book.source.empty()) warn("RSC-017","Identify the source of the preview.");
        else if (book.source==book.uid) syntax("A preview must identify a different source publication.");
    }
    for (const auto& collection:book.collections) {
        if (collection.role=="preview") {
            if (!collection.manifest || collection.links.empty())
                err("RSC-005","A preview needs a manifest collection and content links.",collection.pos);
            for (const auto& href:collection.links) {
                auto dest=book.find(href);
                if (!dest || !content_type(dest->type)) err("OPF-075","Previews must reference content documents.",collection.pos);
            }
        }
    }
    if (covers>1) syntax("Only one cover-image is permitted.");
    if (!page_map.empty() && !book.identifier(page_map)) warn("OPF-063","The referenced page map is absent.");
    for (const auto& [key,p] : refined)
        if (!ids.contains(key)) err("RSC-005","Metadata refines an unknown ID "+quote(key)+".",p);
    // Each refinement and fallback has at most one successor. Three colours avoid
    // traversing long chains for every start node, or recursing on untrusted input.
    Map<unsigned char> marks;
    for (const auto& [first,_] : refinements) {
        View key=first;
        std::vector<View> trail;
        for (;;) {
            auto found=refinements.find(key);
            if (found==refinements.end()) break;
            auto& state=marks[found->first];
            if (state) {
                if (state==1) err("OPF-065","Circular metadata refinement.");
                break;
            }
            state=1; trail.push_back(key); key=found->second;
        }
        for (auto k : trail) marks.find(k)->second=2;
    }
    if (!book.toc.empty()) {
        auto toc=book.identifier(book.toc);
        if (!toc) {
            err("OPF-049","Unknown spine toc ID "+quote(book.toc)+".");
            syntax("The toc attribute must reference an NCX resource.");
        } else if (toc->type!=ncx) err("OPF-050","The spine toc must identify an NCX.");
    }
    for (auto& item : book.items) {
        if (!item.fallback.empty()) {
            auto target=book.by_id.find(item.fallback);
            if (target==book.by_id.end()) err("OPF-040","Unknown fallback "+quote(item.fallback)+".",item.pos);
            else item.next=target->second;
        }
        if (!item.overlay.empty()) {
            auto overlay=book.identifier(item.overlay);
            if (!overlay || overlay->type!=smil || !content_type(item.type))
                err("RSC-005","media-overlay must reference a SMIL item from a content document.",item.pos);
        }
        if (v3 && item.type==smil && (!duration || !durations.contains(item.id)))
            err("RSC-005","Media overlays require individual and total duration metadata.",item.pos);
    }
    auto& items=book.items;
    std::vector<unsigned char> state(items.size(),0);
    std::vector<u32> trail;
    for (u32 i=0;i<items.size();++i) {
        if (state[i]) continue;
        auto node=i;
        trail.clear();
        while (node!=missing && !state[node]) {
            trail.push_back(node); state[node]=1; node=items[node].next;
        }
        if (node!=missing && state[node]==1)
            err("OPF-045","Circular fallback chain starting at "+quote(items[node].id)+".",items[node].pos);
        while (!trail.empty()) {
            u32 current=trail.back(); trail.pop_back();
            auto& r=items[current];
            if (r.next!=missing) {
                auto& target=items[r.next];
                r.fallback_content=content_type(target.type) || target.fallback_content;
                r.fallback_core=core_media(target.type) || target.fallback_core;
            }
            state[current]=2;
        }
    }
    u32 order=0;
    bool any_linear=false;
    for (auto& ref : book.spine) {
        auto item=book.identifier(ref.id);
        any_linear|=ref.linear;
        if (!item) {err("OPF-049","No manifest item with id "+quote(ref.id)+".",ref.pos);continue;}
        if (item->order!=missing) {
            if (!v3) err("OPF-034","Repeated EPUB 2 spine entry "+quote(ref.id)+".",ref.pos);
            else err("RSC-005","A manifest item can occur only once in the spine.",ref.pos);
            continue;
        }
        item->order=order++;
        item->in_spine=true;
        item->linear=ref.linear; item->fixed=ref.fixed.value_or(book.fixed);
        if (item->properties&DataNav) warn("OPF-077","Keep the data navigation document out of the spine.",ref.pos);
        if (!content_type(item->type) && !item->fallback_content && (v3 || item->type!="application/x-dtbook+xml")) {
            if (item->type==ncx || item->type==css)
                err("OPF-042","This media type cannot appear in the spine.",ref.pos);
            else if (item->type!="text/html")
                err(item->next==missing ? "OPF-043" : "OPF-044","A spine resource needs an XHTML or SVG fallback.",ref.pos);
        }
    }
    if (!any_linear && !book.spine.empty()) err("OPF-033","The spine needs at least one linear item.");
    // Carry layout through fallback chains without revisiting shared tails.
    for (auto& item : items) {
        if (item.order==missing) continue;
        u32 n=item.next;
        while (n!=missing && items[n].order==missing) {
            items[n].order=item.order;
            items[n].fixed=item.fixed;
            n=items[n].next;
        }
    }
}
} // namespace
bool read_package(Archive& zip,Xml& xml,Log& log,Budget& budget,const Entry& e,Package& pkg) {
    if (e.size>8*MiB) limit("Package document exceeds 8 MiB.");
    pkg.path=e.path;
    PackageReader visitor({log,e.path},pkg,budget);
    return xml.parse(zip,e,visitor) && !visitor.unknown_version;
}
} // namespace lint
