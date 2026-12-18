/* Private adapter for the pinned decoder. The caller owns every buffer. */
enum epublint_inflate_result epublint_inflate(struct libdeflate_decompressor* d, const void* in,
    size_t loaded, void* scratch, size_t capacity, size_t size, u32 crc, u8* prefix,
    struct epublint_input* source, struct epublint_output* output) {
    struct epublint_window window = {size, prefix, 0, source, 0, false, output, false};
    size_t used = 0, tail = 0;
    size_t packed = loaded + (source ? source->unread : 0);
    enum libdeflate_result result;
    u8* end;
    /* We slide at a block boundary if at least half the buffer is full.
     * The free half must fit an entire 65,535-byte stored block. */
    if (capacity < 131072 || !loaded) return EPUBLINT_INFLATE_DAMAGED;
    if (source && (loaded < 131072 || source->buffer != in || packed < loaded))
        return EPUBLINT_INFLATE_DAMAGED;
    /* A cheap hint for high-entropy streams. The decoder still checks
     * the actual Huffman entry before consuming any code. */
    window.mostly_literals = !output && packed >= size - size / 10;
    d->window = &window;
    result = libdeflate_deflate_decompress_ex(d, in, loaded, scratch, capacity, &used, &tail);
    d->window = NULL;
    if (window.oversized) return EPUBLINT_INFLATE_OVERSIZE;
    if (result != LIBDEFLATE_SUCCESS) return EPUBLINT_INFLATE_DAMAGED;
    if ((source && source->unread) || window.retired + used != packed) return EPUBLINT_INFLATE_TRAILING;
    /* Only emit the last chunk after libdeflate has checked that it never
     * consumed the implicit zero padding used for lookahead at EOF. */
    end = (u8*)scratch + tail;
    if (!epublint_slide(&window, scratch, &end, true))
        return window.oversized ? EPUBLINT_INFLATE_OVERSIZE : EPUBLINT_INFLATE_DAMAGED;
    if (window.remaining || window.crc != crc) return EPUBLINT_INFLATE_INTEGRITY;
    return EPUBLINT_INFLATE_OK;
}

/* Binary scans can fall back to the regular reader in manifest order. */
int epublint_scan(struct libdeflate_decompressor* d, const void* in, size_t loaded, void* scratch,
                  size_t capacity, size_t size, u32 crc, u8* prefix, struct epublint_input* source) {
    return epublint_inflate(d, in, loaded, scratch, capacity, size, crc, prefix, source, NULL) ==
           EPUBLINT_INFLATE_OK;
}
