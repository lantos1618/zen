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
bool mailbox_send(int32_t writer, int32_t value) {
    ssize_t n;
    do n = write(writer, &value, sizeof value); while (n < 0 && errno == EINTR);
    return n == sizeof value;
}

int32_t mailbox_read(int32_t reader) {
    int32_t value;
    ssize_t n;
    do n = read(reader, &value, sizeof value); while (n < 0 && errno == EINTR);
    return n == sizeof value ? value : -1;
}
