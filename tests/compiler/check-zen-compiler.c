#include "zen_host_parse.h"
#include <signal.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

struct zen_slice_u8 { const uint8_t *bytes; size_t len; };
struct zen_record_Cst { struct zen_slice_u8 field_rows; };
struct zen_res_record_Cst { _Bool present; struct zen_record_Cst value; };
struct zen_record_CstNodeId { size_t field_offset; };
struct zen_record_Span { size_t field_begin; size_t field_end; };
struct zen_record_Block { uint8_t *field_address; size_t field_size; };
struct zen_res_record_Block { _Bool present; struct zen_record_Block value; };
struct zen_record_RejectedBlock { struct zen_record_Block field_block; size_t field_requested; };
struct zen_result_5_Block_RejectedBlock {
    _Bool present;
    union { struct zen_record_Block ok; struct zen_record_RejectedBlock error; } value;
};
struct zen_record_Layout { size_t field_size; size_t field_align; };
struct zen_record_SystemAllocator { size_t field_min_alignment; };
struct zen_record_Allocation { uint8_t *field_address; size_t field_size; };
struct zen_res_record_Allocation { _Bool present; struct zen_record_Allocation value; };
struct zen_record_AppendError { _Bool field_capacity_overflow; };
struct zen_res_record_AppendError { _Bool present; struct zen_record_AppendError value; };
struct zen_res_u16 { _Bool present; uint16_t value; };
struct zen_res_usize { _Bool present; size_t value; };
struct zen_record_LimitedAllocator {
    size_t field_max_size;
    struct zen_record_SystemAllocator field_backing;
};
struct zen_record_generic_5_Block_r16_LimitedAllocator {
    struct zen_record_Allocation field_storage;
    struct zen_record_LimitedAllocator field_allocator;
};
struct zen_record_generic_6_DynVec_r16_LimitedAllocator {
    struct zen_record_generic_5_Block_r16_LimitedAllocator field_block;
    size_t field_len;
};
typedef struct zen_record_generic_6_DynVec_r16_LimitedAllocator LimitedVec;
struct zen_record_generic_11_GrowFailure_r16_LimitedAllocator {
    LimitedVec field_vec;
};
struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator {
    _Bool present;
    union {
        LimitedVec ok;
        struct zen_record_generic_11_GrowFailure_r16_LimitedAllocator error;
    } value;
};
typedef struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator Growth;

uint8_t zen_answer(void);
uint8_t *zen_platform_digest(struct zen_slice_u8 bytes, size_t offset, size_t length);
uint8_t zen_two_locals(uint8_t value);
size_t zen_literal_scope(uint8_t input);
uint8_t zen_raise_to_limit(uint8_t limit);
uint8_t zen_count_to_limit(uint8_t limit);
uint8_t zen_shadow_loop_binding(uint8_t input);
uint8_t zen_low_nibble(uint8_t value);
uint8_t zen_import_mask(uint8_t value);
uint8_t zen_slice_byte(struct zen_slice_u8 bytes, size_t offset);
size_t zen_slice_length(struct zen_slice_u8 bytes);
_Bool zen_slice_has_a(struct zen_slice_u8 bytes, size_t offset);
size_t zen_add_offsets(size_t offset, size_t count);
uint8_t zen_add_bytes(uint8_t left, uint8_t right);
uint16_t zen_add_words(uint16_t left, uint16_t right);
size_t zen_subtract_offsets(size_t length, size_t offset);
size_t zen_multiply_offsets(size_t left, size_t right);
size_t zen_divide_offsets(size_t left, size_t right);
size_t zen_remainder_offsets(size_t left, size_t right);
uint16_t zen_shift_word(uint16_t value);
size_t zen_shift_offset(size_t value);
size_t zen_bool_as_usize(_Bool value);
size_t zen_bool_initializer(_Bool flag);
size_t zen_bool_reassignment(_Bool flag);
struct zen_res_u16 zen_literal_word(struct zen_slice_u8 bytes);
struct zen_res_usize zen_parse_literal(struct zen_slice_u8 source, struct zen_record_Span span, size_t limit);
struct zen_res_u16 zen_read_u16_be(struct zen_slice_u8 bytes, size_t offset);
struct zen_res_u16 zen_read_u16_le(struct zen_slice_u8 bytes, size_t offset);
_Bool zen_is_valid_utf8(struct zen_slice_u8 bytes);
_Bool zen_contains_byte(struct zen_slice_u8 bytes, uint8_t byte);
_Bool zen_equal(struct zen_slice_u8 left, struct zen_slice_u8 right);
_Bool zen_equal_range(struct zen_slice_u8 bytes, size_t begin, size_t end, struct zen_slice_u8 expected);
_Bool zen_is_zero(uint8_t value);
_Bool zen_guarded_byte_equals(uint8_t value, uint8_t expected);
_Bool zen_write_checked(size_t fd, struct zen_slice_u8 source);
_Bool zen_write_in_order(size_t fd);
_Bool zen_write_guarded_in_order(size_t fd, size_t condition_fd);
_Bool zen_check_result_try(size_t fd, _Bool succeed, size_t code);
_Bool zen_check_try_logical(size_t fd, _Bool use_or, _Bool left, _Bool succeed);
_Bool zen_check_try_match(size_t fd, _Bool selected, _Bool succeed);
_Bool zen_check_payload_variants(size_t count);
size_t zen_check_mutable_field(size_t value);
struct zen_record_Span zen_span_new(size_t start, size_t stop);
size_t zen_span_begin(struct zen_record_Span span);
size_t zen_span_project(size_t start, size_t stop);
size_t zen_failure_capacity(size_t capacity);
size_t zen_read_storage(struct zen_slice_u8 bytes, size_t index);
size_t zen_storage_round_trip(size_t value);
struct zen_res_record_Cst zen_read_cst(struct zen_slice_u8 rows);
size_t zen_child(struct zen_slice_u8 rows, size_t parent, uint8_t field);
struct zen_record_Span zen_cst_span_at(const struct zen_record_Cst *tree, struct zen_record_CstNodeId node);
struct zen_record_Block zen_empty_block(size_t size);
struct zen_res_record_Block zen_try_empty_block(size_t align);
struct zen_res_record_Block zen_wrap_block(struct zen_record_Block block);
size_t zen_block_size_with(const struct zen_record_Block *block, size_t extra);
struct zen_record_Block zen_round_trip_block(struct zen_record_Block block, size_t expected);
struct zen_record_Block zen_reassign_block(struct zen_record_Block block, size_t repeats);
struct zen_result_5_Block_RejectedBlock zen_choose_block(struct zen_record_Block block, size_t requested);
struct zen_record_Block zen_take_block(struct zen_result_5_Block_RejectedBlock result);
LimitedVec zen_make_limited_vec(size_t max_size, struct zen_record_SystemAllocator backing);
size_t zen_limited_vec_capacity(const LimitedVec *vec);
Growth zen_limited_vec_reserve(LimitedVec vec, size_t capacity);
Growth zen_limited_vec_push(LimitedVec vec, uint8_t byte);
Growth zen_limited_vec_reserve_then_push(LimitedVec vec,
                                  size_t capacity, size_t fd, uint8_t byte);
