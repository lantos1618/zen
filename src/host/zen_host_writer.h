#ifndef ZEN_HOST_WRITER_H
#define ZEN_HOST_WRITER_H

#include <stddef.h>
#include <stdint.h>

/* Return bytes written + 2, 1 for would-block, or 0 on error. */
size_t zen_host_write_some(size_t fd, size_t begin, const uint8_t *bytes, size_t length);

#endif
