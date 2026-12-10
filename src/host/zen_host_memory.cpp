#include "zen_host_memory.h"

#include <cstdlib>
#include <limits>

namespace {

constexpr auto max_capacity = static_cast<size_t>(std::numeric_limits<ptrdiff_t>::max());

}

uint8_t *zen_host_alloc_aligned(size_t size, size_t align, size_t min_align) {
    const auto valid_alignment = [](size_t value) { return value && (value & (value - 1)) == 0; };
    if (!size || size > max_capacity || !valid_alignment(align) || !valid_alignment(min_align)) return nullptr;
    if (align < min_align) align = min_align;
    if (align < sizeof(void*)) align = sizeof(void*);
    void* address = nullptr;
    if (::posix_memalign(&address, align, size) != 0) return nullptr;
    return static_cast<uint8_t*>(address);
}

void zen_host_free_aligned(uint8_t *address) {
    std::free(address);
}