Growth zen_limited_vec_append_range_reserving(LimitedVec vec,
                                       struct zen_slice_u8 bytes, size_t begin, size_t count, size_t minimum);
struct zen_res_record_AppendError
zen_limited_vec_append(LimitedVec *vec, struct zen_slice_u8 bytes);
LimitedVec zen_limited_vec_recover(Growth result);
void zen_limited_vec_release(LimitedVec vec);
struct zen_record_SystemAllocator zen_system_allocator(void);
struct zen_res_record_Allocation zen_system_allocator_allocate(struct zen_record_SystemAllocator *allocator,
                                                              struct zen_record_Layout layout);
void zen_system_allocator_free(struct zen_record_SystemAllocator *allocator, struct zen_record_Allocation storage);
_Bool zen_allocation_write(struct zen_record_Allocation *storage, size_t offset, struct zen_slice_u8 source);
Growth zen_limited_vec_append_bytes(LimitedVec vec, struct zen_slice_u8 bytes);

static int checks_std_memory(void) {
    struct zen_record_SystemAllocator allocator = zen_system_allocator();
    allocator.field_min_alignment = 3;
    if (zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){1, 1}).present) return 0;
    allocator.field_min_alignment = 64;
    struct zen_res_record_Allocation allocated =
        zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){128, 1});
    if (!allocated.present) return 0;
    const int aligned = allocated.value.field_address != NULL &&
        (uintptr_t)allocated.value.field_address % 64 == 0 && allocated.value.field_size == 128;
    const uint8_t bytes[] = {1, 2};
    const struct zen_slice_u8 pair = {bytes, sizeof bytes};
    const int bounded = aligned && zen_allocation_write(&allocated.value, 126, pair) &&
        !zen_allocation_write(&allocated.value, 127, pair) && !zen_allocation_write(&allocated.value, SIZE_MAX, pair) &&
        allocated.value.field_address[127] == 2;
    zen_system_allocator_free(&allocator, allocated.value);
    allocator = zen_system_allocator();

    const struct zen_res_record_Allocation empty =
        zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){0, 64});
    if (!empty.present) return 0;
    const int empty_allocation = empty.value.field_address == NULL && empty.value.field_size == 0;
    zen_system_allocator_free(&allocator, empty.value);

    const struct zen_res_record_Allocation invalid =
        zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){128, 3});
    if (invalid.present) zen_system_allocator_free(&allocator, invalid.value);
    const struct zen_res_record_Allocation exhausted =
        zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){SIZE_MAX, 1});
    if (exhausted.present) zen_system_allocator_free(&allocator, exhausted.value);
    return bounded && empty_allocation && !invalid.present && !exhausted.present &&
        !zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){0, 0}).present &&
        !zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){0, 3}).present;
}

static const uint8_t *limited_bytes(const LimitedVec *vec) {
    return vec->field_block.field_storage.field_address;
}

static int checks_reserve(void) {
    const uint8_t bytes[] = {0x29, 0, 0xff};
    LimitedVec vec = zen_make_limited_vec(8, zen_system_allocator());
    const int empty = zen_limited_vec_capacity(&vec) == 0 && vec.field_len == 0 &&
        limited_bytes(&vec) == NULL && vec.field_block.field_allocator.field_max_size == 8;
    const Growth initial = zen_limited_vec_reserve(vec, sizeof(bytes));
    vec = zen_limited_vec_recover(initial);
    if (!empty || !initial.present || zen_limited_vec_capacity(&vec) != sizeof(bytes) || !limited_bytes(&vec)) {
        zen_limited_vec_release(vec);
        return 0;
    }
    const uint8_t *reserved = limited_bytes(&vec);
    const Growth filled = zen_limited_vec_append_bytes(vec, (struct zen_slice_u8){bytes, sizeof bytes});
    vec = zen_limited_vec_recover(filled);
    if (!filled.present || limited_bytes(&vec) != reserved) {
        zen_limited_vec_release(vec);
        return 0;
    }

    const Growth growth = zen_limited_vec_reserve(vec, 8);
    vec = zen_limited_vec_recover(growth);
    const uint8_t *address = limited_bytes(&vec);
    const int grown = growth.present && address && zen_limited_vec_capacity(&vec) == 8 &&
        vec.field_len == sizeof(bytes) && memcmp(address, bytes, sizeof(bytes)) == 0;
    const Growth failure = zen_limited_vec_reserve(vec, 9);
    vec = zen_limited_vec_recover(failure);
    const int recovered = !failure.present && limited_bytes(&vec) == address &&
        zen_limited_vec_capacity(&vec) == 8 && vec.field_len == sizeof(bytes) &&
        vec.field_block.field_allocator.field_max_size == 8 && address && memcmp(address, bytes, sizeof(bytes)) == 0;
    zen_limited_vec_release(vec);
    return grown && recovered;
}

