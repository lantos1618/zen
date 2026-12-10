#ifndef ZEN_HOST_MEMORY_H
#define ZEN_HOST_MEMORY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Return null on failure. The caller releases a successful result with zen_host_free_aligned. */
uint8_t *zen_host_alloc_aligned(size_t size, size_t align, size_t min_align);
void zen_host_free_aligned(uint8_t *address);

#ifdef __cplusplus
}
#endif

#endif
