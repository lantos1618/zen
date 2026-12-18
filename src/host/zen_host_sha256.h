#ifndef ZEN_HOST_SHA256_H
#define ZEN_HOST_SHA256_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int32_t zen_linux_alg_socket(void);
int32_t zen_linux_bind_hash(int32_t fd, const uint8_t *name, size_t size);
int32_t zen_linux_accept_cloexec(int32_t fd);
bool zen_linux_valid_slice(const uint8_t *bytes, size_t size);
bool zen_linux_send_range(int32_t fd, const uint8_t *bytes, size_t size, size_t offset, size_t length);
/* Consumes out. Returns the same allocation on success and frees it on failure. */
uint8_t *zen_linux_receive_exact(int32_t fd, uint8_t *out, size_t length);

/* Portable embedding hook. Return 32 bytes to free(), or NULL on failure. */
uint8_t *zen_host_sha256(const uint8_t *bytes, size_t size, size_t offset, size_t length);

#ifdef __cplusplus
}
#endif

#endif
