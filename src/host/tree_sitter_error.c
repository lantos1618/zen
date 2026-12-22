#include "tree_sitter_error.h"

// A missing delimiter can follow one or more comment nodes. Insert it
// beside the last real token, leaving ordinary error ranges untouched.
static uint32_t insertion_point(TSNode parent, uint32_t index, TSNode missing) {
    while (index != 0) {
        const TSNode previous = ts_node_child(parent, --index);
        if (!ts_node_is_extra(previous)) return ts_node_end_byte(previous);
    }
    return ts_node_start_byte(missing);
}

struct zen_error_span zen_first_syntax_error(TSNode node) {
    if (!ts_node_is_error(node)) {
        const uint32_t children = ts_node_child_count(node);
        for (uint32_t index = 0; index < children; ++index) {
            const TSNode child = ts_node_child(node, index);
            if (ts_node_is_missing(child)) {
                const uint32_t at = insertion_point(node, index, child);
                return (struct zen_error_span){at, at};
            }
            if (ts_node_has_error(child)) return zen_first_syntax_error(child);
        }
    }
    return (struct zen_error_span){ts_node_start_byte(node), ts_node_end_byte(node)};
}
