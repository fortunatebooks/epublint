#pragma once
#include <epublint/epublint.h>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string_view>

namespace epublint {
using Report = std::unique_ptr<epublint_report, decltype(&epublint_report_free)>;

inline Report check(epublint_report* raw) {
    if (!raw) throw std::bad_alloc();
    return Report(raw, &epublint_report_free);
}

inline Report validate(const char* path, epublint_session* session, uint32_t flags) {
    return check(epublint_validate_file_ex(session, path, flags));
}

inline Report validate(std::span<const std::byte> bytes, epublint_session* session, uint32_t flags) {
    return check(epublint_validate_bytes_ex(session, bytes.data(), bytes.size(), flags));
}

inline Report validate(const char* path, epublint_session* session = nullptr) {
    return validate(path, session, 0);
}

inline Report validate(std::span<const std::byte> bytes, epublint_session* session = nullptr) {
    return validate(bytes, session, 0);
}

inline Report validate_directory(const char* path, epublint_session* session = nullptr,
                                 uint32_t flags = 0) {
    return check(epublint_validate_directory(session, path, flags));
}

inline Report validate_resources(std::span<const epublint_resource> resources,
                                 epublint_session* session = nullptr, uint32_t flags = 0) {
    return check(epublint_validate_resources(session, resources.data(), resources.size(), flags));
}

inline bool complete(const Report& report) noexcept {
    return epublint_complete(report.get()) != 0;
}

inline std::string_view check_state(const Report& report, const char* name) noexcept {
    auto state = epublint_check_state(report.get(), name);
    return state ? state : "";
}

inline std::optional<epublint_totals> totals(const Report& report) noexcept {
    epublint_totals counts{};
    if (!epublint_get_totals(report.get(), &counts, sizeof counts)) return std::nullopt;
    return counts;
}

inline std::string_view json(const Report& report) {
    auto s = epublint_json(report.get());
    if (!s) throw std::bad_alloc();
    return s;
}

class Session {
    std::unique_ptr<epublint_session, decltype(&epublint_session_free)> handle{epublint_session_new(),
                                                                               &epublint_session_free};

  public:
    Session() {
        if (!handle) throw std::bad_alloc();
    }

    Report validate(const char* path, uint32_t flags) {
        return epublint::validate(path, handle.get(), flags);
    }

    Report validate(std::span<const std::byte> bytes, uint32_t flags) {
        return epublint::validate(bytes, handle.get(), flags);
    }

    Report validate(const char* path) { return validate(path, 0); }

    Report validate(std::span<const std::byte> bytes) { return validate(bytes, 0); }

    Report validate_directory(const char* path, uint32_t flags = 0) {
        return epublint::validate_directory(path, handle.get(), flags);
    }

    Report validate_resources(std::span<const epublint_resource> resources, uint32_t flags = 0) {
        return epublint::validate_resources(resources, handle.get(), flags);
    }

    void reset() { epublint_session_reset(handle.get()); }
};
} // namespace epublint
