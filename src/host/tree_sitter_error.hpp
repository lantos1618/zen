#pragma once

#include <tree_sitter/api.h>

#include <cstdint>

namespace zen {

inline TSNode first_syntax_error(TSNode node) {
    if (ts_node_is_error(node) || ts_node_is_missing(node)) return node;
    const auto children = ts_node_child_count(node);
    for (std::uint32_t index = 0; index < children; ++index) {
        const auto child = ts_node_child(node, index);
        if (ts_node_has_error(child) || ts_node_is_missing(child)) return first_syntax_error(child);
    }
    return node;
}

}  // namespace zen
