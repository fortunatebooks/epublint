#pragma once
#include <epublint/epublint.h>
#include <memory>
#include <new>
#include <span>
#include <string_view>

namespace epublint {
using Report = std::unique_ptr<epublint_report, decltype(&epublint_report_free)>;

inline Report check(epublint_report* raw) {
    if (!raw) throw std::bad_alloc();
    return Report(raw, &epublint_report_free);
}

inline Report validate(const char* path, epublint_session* session = nullptr, uint32_t flags = 0) {
    return check(epublint_validate_file_ex(session, path, flags));
}

inline Report validate(std::span<const std::byte> bytes, epublint_session* session = nullptr,
                       uint32_t flags = 0) {
    return check(epublint_validate_bytes_ex(session, bytes.data(), bytes.size(), flags));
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

    Report validate(const char* path, uint32_t flags = 0) {
        return epublint::validate(path, handle.get(), flags);
    }

    Report validate(std::span<const std::byte> bytes, uint32_t flags = 0) {
        return epublint::validate(bytes, handle.get(), flags);
    }

    void reset() { epublint_session_reset(handle.get()); }
};
} // namespace epublint
