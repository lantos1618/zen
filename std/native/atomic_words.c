#include "atomic_words.h"

#include <stdatomic.h>
#include <stdlib.h>

_Static_assert(sizeof(uintptr_t) == sizeof(size_t), "Zen handles require pointer-sized words");
typedef _Atomic(size_t) Word;

// A stable initial word for the shared storage pool.
size_t atomic_word_anchor(void) {
    static Word anchor;
    return (uintptr_t)&anchor;
}

size_t atomic_word_array(size_t count) {
    if (count > SIZE_MAX / sizeof(Word)) return 0;
    Word *words = malloc(count * sizeof *words);
    if (!words) return 0;
    for (size_t i = 0; i < count; ++i) atomic_init(&words[i], 0);
    return (uintptr_t)words;
}

size_t atomic_word_load(size_t array, size_t index) {
    return atomic_load_explicit(&((Word *)array)[index], memory_order_acquire);
}

void atomic_word_store(size_t array, size_t index, size_t value) {
    atomic_store_explicit(&((Word *)array)[index], value, memory_order_release);
}

bool atomic_word_cas(size_t array, size_t index, size_t expected, size_t desired) {
    return atomic_compare_exchange_strong(&((Word *)array)[index], &expected, desired);
}

size_t word_from_pointer(uint8_t *pointer) { return (uintptr_t)pointer; }
uint8_t *word_to_pointer(size_t address) { return (uint8_t *)(uintptr_t)address; }
