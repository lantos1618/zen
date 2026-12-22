#ifndef ZEN_STD_SOCK_H
#define ZEN_STD_SOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool sock_close_on_exec(int32_t fd);
bool sock_bind_loopback(int32_t fd, size_t port);
size_t sock_bound_port(int32_t fd);
struct zen_record_SocketAccept;
struct zen_record_SocketAccept zen_sock_accept(int32_t fd);
bool sock_timeout(int32_t fd, int32_t seconds);
void sock_release_receive(void);
bool sock_readable(int32_t fd, int32_t timeout_ms);
struct zen_record_SocketAttempt;
struct zen_slice_u8;
struct zen_record_SocketAttempt zen_sock_send(int32_t fd, struct zen_slice_u8 text, size_t start,
                                              size_t length, bool wait);
struct zen_record_SocketAttempt zen_sock_receive(int32_t fd, size_t limit, bool wait);
struct zen_slice_u8 zen_sock_received(void);

#endif
