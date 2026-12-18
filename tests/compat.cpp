// Existing clients can bind the original signatures, including function pointers.
#include <epublint/epublint.hpp>

int main() {
    using namespace epublint;
    using Buffer = std::span<const std::byte>;
    Report (*file)(const char*, epublint_session*) = &validate;
    Report (*bytes)(Buffer, epublint_session*) = &validate;
    Report (Session::*edited)(const char*) = &Session::validate;
    Report (Session::*memory)(Buffer) = &Session::validate;
    Session session;
    auto report = (session.*memory)(Buffer{});
    if (complete(report)) return 1;
    auto counts = totals(report);
    if (!counts || !counts->fatal || check_state(report, "archive") != "partial" ||
        !check_state(report, "unknown").empty())
        return 1;
    const epublint_resource draft[] = {{"mimetype", "test", 4}};
    auto unpacked = session.validate_resources(draft, EPUBLINT_DEPENDENCIES);
    if (epublint_status(unpacked.get()) != EPUBLINT_INVALID ||
        json(unpacked).find("archiveChecked") == std::string_view::npos)
        return 1;
    auto missing = session.validate_directory("");
    if (epublint_status(missing.get()) != EPUBLINT_FAILURE) return 1;
    return file && bytes && edited && epublint_status(report.get()) == EPUBLINT_INVALID ? 0 : 1;
}
