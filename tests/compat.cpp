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
    return file && bytes && edited && epublint_status(report.get()) == EPUBLINT_INVALID ? 0 : 1;
}
