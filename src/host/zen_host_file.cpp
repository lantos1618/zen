#include "zen_host_file.h"

#include <cerrno>
#include <climits>
#include <limits>
#include <unistd.h>

size_t zen_host_read_chunk(size_t fd, uint8_t *dst, size_t capacity) {
    if (fd > static_cast<size_t>(INT_MAX) || capacity == 0 ||
        capacity > static_cast<size_t>(std::numeric_limits<ssize_t>::max())) {
        return 0;
    }

    ssize_t count;
    do {
        count = ::read(static_cast<int>(fd), dst, capacity);
    } while (count < 0 && errno == EINTR);

    return count < 0 ? 0 : static_cast<size_t>(count) + 1;
}

size_t zen_host_read_file(size_t fd, uint8_t *dst, size_t capacity) {
    size_t used = 0;
    while (used < capacity) {
        const size_t result = zen_host_read_chunk(fd, dst + used, capacity - used);
        if (result == 0) return 0;
        if (result == 1) return used + 1;
        used += result - 1;
    }
    uint8_t extra;
    return zen_host_read_chunk(fd, &extra, 1) == 1 ? used + 1 : 0;
}

static thread_local int write_error;

int zen_host_write_error(void) { return write_error; }

bool zen_host_write_slice(size_t fd, const uint8_t *data, size_t length) {
    write_error = 0;
    if (fd > static_cast<size_t>(INT_MAX) ||
        length > static_cast<size_t>(std::numeric_limits<ssize_t>::max()) ||
        (length != 0 && data == nullptr)) {
        write_error = EINVAL;
        return false;
    }

    while (length != 0) {
        const ssize_t count = ::write(static_cast<int>(fd), data, length);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            write_error = count < 0 ? errno : EIO;
            return false;
        }
        data += count;
        length -= static_cast<size_t>(count);
    }
    return true;
}