static int checks_push(void) {
    const uint8_t bytes[] = {0x29, 0, 0xff, 0x63};
    const size_t capacities[] = {1, 2, 4, 4};
    LimitedVec vec = zen_make_limited_vec(4, zen_system_allocator());
    for (size_t i = 0; i < sizeof(bytes); ++i) {
        const Growth result = zen_limited_vec_push(vec, bytes[i]);
        vec = zen_limited_vec_recover(result);
        if (!result.present || zen_limited_vec_capacity(&vec) != capacities[i] ||
            vec.field_len != i + 1 || !limited_bytes(&vec) ||
            memcmp(limited_bytes(&vec), bytes, i + 1) != 0) {
            zen_limited_vec_release(vec);
            return 0;
        }
    }
    const uint8_t *address = limited_bytes(&vec);
    const Growth failed = zen_limited_vec_push(vec, 0x64);
    vec = zen_limited_vec_recover(failed);
    const int recovered = !failed.present && limited_bytes(&vec) == address &&
        zen_limited_vec_capacity(&vec) == 4 && vec.field_len == sizeof(bytes) &&
        memcmp(address, bytes, sizeof(bytes)) == 0;
    zen_limited_vec_release(vec);
    return recovered;
}

static int checks_append(void) {
    const uint8_t bytes[] = {0x29, 0, 0xff, 0x63};
    LimitedVec vec = zen_make_limited_vec(4, zen_system_allocator());
    const struct zen_res_record_AppendError first = zen_limited_vec_append(&vec, (struct zen_slice_u8){bytes, 2});
    const int started = !first.present && vec.field_len == 2 && zen_limited_vec_capacity(&vec) == 2;
    const struct zen_res_record_AppendError second = zen_limited_vec_append(&vec, (struct zen_slice_u8){bytes + 2, 2});
    const uint8_t *address = limited_bytes(&vec);
    const int grown = !second.present && address && vec.field_len == sizeof(bytes) &&
        zen_limited_vec_capacity(&vec) == 4 && memcmp(address, bytes, sizeof(bytes)) == 0;
    const uint8_t extra = 0x64;
    const struct zen_res_record_AppendError failed = zen_limited_vec_append(&vec, (struct zen_slice_u8){&extra, 1});
    const int recovered = failed.present && !failed.value.field_capacity_overflow && address &&
        limited_bytes(&vec) == address && vec.field_len == sizeof(bytes) &&
        zen_limited_vec_capacity(&vec) == 4 && memcmp(address, bytes, sizeof(bytes)) == 0;
    zen_limited_vec_release(vec);
    return started && grown && recovered;
}

static int checks_owned_block(void) {
    const struct zen_record_Block empty = zen_empty_block(0);
    if (empty.field_address != NULL || empty.field_size != 0) return 0;
    const struct zen_res_record_Block aligned = zen_try_empty_block(64);
    if (!aligned.present || aligned.value.field_address != NULL ||
        zen_try_empty_block(0).present || zen_try_empty_block(3).present) return 0;
    uint8_t *address = malloc(1);
    if (address == NULL) return 0;
    *address = 0xff;
    const struct zen_record_Block block = {address, 1};
    const int method_ok = zen_block_size_with(&block, 1) == 2;
    const struct zen_record_Block borrowed_then_returned = zen_round_trip_block(block, 2);
    const struct zen_record_Block moved_to_local = zen_round_trip_block(borrowed_then_returned, 0);
    const struct zen_res_record_Block wrapped = zen_wrap_block(zen_reassign_block(moved_to_local, 4));
    const int ok = method_ok && wrapped.present && wrapped.value.field_address == address &&
        wrapped.value.field_size == 1 && *wrapped.value.field_address == 0xff;
    if (!ok) {
        free(address);
        return 0;
    }

    const struct zen_result_5_Block_RejectedBlock success = zen_choose_block(wrapped.value, 1);
    if (!success.present) {
        free(address);
        return 0;
    }
    const struct zen_record_Block recovered_ok = zen_take_block(success);
    const struct zen_result_5_Block_RejectedBlock failure = zen_choose_block(recovered_ok, 8);
    if (failure.present || failure.value.error.field_requested != 8) {
        free(address);
        return 0;
    }
    const struct zen_record_Block recovered_error = zen_take_block(failure);
    const int recovered = recovered_error.field_address == address && recovered_error.field_size == 1 &&
        *recovered_error.field_address == 0xff;
    free(address);
    return recovered;
}

static int checks_std_bytes(void) {
    const uint8_t utf8[] = {0xf0, 0x90, 0x80, 0x80};
    const struct zen_slice_u8 full = {utf8, sizeof(utf8)};
    const struct zen_slice_u8 truncated = {utf8, sizeof(utf8) - 1};
    const struct zen_res_u16 big_endian = zen_read_u16_be(full, 1);
    const struct zen_res_u16 little_endian = zen_read_u16_le(full, 1);
    return zen_contains_byte(full, 0x90) && !zen_contains_byte(full, 0) &&
        !zen_contains_byte((struct zen_slice_u8){NULL, 0}, 0) &&
        big_endian.present && big_endian.value == 0x9080 &&
        little_endian.present && little_endian.value == 0x8090 &&
        !zen_read_u16_be(full, SIZE_MAX).present && !zen_read_u16_le(full, SIZE_MAX).present &&
        zen_is_valid_utf8(full) && !zen_is_valid_utf8(truncated);
}

