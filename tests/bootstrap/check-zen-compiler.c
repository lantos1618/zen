#include <signal.h>
#include <stddef.h>
#include <stdint.h>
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
struct zen_record_AppendError { _Bool field_capacity_overflow; };
struct zen_res_record_AppendError { _Bool present; struct zen_record_AppendError value; };
struct zen_res_u16 { _Bool present; uint16_t value; };
struct zen_res_usize { _Bool present; size_t value; };
struct zen_record_LimitedAllocator {
    size_t field_max_size;
    struct zen_record_SystemAllocator field_backing;
};
struct zen_record_generic_6_DynVec_r16_LimitedAllocator {
    struct zen_record_Block field_block;
    size_t field_len;
    struct zen_record_LimitedAllocator field_allocator;
};
struct zen_record_generic_11_GrowFailure_r16_LimitedAllocator {
    struct zen_record_generic_6_DynVec_r16_LimitedAllocator field_vec;
};
struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator {
    _Bool present;
    union {
        struct zen_record_generic_6_DynVec_r16_LimitedAllocator ok;
        struct zen_record_generic_11_GrowFailure_r16_LimitedAllocator error;
    } value;
};

uint8_t zen_answer(void);
uint8_t zen_two_locals(uint8_t value);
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
size_t zen_bool_as_usize(_Bool value);
size_t zen_bool_initializer(_Bool flag);
size_t zen_bool_reassignment(_Bool flag);
struct zen_res_u16 zen_literal_word(struct zen_slice_u8 bytes);
struct zen_res_usize zen_parse_literal(struct zen_slice_u8 source, struct zen_record_Span span, size_t limit);
struct zen_res_u16 zen_read_u16_be(struct zen_slice_u8 bytes, size_t offset);
struct zen_res_u16 zen_read_u16_le(struct zen_slice_u8 bytes, size_t offset);
_Bool zen_is_valid_utf8(struct zen_slice_u8 bytes);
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
struct zen_record_generic_6_DynVec_r16_LimitedAllocator zen_make_limited_vec(size_t max_size, struct zen_record_SystemAllocator backing);
size_t zen_limited_vec_capacity(const struct zen_record_generic_6_DynVec_r16_LimitedAllocator *vec);
struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator
zen_limited_vec_reserve(struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec, size_t capacity);
struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator
zen_limited_vec_push(struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec, uint8_t byte);
struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator
zen_limited_vec_reserve_then_push(struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec,
                                  size_t capacity, size_t fd, uint8_t byte);
struct zen_res_record_AppendError
zen_limited_vec_append(struct zen_record_generic_6_DynVec_r16_LimitedAllocator *vec, struct zen_slice_u8 bytes);
struct zen_record_generic_6_DynVec_r16_LimitedAllocator
zen_limited_vec_recover(struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator result);
void zen_limited_vec_release(struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec);
struct zen_record_SystemAllocator zen_system_allocator(void);
struct zen_res_record_Block zen_system_allocator_allocate(struct zen_record_SystemAllocator *allocator,
                                                           struct zen_record_Layout layout);
void zen_block_release(struct zen_record_Block block);

static int checks_std_memory(void) {
    struct zen_record_SystemAllocator allocator = zen_system_allocator();
    const struct zen_res_record_Block allocated =
        zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){128, 64});
    if (!allocated.present) return 0;
    const int aligned = allocated.value.field_address != NULL &&
        (uintptr_t)allocated.value.field_address % 64 == 0 && allocated.value.field_size == 128;
    if (aligned) allocated.value.field_address[127] = 1;
    zen_block_release(allocated.value);

    const struct zen_res_record_Block empty =
        zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){0, 64});
    if (!empty.present) return 0;
    const int empty_block = empty.value.field_address == NULL && empty.value.field_size == 0;
    zen_block_release(empty.value);

    const struct zen_res_record_Block invalid =
        zen_system_allocator_allocate(&allocator, (struct zen_record_Layout){128, 3});
    if (invalid.present) zen_block_release(invalid.value);
    return aligned && empty_block && !invalid.present;
}

static int checks_reserve(void) {
    const uint8_t bytes[] = {0x29, 0, 0xff};
    struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec = zen_make_limited_vec(8, zen_system_allocator());
    const int empty = zen_limited_vec_capacity(&vec) == 0 && vec.field_len == 0 &&
        vec.field_block.field_address == NULL && vec.field_allocator.field_max_size == 8;
    const struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator initial = zen_limited_vec_reserve(vec, sizeof(bytes));
    vec = zen_limited_vec_recover(initial);
    if (!empty || !initial.present || zen_limited_vec_capacity(&vec) != sizeof(bytes) || !vec.field_block.field_address) {
        zen_limited_vec_release(vec);
        return 0;
    }
    memcpy(vec.field_block.field_address, bytes, sizeof(bytes));
    vec.field_len = sizeof(bytes);

    const struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator growth = zen_limited_vec_reserve(vec, 8);
    vec = zen_limited_vec_recover(growth);
    uint8_t *address = vec.field_block.field_address;
    const int grown = growth.present && address && zen_limited_vec_capacity(&vec) == 8 &&
        vec.field_len == sizeof(bytes) && memcmp(address, bytes, sizeof(bytes)) == 0;
    const struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator failure = zen_limited_vec_reserve(vec, 9);
    vec = zen_limited_vec_recover(failure);
    const int recovered = !failure.present && vec.field_block.field_address == address &&
        zen_limited_vec_capacity(&vec) == 8 && vec.field_len == sizeof(bytes) &&
        vec.field_allocator.field_max_size == 8 && address && memcmp(address, bytes, sizeof(bytes)) == 0;
    zen_limited_vec_release(vec);
    return grown && recovered;
}

