#ifndef ZEN_STD_PROCESS_H
#define ZEN_STD_PROCESS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool process_begin(void);
void process_end(void);
int32_t process_open_input(const uint8_t *name, size_t length);
int32_t process_create_file(const uint8_t *names, size_t size, size_t start, size_t length);
bool process_map(int32_t fd, size_t limit);
#endif