static int checks_snapshot_view(void) {
    enum { width = ZEN_CST_ROW_BYTES, target = 3 * width };
    const uint8_t rows[4 * width] = {
        [ZEN_CST_DESCENDANTS_OFFSET] = 3,
        [width + ZEN_CST_DESCENDANTS_OFFSET] = 1,
        [2 * width + ZEN_CST_PARENT_OFFSET] = 1, [2 * width + ZEN_CST_FIELD_OFFSET] = 2,
        [target] = 0x2a, [target + ZEN_CST_FIELD_OFFSET] = 2,
        [target + ZEN_CST_BEGIN_OFFSET] = 0x78, [target + ZEN_CST_BEGIN_OFFSET + 1] = 0x56,
        [target + ZEN_CST_BEGIN_OFFSET + 2] = 0x34, [target + ZEN_CST_BEGIN_OFFSET + 3] = 0x12,
        [target + ZEN_CST_END_OFFSET + 3] = 0x80
    };
    const struct zen_slice_u8 bytes = {rows, sizeof(rows)};
    const struct zen_res_record_Cst view = zen_read_cst(bytes);
    if (!view.present || view.value.field_rows.bytes != rows || view.value.field_rows.len != sizeof(rows)) return 0;
    const size_t child = zen_child(bytes, 0, 2);
    if (child != target) return 0;
    const struct zen_record_Span span = zen_cst_span_at(&view.value, (struct zen_record_CstNodeId){child});
    return span.field_begin == 0x12345678 && span.field_end == 0x80000000 &&
        !zen_read_cst((struct zen_slice_u8){rows, sizeof(rows) - 1}).present;
}

static int checks_integer_literal(void) {
    const uint8_t text[] = "0xFFFFFFFFFFFFFFFF";
    const struct zen_slice_u8 bytes = { text, sizeof(text) - 1 };
    const struct zen_record_Span span = { 0, bytes.len };
    const struct zen_res_usize parsed = zen_parse_literal(bytes, span, SIZE_MAX);
    return parsed.present && parsed.value == SIZE_MAX &&
        !zen_parse_literal(bytes, span, SIZE_MAX - 1).present;
}

static int checks_reserve_then_push(size_t fd) {
    LimitedVec vec = zen_make_limited_vec(8, zen_system_allocator());
    const Growth initial = zen_limited_vec_push(vec, 0x29);
    vec = zen_limited_vec_recover(initial);
    const uint8_t *address = limited_bytes(&vec);
    const Growth failed = zen_limited_vec_reserve_then_push(vec, 9, fd, 0x64);
    vec = zen_limited_vec_recover(failed);
    const int preserved = initial.present && !failed.present && vec.field_len == 1 &&
        address && limited_bytes(&vec) == address && address[0] == 0x29;
    const Growth pushed = zen_limited_vec_reserve_then_push(vec, 8, fd, 0xff);
    vec = zen_limited_vec_recover(pushed);
    const uint8_t bytes[] = {0x29, 0xff};
    const int stored = pushed.present && vec.field_len == sizeof(bytes) && limited_bytes(&vec) &&
        memcmp(limited_bytes(&vec), bytes, sizeof(bytes)) == 0;
    zen_limited_vec_release(vec);
    return preserved && stored;
}

static int writes_slice(void) {
    int descriptors[2];
    if (pipe(descriptors) != 0) return 0;
    const uint8_t bytes[] = {0x61, 0, 0xff, 'L', 0, 'R', 'G', 'L', 0, 'R', 'F',
                             'P', 'A', 'T', 'P', 'A', 'T', 'B', 'F', 'C', 'S',
                             'T', 'T', 'T', 'T', 'T', 'T', 'M', 'B'};
    const struct zen_slice_u8 source = {bytes, 3};
    const int written = zen_write_checked((size_t)descriptors[1], source) &&
        zen_write_in_order((size_t)descriptors[1]) &&
        zen_write_guarded_in_order((size_t)descriptors[1], (size_t)descriptors[1]) &&
        zen_write_guarded_in_order((size_t)descriptors[1], SIZE_MAX) &&
        zen_check_result_try((size_t)descriptors[1], 0, 43) &&
        zen_check_result_try((size_t)descriptors[1], 1, 99) &&
        zen_check_try_logical((size_t)descriptors[1], 0, 0, 0) &&
        zen_check_try_logical((size_t)descriptors[1], 1, 1, 0) &&
        zen_check_try_logical((size_t)descriptors[1], 0, 1, 0) &&
        zen_check_try_logical((size_t)descriptors[1], 1, 0, 0) &&
        zen_check_try_logical((size_t)descriptors[1], 0, 1, 1) &&
        zen_check_try_logical((size_t)descriptors[1], 1, 0, 1) &&
        zen_check_try_match((size_t)descriptors[1], 0, 0) &&
        zen_check_try_match((size_t)descriptors[1], 1, 0) &&
        zen_check_try_match((size_t)descriptors[1], 1, 1) &&
        checks_reserve_then_push((size_t)descriptors[1]);
    close(descriptors[1]);
    uint8_t result[sizeof(bytes) + 1];
    const ssize_t count = read(descriptors[0], result, sizeof(result));
    close(descriptors[0]);
    return written && count == (ssize_t)sizeof(bytes) && memcmp(result, bytes, sizeof(bytes)) == 0 &&
        !zen_write_checked(SIZE_MAX, source);
}

static int traps(void (*operation)(void)) {
    // A trapping child can flush a second copy of the parent's buffered observations.
    if (fflush(stdout) != 0) return 0;
    const pid_t child = fork();
    if (child < 0) return 0;
    if (child == 0) {
        operation();
        _exit(0);
    }

    int status;
    return waitpid(child, &status, 0) == child && WIFSIGNALED(status) && WTERMSIG(status) == SIGABRT;
}

static void index_out_of_bounds(void) {
    const uint8_t byte = 0;
    (void)zen_slice_byte((struct zen_slice_u8){&byte, 1}, 1);
}

static void add_overflow(void) {
    (void)zen_add_offsets(SIZE_MAX, 1);
}

static void add_byte_overflow(void) { (void)zen_add_bytes(UINT8_MAX, 1); }

static void add_word_overflow(void) { (void)zen_add_words(UINT16_MAX, 1); }

static void subtract_underflow(void) {
    (void)zen_subtract_offsets(0, 1);
}

static void multiply_overflow(void) { (void)zen_multiply_offsets(SIZE_MAX, 2); }
static void divide_by_zero(void) { (void)zen_divide_offsets(9, 0); }
static void remainder_by_zero(void) { (void)zen_remainder_offsets(9, 0); }