static int checks_push(void) {
    const uint8_t bytes[] = {0x29, 0, 0xff, 0x63};
    const size_t capacities[] = {1, 2, 4, 4};
    struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec = zen_make_limited_vec(4, zen_system_allocator());
    for (size_t i = 0; i < sizeof(bytes); ++i) {
        const struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator result = zen_limited_vec_push(vec, bytes[i]);
        vec = zen_limited_vec_recover(result);
        if (!result.present || zen_limited_vec_capacity(&vec) != capacities[i] ||
            vec.field_len != i + 1 || !vec.field_block.field_address ||
            memcmp(vec.field_block.field_address, bytes, i + 1) != 0) {
            zen_limited_vec_release(vec);
            return 0;
        }
    }
    uint8_t *address = vec.field_block.field_address;
    const struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator failed = zen_limited_vec_push(vec, 0x64);
    vec = zen_limited_vec_recover(failed);
    const int recovered = !failed.present && vec.field_block.field_address == address &&
        zen_limited_vec_capacity(&vec) == 4 && vec.field_len == sizeof(bytes) &&
        memcmp(address, bytes, sizeof(bytes)) == 0;
    zen_limited_vec_release(vec);
    return recovered;
}

static int checks_append(void) {
    const uint8_t bytes[] = {0x29, 0, 0xff, 0x63};
    struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec = zen_make_limited_vec(4, zen_system_allocator());
    const struct zen_res_record_AppendError first = zen_limited_vec_append(&vec, (struct zen_slice_u8){bytes, 2});
    const int started = !first.present && vec.field_len == 2 && zen_limited_vec_capacity(&vec) == 2;
    const struct zen_res_record_AppendError second = zen_limited_vec_append(&vec, (struct zen_slice_u8){bytes + 2, 2});
    uint8_t *address = vec.field_block.field_address;
    const int grown = !second.present && address && vec.field_len == sizeof(bytes) &&
        zen_limited_vec_capacity(&vec) == 4 && memcmp(address, bytes, sizeof(bytes)) == 0;
    const uint8_t extra = 0x64;
    const struct zen_res_record_AppendError failed = zen_limited_vec_append(&vec, (struct zen_slice_u8){&extra, 1});
    const int recovered = failed.present && !failed.value.field_capacity_overflow && address &&
        vec.field_block.field_address == address && vec.field_len == sizeof(bytes) &&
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
    return big_endian.present && big_endian.value == 0x9080 &&
        little_endian.present && little_endian.value == 0x8090 &&
        !zen_read_u16_be(full, SIZE_MAX).present && !zen_read_u16_le(full, SIZE_MAX).present &&
        zen_is_valid_utf8(full) && !zen_is_valid_utf8(truncated);
}

static int checks_snapshot_view(void) {
    const uint8_t rows[24] = { [12] = 0x2a, [13] = 2,
        [16] = 0x78, [17] = 0x56, [18] = 0x34, [19] = 0x12, [23] = 0x80 };
    const struct zen_slice_u8 bytes = {rows, sizeof(rows)};
    const struct zen_res_record_Cst view = zen_read_cst(bytes);
    if (!view.present || view.value.field_rows.bytes != rows || view.value.field_rows.len != sizeof(rows)) return 0;
    const size_t child = zen_child(bytes, 0, 2);
    if (child != 12) return 0;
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
    typedef struct zen_result_37_generic_6_DynVec_r16_LimitedAllocator_generic_11_GrowFailure_r16_LimitedAllocator Result;
    struct zen_record_generic_6_DynVec_r16_LimitedAllocator vec = zen_make_limited_vec(8, zen_system_allocator());
    const Result initial = zen_limited_vec_push(vec, 0x29);
    vec = zen_limited_vec_recover(initial);
    uint8_t *address = vec.field_block.field_address;
    const Result failed = zen_limited_vec_reserve_then_push(vec, 9, fd, 0x64);
    vec = zen_limited_vec_recover(failed);
    const int preserved = initial.present && !failed.present && vec.field_len == 1 &&
        address && vec.field_block.field_address == address && address[0] == 0x29;
    const Result pushed = zen_limited_vec_reserve_then_push(vec, 8, fd, 0xff);
    vec = zen_limited_vec_recover(pushed);
    const uint8_t bytes[] = {0x29, 0xff};
    const int stored = pushed.present && vec.field_len == sizeof(bytes) && vec.field_block.field_address &&
        memcmp(vec.field_block.field_address, bytes, sizeof(bytes)) == 0;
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

int main(void) {
    if (!checks_std_bytes() || !checks_owned_block() || !checks_std_memory() ||
        !checks_reserve() || !checks_push() || !checks_append() || !checks_snapshot_view() ||
        !checks_integer_literal()) return 1;
    if (zen_failure_capacity(SIZE_MAX) != SIZE_MAX) return 1;
    if (!zen_check_payload_variants(SIZE_MAX)) return 1;
    if (zen_check_mutable_field(SIZE_MAX) != SIZE_MAX) return 1;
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
