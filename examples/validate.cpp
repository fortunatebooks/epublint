#include <epublint/epublint.hpp>
#include <algorithm>
#include <iostream>

int main(int argc, char** argv) {
    if (argc < 2) return EPUBLINT_FAILURE;
    epublint::Session session;
    int result = 0;
    for (int i = 1; i < argc; ++i) {
        auto report = session.validate(argv[i]);
        std::cout << epublint::json(report) << '\n';
        result = std::max(result, epublint_status(report.get()));
    }
    return result;
}