// StorageRecord has an eight-byte-aligned tagged union at offset 8 and a u16 at 24.
static const uint8_t stored_records[64] = {
    [0] = 7, [8] = 2, [16] = 0x42, [18] = 0x34, [19] = 0x12, [24] = 0xcd, [25] = 0xab,
    [32] = 7, [40] = 1, [48] = 0xfe, [50] = 0xbc, [56] = 0xcd, [57] = 0xab
};
static const uint8_t stored_empty_record[32] = { [0] = 7, [24] = 0xcd, [25] = 0xab };
static const uint8_t stored_bad_prefix[32] = { [0] = 6, [24] = 0xcd, [25] = 0xab };

static void invalid_storage_tag(void) {
    uint8_t invalid[32] = { [8] = 3 };
    (void)zen_read_storage((struct zen_slice_u8){invalid, sizeof(invalid)}, 0);
}

static void invalid_storage_index(void) {
    (void)zen_read_storage((struct zen_slice_u8){stored_records, sizeof(stored_records)}, 2);
}

static void observe(const char *fixture, const char *name, uintmax_t value) {
    printf("%s\t%s\t%" PRIuMAX, fixture, name, value);
}

static void hex_bytes(const uint8_t *bytes, size_t count) {
    for (size_t i = 0; i < count; ++i) printf("%02x", (unsigned)bytes[i]);
}

static void observe_arguments(const uintmax_t *args, size_t count, int with_fd) {
    fputs(with_fd ? "\tfd:" : "\t", stdout);
    for (size_t i = 0; i < count; ++i) printf("%s%" PRIuMAX, i ? "," : "", args[i]);
    putchar('\n');
}

static void observe_bytes(struct zen_slice_u8 input) {
    fputs("\tbytes:", stdout);
    hex_bytes(input.bytes, input.len);
}

static void observe_slice(struct zen_slice_u8 input, const uintmax_t *index) {
    observe_bytes(input);
    if (index) printf(",%" PRIuMAX, *index);
    putchar('\n');
}

static void observe_range(struct zen_slice_u8 input, size_t begin, size_t end, struct zen_slice_u8 expected) {
    observe("std-bytes", "equal_range", zen_equal_range(input, begin, end, expected));
    observe_bytes(input);
    printf(",%zu,%zu,bytes:", begin, end);
    hex_bytes(expected.bytes, expected.len);
    putchar('\n');
}

static void observe_word(const char *fixture, const char *name, struct zen_res_u16 word,
                         struct zen_slice_u8 input, const uintmax_t *index) {
    printf("%s\t%s\t%s", fixture, name, word.present ? "some" : "none");
    if (word.present) printf(":%u", (unsigned)word.value);
    observe_slice(input, index);
}

#define ARGUMENTS(...) do { \
    const uintmax_t args[] = {0, __VA_ARGS__}; \
    observe_arguments(args + 1, sizeof(args) / sizeof(*args) - 1, 0); \
} while (0)

static void observe_vector(const char *name, const char *tag, LimitedVec vec) {
    observe("imported-allocator", name, zen_limited_vec_capacity(&vec));
    printf(":%s:", tag);
    hex_bytes(limited_bytes(&vec), vec.field_len);
}

// Send the operations and their arguments to the interpreter in execution order.
#define GROW(op, success, ...) do { \
    const Growth result = zen_limited_vec_##op(vec, __VA_ARGS__); \
    vec = zen_limited_vec_recover(result); \
    observe_vector("limited_vec_" #op, result.present ? "ok" : "err", vec); \
    ARGUMENTS(__VA_ARGS__); \
    if (result.present != (success)) return 0; \
} while (0)

static LimitedVec start_vector(size_t limit) {
    LimitedVec vec = zen_make_limited_vec(limit, zen_system_allocator());
    observe_vector("make_limited_vec", "new", vec);
    ARGUMENTS(limit);
    return vec;
}

static int observe_append(LimitedVec *vec, struct zen_slice_u8 bytes, int expected_error) {
    const struct zen_res_record_AppendError result = zen_limited_vec_append(vec, bytes);
    observe_vector("limited_vec_append", result.present ? "some" : "none", *vec);
    observe_slice(bytes, NULL);
    return result.present == expected_error;
}

