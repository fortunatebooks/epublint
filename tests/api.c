#include <epublint/epublint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr)                                                                                        \
    do {                                                                                                   \
        if (!(expr)) {                                                                                     \
            fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #expr);                                   \
            return 1;                                                                                      \
        }                                                                                                  \
    } while (0)

int main(void) {
    const char invalid[] = {0x50, 0x4b, 0x03, 0x04};
    epublint_finding finding;
    epublint_session* session = epublint_session_new();
    CHECK(session && epublint_abi_version() == EPUBLINT_ABI_VERSION);
    epublint_report* r = epublint_validate_bytes(session, invalid, sizeof invalid);
    epublint_session_reset(session);
    epublint_session_free(session);
    CHECK(r && epublint_status(r) == EPUBLINT_INVALID);
    CHECK(EPUBLINT_ABI_VERSION == 1 && EPUBLINT_REPORT_SCHEMA_VERSION == 1);
    CHECK(!epublint_complete(r) && !epublint_complete(NULL));
    CHECK(!strcmp(epublint_check_state(r, "archive"), "partial"));
    CHECK(!strcmp(epublint_check_state(r, "package"), "skipped"));
    CHECK(!strcmp(epublint_check_state(r, "accessibility"), "disabled"));
    CHECK(!epublint_check_state(r, "unknown") && !epublint_check_state(r, NULL));
    CHECK(!epublint_check_state(NULL, "archive"));
    epublint_totals counts = {0};
    CHECK(!epublint_get_totals(NULL, &counts, sizeof counts));
    CHECK(!epublint_get_totals(r, NULL, sizeof counts));
    CHECK(!epublint_get_totals(r, &counts, sizeof counts - 1));
    CHECK(!epublint_get_totals(r, &counts, sizeof counts + 1));
    CHECK(counts.fatal == 0);
    CHECK(epublint_get_totals(r, &counts, sizeof counts));
    CHECK(counts.fatal == 1 && counts.messages_truncated == 0);
    CHECK(epublint_count(r) == 2 && epublint_get(r, 1, &finding));
    CHECK(strcmp(finding.severity, "FATAL") == 0);
    epublint_detail detail;
    CHECK(epublint_get_detail(r, 1, &detail, sizeof detail));
    CHECK(!epublint_get_detail(r, 1, &detail, sizeof detail - 1));

    struct {
        epublint_detail d;
        const char* extra;
    } larger;

    CHECK(!epublint_get_detail(r, 1, &larger.d, sizeof larger));
    CHECK(!*detail.excerpt && !*detail.suggestion);
    CHECK(!epublint_get_detail(r, 2, &detail, sizeof detail));
    CHECK(!epublint_get_detail(r, 0, NULL, sizeof detail));
    CHECK(!epublint_get(r, 2, &finding));
    CHECK(strstr(epublint_json(r), "\"nFatal\":1"));
    epublint_report_free(r);
    r = epublint_validate_bytes_ex(NULL, invalid, sizeof invalid, UINT32_MAX);
    CHECK(epublint_status(r) == EPUBLINT_FAILURE);
    CHECK(!epublint_complete(r));
    CHECK(epublint_get_totals(r, &counts, sizeof counts));
    CHECK(!strcmp(epublint_check_state(r, "accessibility"), "disabled"));
    CHECK(counts.fatal == 1 && strstr(epublint_json(r), "\"status\":2"));
    epublint_report_free(r);
    r = epublint_validate_bytes(NULL, NULL, 1);
    CHECK(epublint_status(r) == EPUBLINT_FAILURE);
    epublint_report_free(r);
    CHECK(epublint_status(NULL) == EPUBLINT_FAILURE);
    epublint_report_free(NULL);
    epublint_session_free(NULL);
    return 0;
}
