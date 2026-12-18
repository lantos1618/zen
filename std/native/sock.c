#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#elif defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "sock.h"

#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/time.h>

// Linux installs close-on-exec atomically. Darwin needs fcntl after creation.
#ifdef __APPLE__
enum { creation_flags = 0 };
bool sock_close_on_exec(int32_t fd) { return fcntl(fd, F_SETFD, FD_CLOEXEC) == 0; }
#else
enum { creation_flags = SOCK_CLOEXEC };
bool sock_close_on_exec(int32_t fd) { (void)fd; return true; }
#endif

// Record layout follows sock_native.zh.
struct zen_record_SocketConstants {
    int32_t field_ipv4, field_ipv6, field_stream, field_datagram;
    int32_t field_read, field_write, field_both;
};

struct zen_record_SocketConstants zen_sock_constants(void) {
    return (struct zen_record_SocketConstants){
        AF_INET, AF_INET6, SOCK_STREAM | creation_flags, SOCK_DGRAM | creation_flags,
        SHUT_RD, SHUT_WR, SHUT_RDWR
    };
}

bool sock_bind_loopback(int32_t fd, size_t port) {
    if (port > UINT16_MAX) return false;
    const struct sockaddr_in address = {
#ifdef __APPLE__
        .sin_len = sizeof address,
#endif
        .sin_family = AF_INET,
        .sin_port = htons((uint16_t)port),
        .sin_addr.s_addr = htonl(INADDR_LOOPBACK)
    };
    const int enabled = 1;
    return setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof enabled) == 0 &&
           bind(fd, (const struct sockaddr *)&address, sizeof address) == 0;
}

size_t sock_bound_port(int32_t fd) {
    struct sockaddr_storage address;
    socklen_t size = sizeof address;
    if (getsockname(fd, (struct sockaddr *)&address, &size)) return 0;
    if (address.ss_family == AF_INET) return ntohs(((struct sockaddr_in *)&address)->sin_port);
    if (address.ss_family == AF_INET6) return ntohs(((struct sockaddr_in6 *)&address)->sin6_port);
    return 0;
}

int32_t sock_accept(int32_t fd) {
    int client;
    do {
#ifdef __APPLE__
        client = accept(fd, NULL, NULL);
#else
        client = accept4(fd, NULL, NULL, creation_flags);
#endif
    } while (client < 0 && (errno == EINTR || errno == ECONNABORTED));
    return client;
}

bool sock_timeout(int32_t fd, int32_t seconds) {
    const struct timeval timeout = { .tv_sec = seconds };
    return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout) == 0 &&
           setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout) == 0;
}

bool sock_readable(int32_t fd, int32_t timeout_ms) {
    struct pollfd interest = { .fd = fd, .events = POLLIN };
    return poll(&interest, 1, timeout_ms) > 0 && (interest.revents & POLLIN);
}

size_t sock_send_range(int32_t fd, const uint8_t *bytes, size_t size, size_t start, size_t length) {
    if (!bytes || start > size || length > size - start) return 0;
    ssize_t sent;
    do {
        sent = send(fd, bytes + start, length, MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);
    return sent > 0 ? (size_t)sent : 0;
}

// A caller's allocator may read another socket while appending this chunk.
// Only nested reads need additional storage, returned in reverse call order.
struct zen_slice_u8 { const uint8_t *bytes; size_t len; };
struct receive_buffer { struct receive_buffer *previous; uint8_t bytes[8192]; };
static _Thread_local struct receive_buffer first, *active;

void sock_release_receive(void) {
    if (!active) return;
    struct receive_buffer *done = active;
    active = done->previous;
    if (done != &first) free(done);
}

struct zen_slice_u8 zen_sock_receive(int32_t fd, size_t limit, bool wait) {
    struct receive_buffer *chunk = active ? malloc(sizeof *chunk) : &first;
    if (!chunk) return (struct zen_slice_u8){0};
    chunk->previous = active;
    active = chunk;
    if (limit > sizeof chunk->bytes) limit = sizeof chunk->bytes;
    ssize_t n;
    do {
        n = recv(fd, chunk->bytes, limit, wait ? 0 : MSG_DONTWAIT);
    } while (n < 0 && errno == EINTR);
    if (n > 0) return (struct zen_slice_u8){chunk->bytes, (size_t)n};
    sock_release_receive();
    return (struct zen_slice_u8){0};
}
