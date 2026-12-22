#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif

#include "zen_host_file.h"

#include <errno.h>
#include <limits.h>
#include <unistd.h>

size_t zen_host_read_chunk(size_t fd, uint8_t *dst, size_t capacity) {
    if (fd > (size_t)INT_MAX || capacity == 0 ||
        capacity > (size_t)SSIZE_MAX) {
        return ZEN_READ_FAILED;
    }

    ssize_t count;
    do {
        count = read((int)fd, dst, capacity);
    } while (count < 0 && errno == EINTR);

    return count < 0 ? ZEN_READ_FAILED : (size_t)count + ZEN_READ_BIAS;
}

size_t zen_host_read_file(size_t fd, uint8_t *dst, size_t capacity) {
    size_t used = 0;
    while (used < capacity) {
        const size_t result = zen_host_read_chunk(fd, dst + used, capacity - used);
        if (result == ZEN_READ_FAILED) return ZEN_READ_FAILED;
        if (result == ZEN_READ_EOF) return used + ZEN_READ_BIAS;
        used += result - ZEN_READ_BIAS;
    }
    uint8_t extra;
    return zen_host_read_chunk(fd, &extra, sizeof extra) == ZEN_READ_EOF ? used + ZEN_READ_BIAS : ZEN_READ_FAILED;
}

bool zen_host_write_slice(size_t fd, const uint8_t *data, size_t length) {
    if (fd > (size_t)INT_MAX ||
        length > (size_t)SSIZE_MAX ||
        (length != 0 && data == NULL)) return false;

    while (length != 0) {
        const ssize_t count = write((int)fd, data, length);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return false;
        data += count;
        length -= (size_t)count;
    }
    return true;
}
