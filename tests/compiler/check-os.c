#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

extern bool zen_check_os(int32_t fd);
extern bool zen_check_nested_read(int32_t fd);
extern bool zen_check_writer(void);
extern bool zen_check_stream(int32_t fd);

// Replace only the provider's POSIX calls to make interruptions deterministic.
static unsigned reads, writes, attempts;
static void *storage;

ssize_t test_read(int fd, void *bytes, size_t size) {
    if (fd != STDIN_FILENO) return read(fd, bytes, size);
    assert(fd == STDIN_FILENO && size == 8);
    if (!storage) storage = bytes;
    assert(bytes == storage);
    switch (++reads) {
        case 1: errno = EINTR; return -1;
        case 2: memcpy(bytes, "zen", 3); return 3;
        case 3: return 0;
        case 4: errno = EAGAIN; return -1;
        default: abort();
    }
}

ssize_t test_write(int fd, const void *bytes, size_t size) {
    // Accept one byte into the file, then block. The network writer must
    // receive exactly the remaining suffix from the original allocation.
    if (fd == STDOUT_FILENO) {
        if (++attempts == 1) {
            assert(size == 3 && !memcmp(bytes, "abc", 3));
            return 1;
        }
        assert(attempts == 2 && size == 2 && !memcmp(bytes, "bc", 2));
        errno = EAGAIN;
        return -1;
    }
    assert(fd == STDIN_FILENO);
    switch (++writes) {
        case 1: assert(size == 3 && !memcmp(bytes, "zen", 3)); return 1;
        case 2: errno = EINTR; return -1;
        case 3: assert(size == 2 && !memcmp(bytes, "en", 2)); return 2;
        case 4: errno = EAGAIN; return -1;
        default: abort();
    }
}

int main(void) {
    if (!zen_check_writer() || !zen_check_os(STDIN_FILENO) || reads != 4 || writes != 4) return 1;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) return 1;
    char suffix[3];
    const bool ok = write(pair[0], "abc", 3) == 3 && zen_check_stream(pair[1]) && attempts == 2 &&
        !shutdown(pair[1], SHUT_WR) && recv(pair[0], suffix, sizeof suffix, MSG_WAITALL) == 2 &&
        !memcmp(suffix, "bc", 2) && write(pair[0], "aaaabbbb", 8) == 8 && !shutdown(pair[0], SHUT_WR) &&
        zen_check_nested_read(pair[1]) && !zen_check_nested_read(pair[1]);
    close(pair[0]);
    close(pair[1]);
    return !ok;
}
