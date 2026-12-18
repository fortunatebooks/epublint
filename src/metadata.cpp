#include "metadata.hpp"

namespace lint {
namespace {
// Three-letter identifiers from the Library of Congress MARC Code List for
// Relators, https://id.loc.gov/vocabulary/relators (December 2026).
constexpr View relators =
    "abr acp act adi adp aft anc anl anm ann ant ape apl app aqt arc ard arr art asg asn ato "
    "att auc aud aue aui aup aus aut bdd bjd bka bkd bkp blw bnd bpd brd brl bsl cad cas ccp "
    "chr cli cll clr clt cmm cmp cmt cnd cng cns coe col com con cop cor cos cot cou cov cpc "
    "cpe cph cpl cpt cre crp crr crt csl csp cst ctb cte ctg ctr cts ctt cur cwt dbd dbp dfd "
    "dfe dft dgc dgg dgs dis djo dln dnc dnr dpc dpt drm drt dsr dst dtc dte dtm dto dub edc "
    "edd edm edt egr elg elt eng enj etr evp exp fac fds fld flm fmd fmk fmo fmp fnd fon fpy "
    "frg gdv gis his hnr hst ill ilu ink ins inv isb itr ive ivr jud jug lbr lbt ldr led lee "
    "lel len let lgd lie lil lit lsa lse lso ltg ltr lyr mcp mdc med mfp mfr mka mod mon mrb "
    "mrk msd mte mtk mup mus mxe nan nrt onp opn org orm osp oth own pad pan pat pbd pbl pdr "
    "pfr pht plt pma pmn pnc pop ppm ppt pra prc prd pre prf prg prm prn pro prp prs prt prv "
    "pta pte ptf pth ptt pup rap rbr rcd rce rcp rdd red ren res rev rpc rps rpt rpy rse rsg "
    "rsp rsr rst rth rtm rxa sad sce scl scr sde sds sec sfx sgd sgn sht sll sng spk spn spy "
    "srv std stg stl stm stn str swd tad tau tcd tch ths tld tlg tlh tlp trc trl tyd tyg uvp "
    "vac vdg vfx voc wac wal wam wat waw wdc wde wfs wft wfw win wit wpr wst wts";

constexpr size_t code_number(View word) {
    return (size_t(word[0] - 'a') * 26 + (word[1] - 'a')) * 26 + (word[2] - 'a');
}

constexpr auto known_marc = []() consteval {
    std::array<u64, (26 * 26 * 26 + 63) / 64> bits{};
    words(relators, [&](View word) {
        if (word.size() != 3) throw "invalid MARC identifier";
        auto n = code_number(word);
        bits[n / 64] |= u64(1) << (n % 64);
    });
    return bits;
}();

struct Constraint {
    View name;
    View targets;
    bool repeatable = false;
};

// The index in the table is also the bit position in a target's cardinality mask.
constexpr Constraint refinements[] = {
    {"authority", "subject"},
    {"term", "subject"},
    {"collection-type", "belongs-to-collection"},
    {"display-seq", {}},
    {"file-as", {}},
    {"group-position", {}},
    {"identifier-type", "identifier source"},
    {"role", "creator contributor publisher", true},
    {"source-of", "source"},
    {"title-type", "title"},
    {"belongs-to-collection", "belongs-to-collection", true},
};
static_assert(std::size(refinements) <= 32);
constexpr u32 subject_pair = 3;

struct Single {
    View property;
    View values;
};

constexpr Single publication_properties[] = {
    {"rendition:layout", "pre-paginated reflowable roll"},
    {"rendition:orientation", "landscape portrait auto"},
    {"rendition:spread", "none landscape portrait both auto"},
    {"rendition:flow", "auto paginated scrolled-continuous scrolled-doc"},
    {"media:active-class", {}},
    {"media:playback-active-class", {}},
};
} // namespace

bool marc_role(View code) {
    if (code.starts_with("oth.") && code.size() > 4) return true;
    if (code.size() != 3 ||
        !std::all_of(code.begin(), code.end(), [](char x) { return x >= 'a' && x <= 'z'; }))
        return false;
    auto n = code_number(code);
    return known_marc[n / 64] & (u64(1) << (n % 64));
}

bool accessibility_term(View term) {
    return one_of(term, "a11y:certifiedBy", "a11y:certifierCredential", "a11y:certifierReport",
                  "a11y:contactEmail", "a11y:exemption");
}

void Metadata::property(Context c, View name, std::optional<View> refinement, View value, Pos at) {
    if (name == "schema:accessibilityFeature") accessibility |= value != "none" && !value.empty();
    if (name == "rendition:spread" && value == "portrait")
        c.warn("OPF-086", "The portrait-only spread setting is deprecated.", at);
    if (name == "source-of" && value != "pagination")
        c.err("RSC-005", "Expected pagination as the source-of value.", at);
    for (u32 i = 0; i < std::size(publication_properties); ++i) {
        auto [property_name, allowed] = publication_properties[i];
        if (name != property_name) continue;
        if (singles & (1u << i)) c.err("RSC-005", "Repeated publication property " + quote(name) + ".", at);
        singles |= 1u << i;
        if (refinement) c.err("RSC-005", quote(name) + " applies to the publication as a whole.", at);
        if (!allowed.empty() && !has(allowed, value))
            c.err("RSC-005", "Invalid " + quote(name) + " value.", at);
        return;
    }
    for (u32 i = 0; i < std::size(refinements); ++i) {
        const auto& r = refinements[i];
        if (name != r.name) continue;
        // PackageReader already reported a malformed refines attribute.
        if (refinement && refinement->starts_with('#') && refinement->size() > 1)
            pending.push_back({std::string(refinement->substr(1)), at, i});
        else if (!refinement && !r.targets.empty() && name != "belongs-to-collection")
            c.err("RSC-005", "The " + quote(name) + " property requires a refines target.", at);
        return;
    }
    if (one_of(name, "rendition:viewport", "meta-auth")) {
        c.warn("OPF-086", "Deprecated metadata property " + quote(name) + ".", at);
        return;
    }
    if (one_of(name, "alternate-script", "media:duration", "media:narrator", "dcterms:modified",
               "pageBreakSource", "source-language", "target-language") ||
        accessibility_term(name))
        return;
    if (name.find(':') == View::npos || name.starts_with("rendition:") || name.starts_with("media:") ||
        name.starts_with("a11y:"))
        c.err("OPF-027", "Unrecognized metadata property " + quote(name) + ".", at);
}

void Metadata::finish(Context c) const {
    Map<u32> seen;
    for (const auto& ref : pending) {
        const auto& rule = refinements[ref.rule];
        auto kind = kinds.find(ref.target);
        if (!rule.targets.empty() && (kind == kinds.end() || !has(rule.targets, kind->second)))
            c.err("RSC-005", "The target of " + quote(rule.name) + " has the wrong metadata type.", ref.at);
        if (rule.repeatable) continue;
        auto& mask = seen[ref.target];
        if (mask & (1u << ref.rule))
            c.err("RSC-005", "Duplicate " + quote(rule.name) + " for this target.", ref.at);
        mask |= 1u << ref.rule;
    }
    for (const auto& ref : pending) {
        if (ref.rule < 2 && (seen.at(ref.target) & subject_pair) != subject_pair)
            c.err("RSC-005", "Use authority and term together for a subject.", ref.at);
    }
}
} // namespace lint
