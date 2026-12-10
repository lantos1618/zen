#define _POSIX_C_SOURCE 200809L
#include "zen_host_writer.h"

#include <errno.h>
#include <limits.h>
#include <unistd.h>

size_t zen_host_write_some(size_t fd, size_t begin, const uint8_t *bytes, size_t length) {
    if (fd > INT_MAX || begin >= length || !bytes) return 0;
    size_t remaining = length - begin;
    if (remaining > SSIZE_MAX) remaining = SSIZE_MAX;
    ssize_t written;
    do {
        written = write((int)fd, bytes + begin, remaining);
    } while (written < 0 && errno == EINTR);
    if (written > 0) return (size_t)written + 2;
    if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return 1;
    return 0;
}
