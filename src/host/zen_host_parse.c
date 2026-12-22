#include "zen_host_parse.h"
#include "tree_sitter_error.h"

#include <stdbool.h>
#include <string.h>

static const char empty_source[] = "";

const TSLanguage *tree_sitter_zen(void);

struct zen_slice_u8 { const uint8_t *bytes; size_t len; };
uint8_t zen_cst_kind_tag(struct zen_slice_u8 name);
uint8_t zen_cst_field_tag(struct zen_slice_u8 name);
uint8_t zen_cst_mutable_tag(void);

static TSTree *parse(const uint8_t *bytes, size_t capacity, size_t length) {
    if (length > capacity || length > UINT32_MAX || (length && !bytes)) return NULL;
    TSParser *parser = ts_parser_new();
    if (!parser) return NULL;
    const char *source = bytes ? (const char *)bytes : empty_source;
    TSTree *tree = ts_parser_set_language(parser, tree_sitter_zen())
        ? ts_parser_parse_string(parser, NULL, source, (uint32_t)length) : NULL;
    ts_parser_delete(parser);
    return tree;
}

uint8_t zen_host_parse_bytes(const uint8_t *bytes, size_t capacity, size_t length) {
    TSTree *tree = parse(bytes, capacity, length);
    if (!tree) return ZEN_PARSE_FAILED;
    const bool invalid = ts_node_has_error(ts_tree_root_node(tree));
    ts_tree_delete(tree);
    return invalid ? ZEN_PARSE_SYNTAX_ERROR : ZEN_PARSE_VALID;
}

static void write_u16(uint8_t *output, uint16_t value) {
    output[0] = (uint8_t)value;
    output[1] = (uint8_t)(value >> 8);
}

static void write_offset(uint8_t *output, uint32_t offset) {
    for (unsigned byte = 0; byte < sizeof(offset); ++byte) {
        output[byte] = (uint8_t)(offset >> (byte * 8));
    }
}

// Resolve grammar spellings once per snapshot. IDs outside the inline table
// still use the same Zen mapping.
enum { tag_slots = 256 };
struct snapshot {
    uint8_t *output;
    size_t capacity, size;
    uint8_t kind_codes[tag_slots], field_codes[tag_slots], mutable_tag;
};

static uint8_t lookup(uint8_t *codes, uint16_t id, const char *(*spelling)(const TSLanguage *, uint16_t),
                      uint8_t (*tag)(struct zen_slice_u8)) {
    if (id < tag_slots && codes[id]) return codes[id];
    const char *name = spelling(tree_sitter_zen(), id);
    const uint8_t code = tag((struct zen_slice_u8){(const uint8_t *)name, strlen(name)});
    if (id < tag_slots) codes[id] = code;
    return code;
}

static uint8_t kind_of(struct snapshot *out, TSNode node) {
    return lookup(out->kind_codes, ts_node_symbol(node), ts_language_symbol_name, zen_cst_kind_tag);
}

static bool append(struct snapshot *out, TSTreeCursor *cursor, TSNode node,
                   uint16_t parent, uint8_t kind, uint8_t field) {
    const size_t index = out->size / ZEN_CST_ROW_BYTES;
    if (out->capacity - out->size < ZEN_CST_ROW_BYTES || index > UINT16_MAX) return false;

    uint8_t *row = out->output + out->size;
    out->size += ZEN_CST_ROW_BYTES;
    row[0] = kind;
    row[ZEN_CST_FIELD_OFFSET] = field;
    write_u16(row + ZEN_CST_PARENT_OFFSET, parent);
    write_offset(row + ZEN_CST_BEGIN_OFFSET, ts_node_start_byte(node));
    write_offset(row + ZEN_CST_END_OFFSET, ts_node_end_byte(node));

    if (ts_tree_cursor_goto_first_child(cursor)) {
        do {
            const TSNode child = ts_tree_cursor_current_node(cursor);
            if (ts_node_is_extra(child)) continue;
            const TSFieldId id = ts_tree_cursor_current_field_id(cursor);
            const uint8_t role = id ? lookup(out->field_codes, id, ts_language_field_name_for_id, zen_cst_field_tag) : 0;
            const uint8_t tag = kind_of(out, child);
            if (!role && !ts_node_is_named(child) && tag != out->mutable_tag) continue;
            if (!append(out, cursor, child, (uint16_t)index, tag, role)) return false;
        } while (ts_tree_cursor_goto_next_sibling(cursor));
        ts_tree_cursor_goto_parent(cursor);
    }
    const size_t descendants = out->size / ZEN_CST_ROW_BYTES - index - 1;
    write_u16(row + ZEN_CST_DESCENDANTS_OFFSET, (uint16_t)descendants);
    return true;
}

static struct zen_cst_result snapshot_root(TSNode root, uint8_t *output, size_t capacity) {
    if (ts_node_has_error(root)) {
        const struct zen_error_span error = zen_first_syntax_error(root);
        return (struct zen_cst_result){ZEN_CST_INVALID_SYNTAX, 0, error.begin, error.end};
    }
    struct snapshot out = {.output = output, .capacity = capacity, .mutable_tag = zen_cst_mutable_tag()};
    TSTreeCursor cursor = ts_tree_cursor_new(root);
    const bool copied = append(&out, &cursor, root, 0, kind_of(&out, root), 0);
    ts_tree_cursor_delete(&cursor);
    if (!copied) return (struct zen_cst_result){.status = ZEN_CST_CAPACITY_EXCEEDED};
    return (struct zen_cst_result){.status = ZEN_CST_COPIED, .byte_count = out.size};
}

struct zen_cst_result zen_host_snapshot_cst_checked(const uint8_t *bytes, size_t capacity, size_t length,
                                                    uint8_t *output, size_t output_capacity) {
    TSTree *tree = output ? parse(bytes, capacity, length) : NULL;
    if (!tree) return (struct zen_cst_result){.status = ZEN_CST_FAILED};
    const struct zen_cst_result result = snapshot_root(ts_tree_root_node(tree), output, output_capacity);
    ts_tree_delete(tree);
    return result;
}