static int observe_vectors(void) {
    const uint8_t data[] = {0x29, 0, 0xff};
    const struct zen_slice_u8 pair = {data + 1, 2};
    LimitedVec vec = start_vector(4);
    GROW(push, 1, data[0]);
    if (!observe_append(&vec, pair, 0) || !observe_append(&vec, (struct zen_slice_u8){NULL, 0}, 0)) return 0;
    GROW(reserve, 1, 4);
    GROW(reserve, 1, 3);
    if (!observe_append(&vec, (struct zen_slice_u8){data, 3}, 1)) return 0;
    const struct zen_slice_u8 last = {data, 1};
    const Growth filled = zen_limited_vec_append_bytes(vec, last);
    vec = zen_limited_vec_recover(filled);
    if (!filled.present || vec.field_len != 4) return 0;
    observe_vector("limited_vec_append_bytes", "ok", vec);
    observe_slice(last, NULL);
    zen_limited_vec_release(vec);

    // Doubling would exceed this allocator's limit, but the third byte fits.
    vec = start_vector(3);
    GROW(push, 1, data[0]);
    GROW(push, 1, data[1]);
    GROW(push, 1, data[2]);
    GROW(push, 0, 0x64);
    zen_limited_vec_release(vec);

    vec = start_vector(8);
    GROW(push, 1, 0x29);
    GROW(push, 1, 0x63);
    GROW(push, 1, 0xff);
    if (!observe_append(&vec, pair, 0) || !observe_append(&vec, pair, 0)) return 0;
    GROW(reserve_then_push, 1, 8, SIZE_MAX, 0x63);
    GROW(push, 0, 0x64);
    GROW(reserve_then_push, 0, 9, SIZE_MAX, 0x64);
    zen_limited_vec_release(vec);

    vec = start_vector(8);
    const size_t ranges[][3] = {{0, 2, 5}, {0, 0, 7}, {2, 1, 7}, {0, 2, 1}};
    for (size_t i = 0; i < sizeof(ranges) / sizeof(*ranges); ++i) {
        const size_t *args = ranges[i];
        const Growth result = zen_limited_vec_append_range_reserving(vec, pair, args[0], args[1], args[2]);
        vec = zen_limited_vec_recover(result);
        observe_vector("limited_vec_append_range_reserving", result.present ? "ok" : "err", vec);
        printf("\tbytes:");
        hex_bytes(pair.bytes, pair.len);
        printf(",%zu,%zu,%zu\n", args[0], args[1], args[2]);
        if (result.present != (i != 2)) return 0;
    }
    zen_limited_vec_release(vec);

    // Inject impossible capacities without allocating or accessing their bytes.
    vec = start_vector(0);
    vec.field_len = vec.field_block.field_storage.field_size = SIZE_MAX / 2 + 1;
    const Growth no_double = zen_limited_vec_push(vec, 1);
    vec = zen_limited_vec_recover(no_double);
    if (no_double.present || vec.field_len != SIZE_MAX / 2 + 1) return 0;
    vec.field_len = vec.field_block.field_storage.field_size = SIZE_MAX;
    const Growth no_space = zen_limited_vec_push(vec, 1);
    vec = zen_limited_vec_recover(no_space);
    if (no_space.present || vec.field_len != SIZE_MAX) return 0;
    vec.field_block.field_storage.field_size = 0;
    const struct zen_res_record_AppendError overflow = zen_limited_vec_append(&vec, pair);
    const Growth rejected = zen_limited_vec_append_range_reserving(vec, pair, 0, 2, 1);
    vec = zen_limited_vec_recover(rejected);
    if (!overflow.present || !overflow.value.field_capacity_overflow || rejected.present || vec.field_len != SIZE_MAX) return 0;
    vec.field_len = 0;
    observe_vector("reject_overflow", "err", vec);
    observe_slice(pair, NULL);
    GROW(reserve, 0, 1);
    zen_limited_vec_release(vec);
    return 1;
}

static int observe_write(const char *fixture, const char *name, const int *fds,
                         int result, const uintmax_t *args, size_t arg_count) {
    if (close(fds[1]) != 0) return 0;
    observe(fixture, name, result);
    putchar(':');
    uint8_t bytes[32];
    ssize_t count;
    while ((count = read(fds[0], bytes, sizeof(bytes))) > 0) hex_bytes(bytes, (size_t)count);
    if (close(fds[0]) != 0 || count < 0) return 0;
    observe_arguments(args, arg_count, 1);
    return 1;
}

