/* Private adapter for binary members. On any failure the caller uses the
 * regular archive reader so diagnostics and their order stay identical. */
int epublint_scan(struct libdeflate_decompressor* d, const void* in, size_t loaded, void* scratch,
                  size_t capacity, size_t size, u32 crc, u8* prefix, struct epublint_input* source) {
    struct epublint_window window = {size, prefix, 0, source, 0, false};
    size_t used = 0, tail = 0;
    size_t packed = loaded + (source ? source->unread : 0);
    enum libdeflate_result result;
    if (capacity < 262144 || !loaded) return 0;
    if (source && (loaded < 131072 || source->buffer != in || packed < loaded)) return 0;
    /* A cheap hint for high-entropy streams. The decoder still checks
     * the actual Huffman entry before consuming any code. */
    window.mostly_literals = packed >= size - size / 10;
    d->window = &window;
    result = libdeflate_deflate_decompress_ex(d, in, loaded, scratch, capacity, &used, &tail);
    d->window = NULL;
    return result == LIBDEFLATE_SUCCESS && (!source || !source->unread) &&
           window.retired + used == packed && !window.remaining && window.crc == crc;
}
