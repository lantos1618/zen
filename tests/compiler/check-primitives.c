#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern _Bool zen_primitive_U16(void);
extern _Bool zen_primitive_BorrowSlice(void);

struct zen_slice_u8 {
    const uint8_t *bytes;
    size_t len;
};

extern struct zen_slice_u8 zen_static_literal(_Bool multiline);
extern struct zen_slice_u8 zen_empty_literal(void);

struct zen_record_Span {
    size_t field_begin;
    size_t field_end;
};

struct zen_variant_ByteCheck {
    _Bool present;
    struct zen_record_Span value;
};

extern struct zen_variant_ByteCheck zen_check_byte(struct zen_slice_u8 bytes, size_t offset);
extern _Bool zen_in_bounds(struct zen_slice_u8 bytes, size_t offset);
extern uint16_t zen_pick_word(size_t index);
extern uint16_t zen_demo(void);
extern size_t zen_span_len(size_t begin, size_t end);
extern size_t zen_name_start(size_t begin, size_t end);
extern uint8_t zen_import_mask(uint8_t value);
extern size_t zen_name_len(size_t begin, size_t end);
extern size_t zen_missing_len(void);
extern size_t zen_advance(size_t start);
extern size_t zen_advance_from_snapshot(size_t start);
extern size_t zen_count_byte(struct zen_slice_u8 bytes, uint8_t needle);

static _Bool check_span_len(void) {
    const size_t begin = UINT64_C(0x100000000);
    return zen_span_len(begin, begin + 3) == 3 && zen_span_len(begin, begin) == 0;
}

static _Bool check_static_literals(void) {
    const uint8_t expected[] = {'a', '\n', 0, '"', '\\', 0xc3, 0xa9};
    const uint8_t multiline[] = {'a', '\n', 'b'};
    const struct zen_slice_u8 ordinary = zen_static_literal(0);
    const struct zen_slice_u8 triple = zen_static_literal(1);
    const struct zen_slice_u8 empty = zen_empty_literal();
    return ordinary.len == sizeof(expected) && memcmp(ordinary.bytes, expected, sizeof(expected)) == 0 &&
           triple.len == sizeof(multiline) && memcmp(triple.bytes, multiline, sizeof(multiline)) == 0 &&
           empty.len == 0;
}

static _Bool check_nested_record(void) {
    const size_t begin = UINT64_C(0x100000000);
    return zen_name_start(begin, begin + 3) == begin;
}

static _Bool check_import_call(void) {
    return zen_import_mask(0xa5) == 5 && zen_import_mask(0xff) == 15;
}

static _Bool check_expr_len(void) {
    const size_t begin = UINT64_C(0x100000000);
    return zen_name_len(begin, begin + 3) == 3 && zen_missing_len() == 0;
}

static _Bool check_mutable_locals(void) {
    return zen_advance(41) == 42 &&
           zen_advance(SIZE_MAX - 1) == SIZE_MAX &&
           zen_advance_from_snapshot(SIZE_MAX - 2) == 2;
}

struct zen_res_u16 {
    _Bool present;
    uint16_t value;
};

extern size_t zen_usize_add(size_t left, size_t right);
extern size_t zen_usize_sub(size_t left, size_t right);
extern struct zen_res_u16 zen_read_u16_be(struct zen_slice_u8 bytes, size_t offset);
extern struct zen_res_u16 zen_read_u16_le(struct zen_slice_u8 bytes, size_t offset);
extern uint16_t zen_read_u16_be_or_zero(struct zen_slice_u8 bytes, size_t offset);

static _Bool check_usize_arithmetic(void) {
    return zen_usize_add(UINT64_C(0x100000000), 1) == UINT64_C(0x100000001) &&
           zen_usize_add(SIZE_MAX - 1, 1) == SIZE_MAX &&
           zen_usize_sub(SIZE_MAX, SIZE_MAX) == 0;
}