#define SCALAR(fixture, fn, ...) do { \
    observe(fixture, #fn, zen_##fn(__VA_ARGS__)); \
    ARGUMENTS(__VA_ARGS__); \
} while (0)
#define TRAP(fixture, fn, check, ...) do { \
    printf("%s\t%s\t%s", fixture, #fn, traps(check) ? "trap" : "did not trap"); \
    ARGUMENTS(__VA_ARGS__); \
} while (0)
#define SLICE_PROBE(fixture, fn, bytes) do { \
    const struct zen_slice_u8 input = bytes; \
    observe(fixture, #fn, zen_##fn(input)); \
    observe_slice(input, NULL); \
} while (0)
#define INDEX_PROBE(fixture, fn, bytes, index) do { \
    const struct zen_slice_u8 input = bytes; \
    const uintmax_t at = index; \
    observe(fixture, #fn, zen_##fn(input, at)); \
    observe_slice(input, &at); \
} while (0)
#define INDEX_TRAP(fixture, fn, check, bytes, index) do { \
    const uintmax_t at = index; \
    printf("%s\t%s\t%s", fixture, #fn, traps(check) ? "trap" : "did not trap"); \
    observe_slice(bytes, &at); \
} while (0)
#define TRACE(fixture, fn, ...) do { \
    int fds[2]; \
    if (pipe(fds) != 0) return 0; \
    const size_t fd = (size_t)fds[1]; \
    const uintmax_t args[] = {__VA_ARGS__}; \
    if (!observe_write(fixture, #fn, fds, zen_##fn(__VA_ARGS__), args, sizeof(args) / sizeof(*args))) return 0; \
} while (0)
#define SLICE(bytes) (struct zen_slice_u8){bytes, sizeof(bytes)}

static int runtime_observations(void) {
    const uint8_t sample[] = {0x61, 0, 0xff};
    const uint8_t utf8[] = {0xf0, 0x90, 0x80, 0x80};
    const uint8_t one[] = {0};
    const uint8_t bad_record[32] = { [8] = 3 };
    SCALAR("linear", answer);
    SCALAR("linear", two_locals, 42);
    SCALAR("linear", literal_scope, 4);
    SCALAR("return-guard", guarded_byte_equals, 163, 131);
    SCALAR("return-guard", guarded_byte_equals, 163, 130);
    SCALAR("return-guard", guarded_byte_equals, 0, 0);
    observe("ffi-write", "write_checked", zen_write_checked(SIZE_MAX, SLICE(sample)));
    putchar(':');
    printf("\tfd:%" PRIuMAX ",bytes:", (uintmax_t)SIZE_MAX);
    hex_bytes(sample, sizeof(sample));
    putchar('\n');
    SCALAR("byte-loop", raise_to_limit, 255);
    SCALAR("byte-loop", count_to_limit, 255);
    SCALAR("byte-loop", shadow_loop_binding, 7);
    TRACE("ffi-write", write_in_order, fd);
    TRACE("ffi-write", check_result_try, fd, 0, 43);
    TRACE("ffi-write", check_result_try, fd, 1, 99);
    SCALAR("ffi-write", check_result_try, SIZE_MAX, 1, 99);
    TRACE("ffi-write", check_try_logical, fd, 0, 0, 0);
    TRACE("ffi-write", check_try_logical, fd, 1, 1, 0);
    TRACE("ffi-write", check_try_logical, fd, 0, 1, 0);
    TRACE("ffi-write", check_try_logical, fd, 1, 0, 0);
    TRACE("ffi-write", check_try_logical, fd, 0, 1, 1);
    TRACE("ffi-write", check_try_logical, fd, 1, 0, 1);
    TRACE("ffi-write", check_try_match, fd, 0, 0);
    TRACE("ffi-write", check_try_match, fd, 1, 0);
    TRACE("ffi-write", check_try_match, fd, 1, 1);
    TRACE("ir-ordered-calls", write_guarded_in_order, fd, fd);
    TRACE("ir-ordered-calls", write_guarded_in_order, fd, SIZE_MAX);
    SLICE_PROBE("slice-access", slice_length, SLICE(sample));
    INDEX_PROBE("slice-access", slice_byte, SLICE(sample), 2);
    INDEX_PROBE("slice-access", slice_has_a, SLICE(sample), 0);
    INDEX_PROBE("slice-access", slice_has_a, SLICE(sample), 1);
    INDEX_PROBE("slice-access", slice_has_a, SLICE(sample), SIZE_MAX);
    INDEX_TRAP("slice-access", slice_byte, index_out_of_bounds, SLICE(one), 1);
    SCALAR("usize-arithmetic", add_offsets, SIZE_MAX - 1, 1);
    SCALAR("usize-arithmetic", add_bytes, 254, 1);
    SCALAR("usize-arithmetic", add_words, 65534, 1);
    SCALAR("usize-arithmetic", subtract_offsets, 7, 3);
    SCALAR("usize-arithmetic", multiply_offsets, SIZE_MAX / 3, 3);
    SCALAR("usize-arithmetic", multiply_offsets, SIZE_MAX, 0);
    SCALAR("usize-arithmetic", divide_offsets, SIZE_MAX, 2);
    SCALAR("usize-arithmetic", remainder_offsets, SIZE_MAX, 2);
    SCALAR("usize-arithmetic", shift_word, 0xffff);
    SCALAR("usize-arithmetic", shift_offset, 3);
    SCALAR("usize-arithmetic", is_zero, 0);
    SCALAR("usize-arithmetic", bool_as_usize, 1);
    SCALAR("usize-arithmetic", bool_initializer, 1);
    SCALAR("usize-arithmetic", bool_reassignment, 0);
    TRAP("usize-arithmetic", add_offsets, add_overflow, SIZE_MAX, 1);
    TRAP("usize-arithmetic", add_bytes, add_byte_overflow, 255, 1);
    TRAP("usize-arithmetic", add_words, add_word_overflow, 65535, 1);
    TRAP("usize-arithmetic", subtract_offsets, subtract_underflow, 0, 1);
    TRAP("usize-arithmetic", multiply_offsets, multiply_overflow, SIZE_MAX, 2);
    TRAP("usize-arithmetic", divide_offsets, divide_by_zero, 9, 0);
    TRAP("usize-arithmetic", remainder_offsets, remainder_by_zero, 9, 0);
    SCALAR("payload-variant", check_payload_variants, SIZE_MAX);
    SCALAR("mutable-field", check_mutable_field, SIZE_MAX);
    SCALAR("import-call", import_mask, 0xfd);
    SCALAR("low-nibble", low_nibble, 0xfa);
    observe_word("optional-word", "literal_word", zen_literal_word(SLICE(sample)), SLICE(sample), NULL);
    observe_word("optional-word", "literal_word", zen_literal_word(SLICE(one)), SLICE(one), NULL);
    SCALAR("span-record", span_project, 257, SIZE_MAX);
    SCALAR("record-layout", failure_capacity, SIZE_MAX);
    SCALAR("record-layout", storage_round_trip, SIZE_MAX);
    INDEX_PROBE("record-layout", read_storage, SLICE(stored_records), 0);
    INDEX_PROBE("record-layout", read_storage, SLICE(stored_records), 1);
    INDEX_PROBE("record-layout", read_storage, SLICE(stored_empty_record), 0);
    INDEX_PROBE("record-layout", read_storage, SLICE(stored_bad_prefix), 0);
    INDEX_TRAP("record-layout", read_storage, invalid_storage_tag, SLICE(bad_record), 0);
    INDEX_TRAP("record-layout", read_storage, invalid_storage_index, SLICE(stored_records), 2);
    const struct zen_slice_u8 sequences[] = {
        SLICE(utf8), {utf8, 3}, SLICE(one), {(uint8_t[]){0xc2, 0xa2}, 2}, {(uint8_t[]){0xe2, 0x82, 0xac}, 3},
        {(uint8_t[]){0xc2, 0x41}, 2}, {(uint8_t[]){0xe0, 0x9f, 0xbf}, 3}, {(uint8_t[]){0xed, 0xa0, 0x80}, 3},
        {(uint8_t[]){0xf4, 0x8f, 0xbf, 0xbf}, 4}, {(uint8_t[]){0xf4, 0x90, 0x80, 0x80}, 4},
        {(uint8_t[]){0xf5}, 1}, {(uint8_t[]){0x80}, 1}, {(uint8_t[]){0xe2, 0x82, 0x41}, 3}
    };
    for (size_t i = 0; i < sizeof(sequences) / sizeof(*sequences); ++i) {
        SLICE_PROBE("std-bytes", is_valid_utf8, sequences[i]);
    }
    INDEX_PROBE("std-bytes", contains_byte, SLICE(sample), 0);
    INDEX_PROBE("std-bytes", contains_byte, SLICE(utf8), 0);
    observe("std-bytes", "equal", zen_equal(SLICE(sample), SLICE(sample)));
    observe_bytes(SLICE(sample));
    fputs(",bytes:", stdout);
    hex_bytes(sample, sizeof(sample));
    putchar('\n');
    observe_range(SLICE(sample), 1, 2, SLICE(one));
    observe_range(SLICE(sample), 0, 1, SLICE(one));
    observe_range(SLICE(sample), 2, 1, SLICE(one));
    observe_range(SLICE(sample), 1, SIZE_MAX, SLICE(one));
    const uintmax_t zero = 0;
    observe_word("std-bytes", "read_u16_be", zen_read_u16_be(SLICE(one), 0), SLICE(one), &zero);
    const uintmax_t offset = 1;
    observe_word("std-bytes", "read_u16_be", zen_read_u16_be(SLICE(utf8), offset), SLICE(utf8), &offset);
    observe_word("std-bytes", "read_u16_le", zen_read_u16_le(SLICE(utf8), offset), SLICE(utf8), &offset);
    const uintmax_t beyond = SIZE_MAX;
    observe_word("std-bytes", "read_u16_le", zen_read_u16_le(SLICE(utf8), beyond), SLICE(utf8), &beyond);
    const uintmax_t short_offset = 3;
    observe_word("std-bytes", "read_u16_be", zen_read_u16_be(SLICE(utf8), short_offset), SLICE(utf8), &short_offset);
    observe("span-record", "span_begin", zen_span_begin((struct zen_record_Span){257, SIZE_MAX}));
    putchar('\n');
    observe("owned-block", "owned_round_trip", checks_owned_block());
    putchar('\n');
    observe("std-mem", "system_allocation", checks_std_memory());
    putchar('\n');
    return observe_vectors();
}

static _Bool checks_sha256(void) {
    static const uint8_t expected[] = {
        0xba, 0x78, 0x16, 0xbf, 0x8f, 0x01, 0xcf, 0xea, 0x41, 0x41, 0x40, 0xde, 0x5d, 0xae, 0x22, 0x23,
        0xb0, 0x03, 0x61, 0xa3, 0x96, 0x17, 0x7a, 0x9c, 0xb4, 0x10, 0xff, 0x61, 0xf2, 0x00, 0x15, 0xad,
    };
    const struct zen_slice_u8 bytes = {(const uint8_t *)"_abc_", 5};
    uint8_t *digest = zen_platform_digest(bytes, 1, 3);
    const struct zen_slice_u8 full = {bytes.bytes + 1, 3};
    uint8_t *direct = zen_platform_digest(full, 0, full.len);
    const _Bool ok = digest && direct && !memcmp(digest, expected, sizeof expected) &&
        !memcmp(direct, expected, sizeof expected);
    free(direct);
    free(digest);
    return ok && !zen_platform_digest(bytes, 5, 1) && !zen_platform_digest(bytes, SIZE_MAX, 2);
}

int main(int argc, char **argv) {
    if (argc == 2 && strcmp(argv[1], "--runtime") == 0) return runtime_observations() ? 0 : 1;
    if (!checks_sha256() || !checks_std_bytes() || !checks_owned_block() || !checks_std_memory() ||
        !checks_reserve() || !checks_push() || !checks_append() || !checks_snapshot_view() ||
        !checks_integer_literal()) return 1;
    if (zen_failure_capacity(SIZE_MAX) != SIZE_MAX) return 1;
    if (!zen_check_payload_variants(SIZE_MAX)) return 1;
    if (zen_check_mutable_field(SIZE_MAX) != SIZE_MAX) return 1;
    if (zen_literal_scope(4) != 189) return 1;
    if (zen_answer() != UINT8_MAX || zen_two_locals(42) != 42 || !writes_slice()) return 1;
    const uint8_t bytes[] = {0x61, 0, 0xff};
    const struct zen_slice_u8 slice = {bytes, sizeof(bytes)};
    const struct zen_res_u16 word = zen_literal_word(slice);
    if (!word.present || word.value != 0x1234 || zen_literal_word((struct zen_slice_u8){bytes, 1}).present) return 1;
    if (zen_slice_length(slice) != sizeof(bytes) || zen_slice_byte(slice, 2) != 0xff || !traps(index_out_of_bounds)) return 1;
    if (!zen_slice_has_a(slice, 0) || zen_slice_has_a(slice, 1) || zen_slice_has_a(slice, SIZE_MAX)) return 1;
    if (zen_add_offsets(SIZE_MAX - 1, 1) != SIZE_MAX || zen_subtract_offsets(7, 3) != 4 ||
        zen_subtract_offsets(7, 7) != 0 || !traps(add_overflow) || !traps(subtract_underflow)) return 1;
    if (zen_add_bytes(UINT8_MAX - 1, 1) != UINT8_MAX || !traps(add_byte_overflow) ||
        zen_add_words(UINT16_MAX - 1, 1) != UINT16_MAX || !traps(add_word_overflow)) return 1;
    if (zen_bool_as_usize(0) != 0 || zen_bool_as_usize(1) != 1) return 1;
    if (zen_bool_initializer(0) != 0 || zen_bool_initializer(1) != 1) return 1;
    if (zen_bool_reassignment(0) != 0 || zen_bool_reassignment(1) != 1) return 1;
    const struct zen_record_Span span = zen_span_new(257, SIZE_MAX);
    if (span.field_begin != 257 || span.field_end != SIZE_MAX || zen_span_begin(span) != 257 ||
        zen_span_project(257, SIZE_MAX) != SIZE_MAX) return 1;
    if (zen_shadow_loop_binding(7) != 7) return 1;
    for (unsigned value = 0; value <= UINT8_MAX; ++value) {
        if (zen_raise_to_limit(value) != value) return 1;
        if (zen_count_to_limit(value) != value) return 1;
        if (zen_low_nibble(value) != (value & 0x0f)) return 1;
        if (zen_import_mask(value) != (value & 0x0f)) return 1;
        if (zen_is_zero(value) != (value == 0)) return 1;
        const unsigned low = value & 0x1f;
        const unsigned selected = low == 0 ? value : low | 0x80;
        if (!zen_guarded_byte_equals(value, selected)) return 1;
        if (zen_guarded_byte_equals(value, selected ^ 1)) return 1;
    }
    return 0;
}
