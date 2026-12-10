#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint8_t *bytes;
    size_t len;
    size_t capacity;
} Buffer;

typedef struct {
    Buffer buffer;
    int ok;
} Update;

unsigned xor_value(unsigned left, unsigned right) {
    return left ^ right;
}

int push_borrowed(Buffer *dst, uint8_t byte) {
    if (dst->len == dst->capacity) return 0;
    dst->bytes[dst->len++] = byte;
    return 1;
}

Update push_owned(Buffer dst, uint8_t byte) {
    const int ok = dst.len != dst.capacity;
    if (ok) dst.bytes[dst.len++] = byte;
    return (Update){dst, ok};
}
