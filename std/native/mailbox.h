#ifndef ZEN_STD_MAILBOX_H
#define ZEN_STD_MAILBOX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint64_t mailbox_open(void);
int32_t mailbox_reader(uint64_t pair);
int32_t mailbox_writer(uint64_t pair);
bool mailbox_send(int32_t writer, size_t tag, int32_t value);
uint64_t mailbox_read(int32_t reader);
size_t mailbox_kind(uint64_t message);
int32_t mailbox_value(uint64_t message);
bool mailbox_start_drain(int32_t reader);

#endif
