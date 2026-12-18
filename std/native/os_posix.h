#ifndef ZEN_STD_OS_POSIX_H
#define ZEN_STD_OS_POSIX_H

#include <stddef.h>
#include <stdint.h>

// POSIX ssize_t converted to size_t. An error is SIZE_MAX.
size_t os_read(int32_t fd, size_t address, size_t length);
size_t os_write(int32_t fd, const uint8_t *bytes, size_t size, size_t start);

#endif
