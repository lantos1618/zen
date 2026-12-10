#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

extern _Bool zen_check_dyn_vec(size_t rejected_capacity);
extern _Bool zen_check_mutable_append(_Bool expect_failure);
extern _Bool zen_check_limited_growth(void);

struct zen_record_Block { uint8_t *field_address; size_t field_size; };
struct zen_res_record_Block { _Bool present; struct zen_record_Block value; };
extern struct zen_res_record_Block zen_allocate_block(size_t size, size_t align);
extern void zen_release_block(struct zen_record_Block block);

struct zen_slice_u8 { const uint8_t *bytes; size_t len; };
extern _Bool zen_is_valid_utf8(struct zen_slice_u8 bytes);

#define UTF8_CASE(text, expected) {{(const uint8_t *)(text), sizeof(text) - 1}, (expected)}
static _Bool check_utf8(void) {
    static const struct { struct zen_slice_u8 input; _Bool valid; } cases[] = {
        UTF8_CASE("", 1),
        UTF8_CASE("A\0\xc2\x80\xe0\xa0\x80\xed\x9f\xbf\xf0\x90\x80\x80\xf4\x8f\xbf\xbf", 1),
        UTF8_CASE("\x80", 0),
        UTF8_CASE("\xc0\x80", 0),
        UTF8_CASE("\xe0\x9f\xbf", 0),
        UTF8_CASE("\xed\xa0\x80", 0),
        UTF8_CASE("\xf0\x8f\xbf\xbf", 0),
        UTF8_CASE("\xf4\x90\x80\x80", 0),
        UTF8_CASE("\xf5\x80\x80\x80", 0),
        UTF8_CASE("\xe0\xa0", 0),
        UTF8_CASE("\xe0\xa0" "A", 0),
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        if (zen_is_valid_utf8(cases[i].input) != cases[i].valid) return 0;
    }
    return 1;
}
#undef UTF8_CASE

static _Bool check_aligned_block(void) {
    const size_t size = 128;
    const size_t alignment = 64;
    struct zen_res_record_Block result = zen_allocate_block(size, alignment);
    if (!result.present) return 0;
    const _Bool aligned = (uintptr_t)result.value.field_address % alignment == 0;
    result.value.field_address[0] = 1;
    result.value.field_address[size - 1] = 2;
    zen_release_block(result.value);

    const struct zen_res_record_Block invalid = zen_allocate_block(size, 3);
    if (invalid.present) zen_release_block(invalid.value);
    const struct zen_res_record_Block empty = zen_allocate_block(0, alignment);
    if (!empty.present) return 0;
    const _Bool has_no_storage = empty.value.field_address == NULL;
    zen_release_block(empty.value);
    return aligned && !invalid.present && has_no_storage;
}

int main(void) {
    if (!check_aligned_block()) {
        fputs("Aligned allocation check failed.\n", stderr);
        return 1;
    }
    puts("System allocator alignment and release passed.");
    if (!zen_check_dyn_vec(SIZE_MAX)) {
        fputs("DynVec growth and borrow check failed.\n", stderr);
        return 1;
    }
    puts("DynVec growth, failed reserve, invalid append range, scoped borrow, and release passed.");
    if (!zen_check_mutable_append(0)) {
        fputs("Mutable append check failed.\n", stderr);
        return 1;
    }
    if (!zen_check_limited_growth()) {
        fputs("Stored allocator growth and recovery check failed.\n", stderr);
        return 1;
    }
    puts("DynVec push and append used the stored allocator and preserved bytes after failed growth.");
    if (!check_utf8()) {
        fputs("UTF-8 validation check failed.\n", stderr);
        return 1;
    }
    return 0;
}
