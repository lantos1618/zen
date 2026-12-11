#ifndef ZEN_HOST_PARSE_H
#define ZEN_HOST_PARSE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    ZEN_PARSE_FAILED = 0,
    ZEN_PARSE_VALID = 1,
    ZEN_PARSE_SYNTAX_ERROR = 2,
};

enum {
    ZEN_CST_ROW_BYTES = 12,
    ZEN_CST_FIELD_OFFSET = 1,
    ZEN_CST_PARENT_OFFSET = 2,
    ZEN_CST_BEGIN_OFFSET = 4,
    ZEN_CST_END_OFFSET = 8,
    ZEN_CST_MAX_BYTES = (UINT16_MAX + 1) * ZEN_CST_ROW_BYTES,
    /* The driver adds this row between independently parsed interfaces. */
    ZEN_CST_INTERFACE_BOUNDARY = 60,
};

/* Borrow bytes for this call. The shim frees both the parser and the tree before returning. */
uint8_t zen_host_parse_bytes(const uint8_t *bytes, size_t capacity, size_t length);

enum zen_cst_status {
    ZEN_CST_FAILED,
    ZEN_CST_COPIED,
    ZEN_CST_INVALID_SYNTAX,
    ZEN_CST_CAPACITY_EXCEEDED,
};

struct zen_cst_result {
    enum zen_cst_status status;
    size_t byte_count;
    uint32_t error_begin;
    uint32_t error_end;
};

struct zen_cst_result zen_host_snapshot_cst_checked(const uint8_t *bytes, size_t capacity, size_t length,
                                                    uint8_t *output, size_t output_capacity);

/* Copy preorder CST rows. Each row carries a kind and field code, a little-endian
 * u16 parent row index, and two little-endian u32 source offsets. Extras and
 * anonymous tokens with no field are skipped except the mutable binding marker.
 * Return bytes written, or zero on failure.
 */
size_t zen_host_snapshot_cst(const uint8_t *bytes, size_t capacity, size_t length,
                             uint8_t *output, size_t output_capacity);

#ifdef __cplusplus
}
#endif

#endif
