#include "os_posix.h"
#include <errno.h>
#include <unistd.h>

size_t os_read(int32_t fd, size_t address, size_t length) {
    ssize_t n;
    do n = read(fd, (void *)(uintptr_t)address, length); while (n < 0 && errno == EINTR);
    return (size_t)n;
}

size_t os_write(int32_t fd, const uint8_t *bytes, size_t size, size_t start) {
    if (start > size) return SIZE_MAX;
    if (start == size) return 0;
    ssize_t n;
    do n = write(fd, bytes + start, size - start); while (n < 0 && errno == EINTR);
    return (size_t)n;
}
