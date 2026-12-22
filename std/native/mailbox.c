#include "mailbox.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

// Transfer pipe(2)'s int[2] without depending on byte order or Zen record layout.
_Static_assert(sizeof(int[2]) == sizeof(uint64_t), "pipe descriptors must fit one u64");

int32_t mailbox_reader(uint64_t pair) {
    int ends[2];
    memcpy(ends, &pair, sizeof ends);
    return ends[0];
}

int32_t mailbox_writer(uint64_t pair) {
    int ends[2];
    memcpy(ends, &pair, sizeof ends);
    return ends[1];
}

uint64_t mailbox_open(void) {
    int ends[2];
    bool ready = pipe(ends) == 0;
    if (ready && (fcntl(ends[0], F_SETFD, FD_CLOEXEC) || fcntl(ends[1], F_SETFD, FD_CLOEXEC))) {
        close(ends[0]);
        close(ends[1]);
        ready = false;
    }
    if (!ready) ends[0] = ends[1] = -1;
    uint64_t pair;
    memcpy(&pair, ends, sizeof pair);
    return pair;
}

// A single pipe write keeps concurrent senders' words intact.
bool mailbox_send(int32_t writer, size_t tag, int32_t value) {
    const uint64_t message = ((uint64_t)(uint32_t)tag << 32) | (uint32_t)value;
    ssize_t n;
    do n = write(writer, &message, sizeof message); while (n < 0 && errno == EINTR);
    return n == sizeof message;
}

uint64_t mailbox_read(int32_t reader) {
    uint64_t message;
    ssize_t n;
    do n = read(reader, &message, sizeof message); while (n < 0 && errno == EINTR);
    return n == sizeof message ? message : UINT64_MAX;
}

size_t mailbox_kind(uint64_t message) { return (size_t)(message >> 32); }
int32_t mailbox_value(uint64_t message) { return (int32_t)(uint32_t)message; }

// Teardown must not wait for EOF if another process still has the writer.
bool mailbox_start_drain(int32_t reader) {
    int flags;
    do flags = fcntl(reader, F_GETFL); while (flags < 0 && errno == EINTR);
    if (flags < 0) return false;
    int result;
    do result = fcntl(reader, F_SETFL, flags | O_NONBLOCK); while (result < 0 && errno == EINTR);
    return result == 0;
}
