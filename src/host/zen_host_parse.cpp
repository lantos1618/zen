#include "zen_host_parse.h"
#include "tree_sitter_error.hpp"

#include <tree_sitter/api.h>

#include <limits>
#include <memory>
#include <string_view>

extern "C" const TSLanguage* tree_sitter_zen();

namespace {

template <typename Result, typename Inspect>
Result inspect_tree(const uint8_t *bytes, size_t capacity, size_t length, Result failure, Inspect inspect) {
    if (length > capacity || (length != 0 && !bytes) ||
        length > std::numeric_limits<uint32_t>::max()) {
        return failure;
    }

    std::unique_ptr<TSParser, decltype(&ts_parser_delete)> parser(ts_parser_new(), ts_parser_delete);
    if (!parser || !ts_parser_set_language(parser.get(), tree_sitter_zen())) return failure;

    const char* source = bytes ? reinterpret_cast<const char*>(bytes) : "";
    std::unique_ptr<TSTree, decltype(&ts_tree_delete)> tree(
        ts_parser_parse_string(parser.get(), nullptr, source, static_cast<uint32_t>(length)),
        ts_tree_delete);
    if (!tree) return failure;
    return inspect(ts_tree_root_node(tree.get()));
}

struct WireTag {
    uint8_t code;
    std::string_view spelling;
};

constexpr std::string_view mutable_marker = "::";

// The Zen compiler and byte probe decode these snapshot tags.
constexpr WireTag kinds[] = {
    {1, "declaration"}, {2, "declaration_name"}, {3, "function"},
    {4, "parameters"}, {5, "parameter"}, {6, "block"},
    {7, "binary_expression"}, {8, "parenthesized_expression"},
    {9, "identifier"}, {10, "number_literal"}, {11, "&"},
    {12, "="}, {13, ":"}, {14, "export_marker"},
    {15, "let_statement"}, {16, mutable_marker},
    {17, "return_guard_statement"}, {18, "boolean_literal"},
    {19, "call_expression"}, {20, "=="},
    {21, "member_expression"}, {22, "|"}, {23, "<<"},
    {24, "while_statement"}, {25, "::="}, {26, "<"},
    {27, "import_declaration"}, {28, "function_signature"}, {29, "struct_body"},
    {30, "ffi_binding"}, {31, "c_symbol"}, {32, "generic_type"}, {33, "string_literal"},
    {34, "member_declaration"}, {35, "named_argument"}, {36, "index_expression"},
    {37, "+"}, {38, "-"}, {39, "&&"}, {40, "||"},
    {41, "unary_expression"}, {42, "!"}, {43, "unit"}, {44, "self_type"},
    {45, "impl_declaration"}, {46, "impl_signature"}, {47, "record_field"}, {48, "!="},
    {49, "match_expression"}, {50, "match_arm"}, {51, "destructure_pattern"},
    {52, "expression_statement"},
    {53, "braced_enum_body"}, {54, "braced_variant"},
    {55, "*"}, {56, "%"},
    {57, "enum_body"}, {58, "enum_variant"}, {59, "path_pattern"}, {61, "/"},
    {62, "try_expression"},
};
constexpr WireTag fields[] = {
    {1, "name"}, {2, "value"}, {3, "parameters"}, {4, "type"},
    {5, "return_type"}, {6, "body"}, {7, "left"}, {8, "operator"},
    {9, "right"}, {10, "exported"}, {11, "mutability"}, {12, "type_parameters"},
    {13, "target"}, {14, "condition"}, {15, "pattern"},
    {16, "function"}, {17, "arguments"}, {18, "type_arguments"},
    {19, "object"}, {20, "property"},
    {21, "module"},
    {22, "host"}, {23, "adapter"}, {24, "header"}, {25, "symbol"},
    {26, "array"}, {27, "index"}, {28, "operand"},
    {29, "trait"}, {30, "method"},
    {31, "bound"},
    {32, "binder"},
    {33, "subject"}, {34, "arm"},
    {35, "payload"}, {36, "discriminant"}, {37, "error"},
};

template <size_t Count>
uint8_t wire_tag(const WireTag (&tags)[Count], std::string_view spelling) {
    for (const auto& tag : tags) {
        if (tag.spelling == spelling) return tag.code;
    }
    return std::numeric_limits<uint8_t>::max();
}

void write_offset(uint8_t* output, uint32_t offset) {
    for (unsigned byte = 0; byte < sizeof(offset); ++byte) {
        output[byte] = static_cast<uint8_t>(offset >> (byte * 8));
    }
}

struct CstSnapshot {
    uint8_t* output;
    size_t capacity;
    size_t size = 0;

