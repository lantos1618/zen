#define _POSIX_C_SOURCE 200809L
#include "events.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <string.h>
#include <time.h>

enum { max_slots = 1024 };

size_t events_clock_ms(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) return SIZE_MAX;
    return (size_t)now.tv_sec * 1000 + (size_t)now.tv_nsec / 1000000;
}

bool events_nonblocking(int32_t fd) {
    int flags;
    do flags = fcntl(fd, F_GETFL); while (flags < 0 && errno == EINTR);
    if (flags < 0) return false;
    if (flags & O_NONBLOCK) return true;
    int status;
    do status = fcntl(fd, F_SETFL, flags | O_NONBLOCK); while (status < 0 && errno == EINTR);
    return status == 0;
}

// Zero disables a slot. Positive keys hold a descriptor and a direction bit.
size_t events_key(int32_t fd, bool writing) {
    return fd < 0 ? SIZE_MAX : 1 + (size_t)fd * 2 + writing;
}

size_t events_poll(const uint8_t *bytes, size_t size, size_t timeout_ms, size_t first) {
    const size_t count = size / sizeof(size_t);
    if (size % sizeof(size_t) || count > max_slots || (size && !bytes) || timeout_ms > INT_MAX)
        return SIZE_MAX;
    struct pollfd slots[max_slots];
    for (size_t i = 0; i < count; ++i) {
        size_t key;
        memcpy(&key, bytes + i * sizeof key, sizeof key);
        if (!key) {
            slots[i] = (struct pollfd){ .fd = -1 };
            continue;
        }
        --key;
        if (key / 2 > INT_MAX) return SIZE_MAX;
        slots[i] = (struct pollfd){ .fd = (int)(key / 2), .events = key & 1 ? POLLOUT : POLLIN };
    }
    const int ready = poll(slots, (nfds_t)count, (int)timeout_ms);
    if (ready < 0) return errno == EINTR ? SIZE_MAX - 1 : SIZE_MAX;
    if (!ready || !count) return 0;
    size_t selected = 0;
    for (size_t n = 0, i = first % count; n < count; ++n, i = (i + 1) % count) {
        const struct pollfd slot = slots[i];
        if (slot.revents & POLLNVAL) return SIZE_MAX;
        if (!selected && (slot.revents & (slot.events | POLLHUP | POLLERR))) selected = i + 1;
    }
    return selected ? selected : SIZE_MAX;
}
