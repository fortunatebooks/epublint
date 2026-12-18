/* Internal to the bundled libdeflate translation unit. No global state. */
#include "epublint_scan.h"

struct epublint_window {
    size_t remaining;
    u8* prefix;
    u32 crc;
    struct epublint_input* source;
    size_t retired;
    bool mostly_literals;
    struct epublint_output* output;
    bool oversized;
};

/* Leave eight bytes before the new cursor. A stored block or end-of-stream
 * can rewind by up to one bit buffer of prefetched, unconsumed bytes. */
static bool epublint_refill(struct epublint_window* w, const u8** next, const u8** end,
                            const u8** fast_end) {
    struct epublint_input* src = w->source;
    u8* base = src->buffer;
    size_t discard, keep, take;
    if (*next - base <= 8) return false;
    discard = (size_t)(*next - base) - 8;
    keep = (size_t)(*end - *next) + 8;
    take = MIN(discard, src->unread);
    memmove(base, base + discard, keep);
    if (!src->read(src->context, base + keep, take)) return false;
    w->retired += discard;
    src->unread -= take;
    *next = base + 8;
    *end = base + keep + take;
    *fast_end = *end - MIN(keep + take, FASTLOOP_MAX_BYTES_READ);
    return true;
}

/* Deflate can refer to the previous 32 KiB. Retain those bytes contiguously
 * at the start of the buffer, so the upstream distance checks still apply.
 * Hash each emitted byte exactly once, including the last history window. */
static bool epublint_slide(struct epublint_window* window, u8* out, u8** next, bool last) {
    const size_t history = last ? 0 : DEFLATE_MAX_MATCH_OFFSET;
    const size_t available = (size_t)(*next - out);
    size_t n;
    if (available > window->remaining) {
        window->oversized = true;
        return false;
    }
    if (available < history) return false;
    n = available - history;
    if (window->prefix && n) {
        memcpy(window->prefix, out, n < 64 ? n : 64);
        window->prefix = NULL;
    }
    if (n && window->output && !window->output->write(window->output->context, out, n)) return false;
    window->crc = libdeflate_crc32(window->crc, out, n);
    window->remaining -= n;
    if (!last) {
        memmove(out, out + n, history);
        *next = out + history;
    }
    return true;
}
