#ifndef ZEN_HOST_FILE_H
#define ZEN_HOST_FILE_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Return bytes read + 1. A return of 1 means EOF and 0 means failure. */
size_t zen_host_read_chunk(size_t fd, uint8_t *dst, size_t capacity);

/* Return bytes read + 1 on EOF. Return 0 on failure or after reading a byte beyond capacity. */
size_t zen_host_read_file(size_t fd, uint8_t *dst, size_t capacity);

/* Return true after writing the whole slice. On failure a prefix may already have been written. */
bool zen_host_write_slice(size_t fd, const uint8_t *data, size_t length);
/* The most recent write on this thread, preserved across buffer cleanup. */
int zen_host_write_error(void);

#ifdef __cplusplus
}
#endif

#endif
