#ifndef ZEN_STD_SOCK_H
#define ZEN_STD_SOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool sock_close_on_exec(int32_t fd);
bool sock_bind_loopback(int32_t fd, size_t port);
size_t sock_bound_port(int32_t fd);
int32_t sock_accept(int32_t fd);
bool sock_timeout(int32_t fd, int32_t seconds);
void sock_release_receive(void);
bool sock_readable(int32_t fd, int32_t timeout_ms);
size_t sock_send_range(int32_t fd, const uint8_t *bytes, size_t size, size_t start, size_t length);

#endif
