#ifndef ZEN_STD_ATOMIC_WORDS_H
#define ZEN_STD_ATOMIC_WORDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Unchecked FFI primitives. A word array must outlive every access to it.
size_t atomic_word_anchor(void);
size_t atomic_word_array(size_t count);
size_t atomic_word_load(size_t array, size_t index);
void atomic_word_store(size_t array, size_t index, size_t value);
bool atomic_word_cas(size_t array, size_t index, size_t expected, size_t desired);
size_t word_from_pointer(uint8_t *pointer);
uint8_t *word_to_pointer(size_t address);

#endif
