#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

extern bool zen_check_progress(int32_t fd);
extern bool zen_check_backpressure(int32_t fd);
extern bool zen_check_closed(int32_t fd);
extern bool zen_check_accept_error(int32_t fd, bool retry);
extern bool zen_check_accept(int32_t fd, bool detailed);

static void stream(void) {
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    const int sender = pair[0], peer = pair[1];
    assert(!fcntl(sender, F_SETFL, O_NONBLOCK));
    const int flags = fcntl(sender, F_GETFL);
    assert(flags >= 0 && (flags & O_NONBLOCK));
    assert(write(peer, "abc", 3) == 3 && zen_check_progress(sender));
    char reply[2];
    assert(recv(peer, reply, sizeof reply, MSG_DONTWAIT) == 2 && !memcmp(reply, "bc", 2));

    // Withhold reads until even a one-byte write would block.
    const int capacity = 4096;
    assert(!setsockopt(sender, SOL_SOCKET, SO_SNDBUF, &capacity, sizeof capacity));
    const char fill[1024] = {0};
    while (send(sender, fill, sizeof fill, MSG_DONTWAIT) > 0) {}
    while (send(sender, fill, 1, MSG_DONTWAIT) > 0) {}
    assert(errno == EAGAIN || errno == EWOULDBLOCK);
    assert(zen_check_backpressure(sender));
    assert(fcntl(sender, F_GETFL) == flags);
    char drain[1024];
    while (recv(peer, drain, sizeof drain, MSG_DONTWAIT) > 0) {}
    assert(!close(peer));
    assert(zen_check_closed(sender));
    assert(!close(sender));
}

static void listener(void) {
    const struct sockaddr_un address = { .sun_family = AF_UNIX, .sun_path = "listener" };
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    assert(fd >= 0 && !bind(fd, (const struct sockaddr *)&address, sizeof address));
    assert(!listen(fd, 1) && !fcntl(fd, F_SETFL, O_NONBLOCK));
    assert(zen_check_accept_error(fd, true) && zen_check_accept_error(-1, false));
    for (int i = 0; i < 2; ++i) {
        const int peer = socket(AF_UNIX, SOCK_STREAM, 0);
        assert(peer >= 0 && !connect(peer, (const struct sockaddr *)&address, sizeof address));
        assert(zen_check_accept(fd, i == 1));
        char byte;
        assert(recv(peer, &byte, 1, MSG_DONTWAIT) == 0);
        assert(!close(peer));
    }
    assert(!close(fd) && !unlink(address.sun_path));
}

int main(void) {
    stream();
    listener();
}
