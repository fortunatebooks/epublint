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

int epublint_scan(struct libdeflate_decompressor*, const void* data, size_t loaded, void* scratch,
                  size_t capacity, size_t size, uint32_t crc, unsigned char* prefix,
                  struct epublint_input* source);

#ifdef __cplusplus
}
#endif
