#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "zen_host_sha256.h"

#include <linux/if_alg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

// Keep Linux constants, sockaddr layout and nullable pointer arguments in C.
int32_t zen_linux_alg_socket(void) {
    return socket(AF_ALG, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
}

int32_t zen_linux_bind_hash(int32_t fd, const uint8_t *name, size_t size) {
    struct sockaddr_alg address = { .salg_family = AF_ALG, .salg_type = "hash" };
    if (!name || size >= sizeof address.salg_name) return -1;
    memcpy(address.salg_name, name, size);
    return bind(fd, (const struct sockaddr *)&address, sizeof address);
}

int32_t zen_linux_accept_cloexec(int32_t fd) {
    return accept4(fd, NULL, NULL, SOCK_CLOEXEC);
}

bool zen_linux_valid_slice(const uint8_t *bytes, size_t size) {
    return bytes || !size;
}

bool zen_linux_send_range(int32_t fd, const uint8_t *bytes, size_t size, size_t offset, size_t length) {
    if (!zen_linux_valid_slice(bytes, size) || offset > size || length > size - offset) return false;
    const ssize_t sent = send(fd, bytes ? bytes + offset : NULL, length, 0);
    return sent >= 0 && (size_t)sent == length;
}

uint8_t *zen_linux_receive_exact(int32_t fd, uint8_t *out, size_t length) {
    const ssize_t count = recv(fd, out, length, 0);
    if (count >= 0 && (size_t)count == length) return out;
    free(out);
    return NULL;
}
