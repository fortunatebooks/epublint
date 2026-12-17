#include <epublint/epublint.h>
#include "book.hpp"
#include <new>

struct epublint_session {
    lint::Cache cache;
};

struct epublint_report : lint::Report {};

namespace {
template <class F> epublint_report* run(epublint_session* session, F make_input) noexcept {
    try {
        auto result = std::make_unique<epublint_report>();
        try {
            auto source = make_input();
            lint::validate(source, *result, session ? &session->cache : nullptr);
        } catch (const lint::Stop& e) {
            result->failure = lint::View(e.code) == "LINT-002";
            result->add(e.severity, e.code, e.path, {}, e.reason);
            if (session) session->cache = {};
        }
        return result.release();
    } catch (...) {
        if (session) session->cache.resources.clear();
        return nullptr;
    }
}
} // namespace

extern "C" {
uint32_t epublint_abi_version(void) {
    return EPUBLINT_ABI_VERSION;
}

const char* epublint_version(void) {
    return EPUBLINT_VERSION;
}

epublint_session* epublint_session_new(void) {
    try {
        return new epublint_session{};
    } catch (...) {
        return nullptr;
    }
}

void epublint_session_reset(epublint_session* session) {
    if (session) session->cache = {};
}

void epublint_session_free(epublint_session* session) {
    delete session;
}

epublint_report* epublint_validate_file(epublint_session* session, const char* path) {
    return run(session, [&] { return lint::Input(path); });
}

epublint_report* epublint_validate_bytes(epublint_session* session, const void* data, size_t size) {
    return run(session, [&] {
        if (!data && size) throw lint::Stop{"LINT-002", "Null input with nonzero length."};
        return lint::Input(size ? lint::View(static_cast<const char*>(data), size) : lint::View{});
    });
}

int epublint_status(const epublint_report* report) {
    return report ? report->status() : EPUBLINT_FAILURE;
}

const char* epublint_json(epublint_report* report) {
    try {
        return report ? report->json() : nullptr;
    } catch (...) {
        return nullptr;
    }
}

size_t epublint_count(const epublint_report* report) {
    return report ? report->issues.size() : 0;
}

int epublint_get(const epublint_report* report, size_t index, epublint_finding* out) {
    if (!report || !out || index >= report->issues.size()) return 0;
    auto& i = report->issues[index];
    *out = {i.code, lint::name(i.severity), i.text.c_str(), i.path.c_str(), i.pos.line, i.pos.column};
    return 1;
}

uint32_t epublint_cache_hits(const epublint_report* report) {
    return report ? report->cache_hits : 0;
}

void epublint_report_free(epublint_report* report) {
    delete report;
}
}
