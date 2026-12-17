#include <epublint/epublint.h>
#include <stdio.h>

/* The caller can also pass a persistent session for edits of the same publication. */
int main(int argc, char **argv) {
    if (argc != 2 || epublint_abi_version() != EPUBLINT_ABI_VERSION) return EPUBLINT_FAILURE;
    epublint_report *report = epublint_validate_file(NULL, argv[1]);
    if (!report) return EPUBLINT_FAILURE;
    epublint_finding issue;
    for (size_t i = 0; epublint_get(report, i, &issue); ++i) {
        printf("%s %s %s:%u:%u %s\n", issue.severity, issue.code, issue.path, issue.line,
               issue.column, issue.message);
    }
    int result = epublint_status(report);
    epublint_report_free(report);
    return result;
}