static _Bool check_endian_reads(void) {
    _Alignas(uint16_t) const uint8_t storage[] = {0xab, 0x12, 0x34};
    const struct zen_slice_u8 bytes = {storage, sizeof(storage)};
    const struct zen_res_u16 first = zen_read_u16_be(bytes, 0);
    const struct zen_res_u16 unaligned = zen_read_u16_be(bytes, 1);
    const struct zen_res_u16 little = zen_read_u16_le(bytes, 1);
    return first.present && first.value == 0xab12 &&
           unaligned.present && unaligned.value == 0x1234 &&
           little.present && little.value == 0x3412 &&
           !zen_read_u16_be(bytes, 2).present &&
           !zen_read_u16_be(bytes, 3).present &&
           !zen_read_u16_be(bytes, SIZE_MAX).present &&
           !zen_read_u16_be((struct zen_slice_u8){0}, 0).present &&
           !zen_read_u16_le(bytes, 2).present &&
           zen_read_u16_be_or_zero(bytes, 1) == 0x1234 &&
           zen_read_u16_be_or_zero(bytes, 2) == 0;
}

static _Bool check_in_bounds(void) {
    const uint8_t storage[] = {0xab, 0xcd};
    const struct zen_slice_u8 bytes = {storage, sizeof(storage)};
    return !zen_in_bounds((struct zen_slice_u8){0}, 0) &&
           zen_in_bounds(bytes, 1) &&
           !zen_in_bounds(bytes, sizeof(storage)) &&
           !zen_in_bounds(bytes, UINT64_C(0x100000001));
}

static _Bool check_word_vector(void) {
    return zen_pick_word(0) == 0x1234 && zen_pick_word(1) == 0xabcd;
}

static _Bool check_generic_middle(void) {
    return zen_demo() == 0x1234;
}

static _Bool check_eof_diagnostic(void) {
    const uint8_t storage[] = {0xab, 0xcd};
    const struct zen_slice_u8 bytes = {storage, sizeof(storage)};
    const struct zen_variant_ByteCheck at_end = zen_check_byte(bytes, bytes.len);
    const struct zen_variant_ByteCheck past_end = zen_check_byte(bytes, SIZE_MAX);
    const struct zen_variant_ByteCheck empty = zen_check_byte((struct zen_slice_u8){0}, 0);
    return !zen_check_byte(bytes, bytes.len - 1).present &&
           at_end.present && at_end.value.field_begin == bytes.len && at_end.value.field_end == bytes.len &&
           past_end.present && past_end.value.field_begin == bytes.len && past_end.value.field_end == bytes.len &&
           empty.present && empty.value.field_begin == 0 && empty.value.field_end == 0;
}

static _Bool check_count_byte(void) {
    const uint8_t storage[] = {0x00, 0xff, 0x00, 0x12, 0x00};
    const struct zen_slice_u8 bytes = {storage, sizeof(storage)};
    return zen_count_byte((struct zen_slice_u8){0}, 0x00) == 0 &&
           zen_count_byte(bytes, 0xab) == 0 &&
           zen_count_byte(bytes, 0xff) == 1 &&
           zen_count_byte(bytes, 0x00) == 3;
}

static const struct {
    const char *name;
    _Bool (*run)(void);
} probes[] = {
    {"u16 mask preserves the high byte", zen_primitive_U16},
    {"saved slice of an immutable Vec", zen_primitive_BorrowSlice},
    {"static byte literals", check_static_literals},
    {"usize and slice length", check_in_bounds},
    {"fixed u16 vector", check_word_vector},
    {"three type parameters", check_generic_middle},
    {"checked usize arithmetic", check_usize_arithmetic},
    {"Span construction and field access", check_span_len},
    {"nested record construction and field access", check_nested_record},
    {"imported function call", check_import_call},
    {"Expr payload and empty cases", check_expr_len},
    {"unexpected EOF span", check_eof_diagnostic},
    {"mutable local assignments", check_mutable_locals},
    {"count byte in slice", check_count_byte},
    {"checked endian reads and imported optional result", check_endian_reads},
};

int main(void) {
    for (size_t i = 0; i < sizeof(probes) / sizeof(probes[0]); ++i) {
        if (!probes[i].run()) {
            fprintf(stderr, "primitive %s failed\n", probes[i].name);
            return 1;
        }
    }
    puts("Bootstrap primitive smoke tests passed.");
    return 0;
}
