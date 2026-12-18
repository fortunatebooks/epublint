#ifndef EPUBLINT_H
#define EPUBLINT_H
#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(EPUBLINT_EXPORTS)
#define EPUBLINT_API __declspec(dllexport)
#elif defined(_WIN32) && defined(EPUBLINT_DLL)
#define EPUBLINT_API __declspec(dllimport)
#elif defined(__GNUC__)
#define EPUBLINT_API __attribute__((visibility("default")))
#else
#define EPUBLINT_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define EPUBLINT_ABI_VERSION 1
#define EPUBLINT_REPORT_SCHEMA_VERSION 1
typedef struct epublint_session epublint_session;
typedef struct epublint_report epublint_report;

enum { EPUBLINT_OK = 0, EPUBLINT_INVALID = 1, EPUBLINT_FAILURE = 2 };

EPUBLINT_API uint32_t epublint_abi_version(void);
EPUBLINT_API const char* epublint_version(void);

/* A session reuses validated resource summaries across revisions of one book.
   Pass NULL for a stateless check. Use one session per concurrent caller. */
EPUBLINT_API epublint_session* epublint_session_new(void);
EPUBLINT_API void epublint_session_reset(epublint_session* session);
EPUBLINT_API void epublint_session_free(epublint_session* session);

/* Synchronous. The UTF-8 filename or immutable bytes need only live for this call.
   NULL return signals an allocation/internal failure. No exceptions cross the ABI. */
EPUBLINT_API epublint_report* epublint_validate_file(epublint_session* session, const char* path);
EPUBLINT_API epublint_report* epublint_validate_bytes(epublint_session* session, const void* data,
                                                      size_t size);

/* Extra options are per call. Zero gives the original behavior. Unknown bits
   are a tool failure. EXCERPTS can include publication text in JSON.
   ACCESSIBILITY adds static checks. Their errors affect the result. REVIEW
   findings are questions for a person and never change the exit status. */
enum { EPUBLINT_EXCERPTS = 1u, EPUBLINT_ACCESSIBILITY = 2u, EPUBLINT_DEPENDENCIES = 4u };

EPUBLINT_API epublint_report* epublint_validate_file_ex(epublint_session* session, const char* path,
                                                        uint32_t flags);
EPUBLINT_API epublint_report* epublint_validate_bytes_ex(epublint_session* session, const void* data,
                                                         size_t size, uint32_t flags);

/* Check loose resources without building a ZIP. Paths are UTF-8 relative to
   the publication root, with forward slashes. Each file uses one contiguous buffer.
   Keep all names, bytes or files unchanged until this call returns. These
   functions do not run ZIP integrity checks. Check the final export too. */
typedef struct epublint_resource {
    const char* path;
    const void* data;
    size_t size;
} epublint_resource;

EPUBLINT_API epublint_report* epublint_validate_resources(epublint_session* session,
                                                          const epublint_resource* resources, size_t count,
                                                          uint32_t flags);
EPUBLINT_API epublint_report* epublint_validate_directory(epublint_session* session, const char* directory,
                                                          uint32_t flags);

/* EPUBLINT_DEPENDENCIES collects distinct local source/target relationships.
   Borrowed strings are valid until report_free. Fall back to a complete
   refresh on truncation or an incomplete validation. */
EPUBLINT_API size_t epublint_dependency_count(const epublint_report* report);
EPUBLINT_API int epublint_dependency(const epublint_report* report, size_t index, const char** source,
                                     const char** target);
EPUBLINT_API int epublint_dependencies_truncated(const epublint_report* report);

/* A report outlives its session. Strings are UTF-8, borrowed until report_free.
   Access a given report on one thread at a time. JSON is serialized on demand. */
EPUBLINT_API int epublint_status(const epublint_report* report);
EPUBLINT_API const char* epublint_json(epublint_report* report);
EPUBLINT_API size_t epublint_count(const epublint_report* report);

/* A completed check can reject a book. A check with no errors can still be
   incomplete, e.g. if an encrypted chapter could not be examined. The original
   status codes are independent of coverage. NULL reports are incomplete. */
EPUBLINT_API int epublint_complete(const epublint_report* report);

/* Names: archive, container, package, documents, stylesheets, media,
   references, accessibility. Returns a static string ("complete", "partial",
   "skipped", "disabled", "notApplicable") or NULL for an unknown name,
   NULL name or NULL report. See docs/report.md for the scope of each check. */
EPUBLINT_API const char* epublint_check_state(const epublint_report* report, const char* name);

/* This layout is frozen for ABI 1. Future additions will use separate
   functions. Totals include findings omitted from a sampled report. Accessibility
   errors and warnings are subsets of errors and warnings. Pass sizeof(*out).
   Returns 0 for NULL arguments or an incorrect size, leaving out untouched. */
typedef struct epublint_totals {
    uint64_t fatal, errors, warnings, reviews;
    uint64_t accessibility_errors, accessibility_warnings;
    uint32_t messages_truncated;
} epublint_totals;

EPUBLINT_API int epublint_get_totals(const epublint_report* report, epublint_totals* out, size_t out_size);

typedef struct epublint_finding {
    const char* code;
    const char* severity;
    const char* message;
    const char* path;
    uint32_t line; /* 1-based, zero when unavailable */
    uint32_t column;
} epublint_finding;

EPUBLINT_API int epublint_get(const epublint_report* report, size_t index, epublint_finding* out);

/* Pass sizeof(epublint_detail) for out_size. A size mismatch returns 0.
   Optional values are empty strings when unavailable. These strings have
   the same lifetime as epublint_finding. A suggestion is a candidate archive
   path for RSC-007 or an ID without the # for RSC-012, never a replacement URL. */
typedef struct epublint_detail {
    const char* target_path;
    const char* target_id;
    const char* suggestion;
    const char* excerpt;
    const char* help;
    const char* reference;
} epublint_detail;

EPUBLINT_API int epublint_get_detail(const epublint_report* report, size_t index, epublint_detail* out,
                                     size_t out_size);
/* Optional translated repair guidance for a diagnostic ID. Languages: de, es, fr.
   Returns a static UTF-8 string, or NULL for an unsupported ID or language.
   The technical finding, status and JSON are independent of this presentation. */
EPUBLINT_API const char* epublint_advice(const char* code, const char* language);
EPUBLINT_API uint32_t epublint_cache_hits(const epublint_report* report);
EPUBLINT_API void epublint_report_free(epublint_report* report);

#ifdef __cplusplus
}
#endif
#endif
