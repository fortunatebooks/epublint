#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct libdeflate_decompressor;

/* Optional file source. The first chunk is already in buffer. The reader
 * must fill exactly the requested number of bytes or return zero. */
struct epublint_input {
    unsigned char* buffer;
    size_t unread;
    void* context;
    int (*read)(void*, unsigned char*, size_t);
};

/* XML consumes each chunk synchronously. Return zero to abort. No C++
 * exception may cross the decoder, and the buffer is reused on return. */
struct epublint_output {
    void* context;
    int (*write)(void*, const unsigned char*, size_t);
};

enum epublint_inflate_result {
    EPUBLINT_INFLATE_OK,
    EPUBLINT_INFLATE_DAMAGED,
    EPUBLINT_INFLATE_OVERSIZE,
    EPUBLINT_INFLATE_TRAILING,
    EPUBLINT_INFLATE_INTEGRITY
};

enum epublint_inflate_result epublint_inflate(struct libdeflate_decompressor*, const void* data,
                                              size_t loaded, void* scratch, size_t capacity, size_t size,
                                              uint32_t crc, unsigned char* prefix,
                                              struct epublint_input* source,
                                              struct epublint_output* output);

int epublint_scan(struct libdeflate_decompressor*, const void* data, size_t loaded, void* scratch,
                  size_t capacity, size_t size, uint32_t crc, unsigned char* prefix,
                  struct epublint_input* source);

#ifdef __cplusplus
}
#endif
