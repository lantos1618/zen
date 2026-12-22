#ifndef ZEN_HOST_FILE_H
#define ZEN_HOST_FILE_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The byte count is biased by one so an empty read differs from failure. */
enum { ZEN_READ_FAILED = 0, ZEN_READ_BIAS = 1, ZEN_READ_EOF = ZEN_READ_BIAS };
size_t zen_host_read_chunk(size_t fd, uint8_t *dst, size_t capacity);

/* Return bytes read + 1 on EOF. Return 0 on failure or after reading a byte beyond capacity. */
size_t zen_host_read_file(size_t fd, uint8_t *dst, size_t capacity);

/* Return true after writing the whole slice. On failure a prefix may already have been written. */
bool zen_host_write_slice(size_t fd, const uint8_t *data, size_t length);
bool zen_host_publish_inspection(size_t sink, const uint8_t *name, size_t name_len,
                                 const uint8_t *bytes, size_t length, const uint8_t *error, size_t error_len);

#ifdef __cplusplus
}
#endif

#endif