    bool append(TSTreeCursor& cursor, uint16_t parent, const char* field) {
        const auto row_index = size / ZEN_CST_ROW_BYTES;
        if (capacity - size < ZEN_CST_ROW_BYTES || row_index > std::numeric_limits<uint16_t>::max()) return false;

        const auto node = ts_tree_cursor_current_node(&cursor);
        auto* row = output + size;
        size += ZEN_CST_ROW_BYTES;
        row[0] = wire_tag(kinds, ts_node_type(node));
        row[ZEN_CST_FIELD_OFFSET] = field ? wire_tag(fields, field) : 0;
        row[ZEN_CST_PARENT_OFFSET] = static_cast<uint8_t>(parent);
        row[ZEN_CST_PARENT_OFFSET + 1] = static_cast<uint8_t>(parent >> 8);
        write_offset(row + ZEN_CST_BEGIN_OFFSET, ts_node_start_byte(node));
        write_offset(row + ZEN_CST_END_OFFSET, ts_node_end_byte(node));

        if (ts_tree_cursor_goto_first_child(&cursor)) {
            do {
                const auto child = ts_tree_cursor_current_node(&cursor);
                const char* role = ts_tree_cursor_current_field_name(&cursor);
                if (!ts_node_is_extra(child) &&
                    (ts_node_is_named(child) || role || mutable_marker == ts_node_type(child)) &&
                    !append(cursor, static_cast<uint16_t>(row_index), role)) {
                    return false;
                }
            } while (ts_tree_cursor_goto_next_sibling(&cursor));
            ts_tree_cursor_goto_parent(&cursor);
        }
        return true;
    }
};

}

uint8_t zen_host_parse_bytes(const uint8_t *bytes, size_t capacity, size_t length) {
    return inspect_tree<uint8_t>(bytes, capacity, length, ZEN_PARSE_FAILED, [](TSNode root) {
        return ts_node_has_error(root) ? ZEN_PARSE_SYNTAX_ERROR : ZEN_PARSE_VALID;
    });
}

zen_cst_result zen_host_snapshot_cst_checked(const uint8_t *bytes, size_t capacity, size_t length,
                                             uint8_t *output, size_t output_capacity) {
    const zen_cst_result failure{ZEN_CST_FAILED, 0, 0, 0};
    if (!output) return failure;
    return inspect_tree(bytes, capacity, length, failure, [&](TSNode root) -> zen_cst_result {
        if (ts_node_has_error(root)) {
            const auto error = zen::first_syntax_error(root);
            return {ZEN_CST_INVALID_SYNTAX, 0, ts_node_start_byte(error), ts_node_end_byte(error)};
        }
        CstSnapshot snapshot{output, output_capacity};
        auto cursor = ts_tree_cursor_new(root);
        const bool copied = snapshot.append(cursor, 0, nullptr);
        ts_tree_cursor_delete(&cursor);
        if (!copied) return {ZEN_CST_CAPACITY_EXCEEDED, 0, 0, 0};
        return {ZEN_CST_COPIED, snapshot.size, 0, 0};
    });
}

size_t zen_host_snapshot_cst(const uint8_t *bytes, size_t capacity, size_t length,
                             uint8_t *output, size_t output_capacity) {
    return zen_host_snapshot_cst_checked(bytes, capacity, length, output, output_capacity).byte_count;
}
