#ifndef ZEN_STD_MAILBOX_H
#define ZEN_STD_MAILBOX_H

#include <stdbool.h>
#include <stdint.h>

uint64_t mailbox_open(void);
int32_t mailbox_reader(uint64_t pair);
int32_t mailbox_writer(uint64_t pair);
bool mailbox_send(int32_t writer, int32_t value);
int32_t mailbox_read(int32_t reader);

#endif
