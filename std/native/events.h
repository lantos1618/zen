#ifndef ZEN_STD_EVENTS_H
#define ZEN_STD_EVENTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

size_t events_key(int32_t fd, bool writing);
size_t events_poll(const uint8_t *bytes, size_t size, size_t timeout_ms, size_t first);
size_t events_clock_ms(void);
bool events_nonblocking(int32_t fd);

#endif
