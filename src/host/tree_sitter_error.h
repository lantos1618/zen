#ifndef ZEN_TREE_SITTER_ERROR_H
#define ZEN_TREE_SITTER_ERROR_H

#include <tree_sitter/api.h>

#ifdef __cplusplus
extern "C" {
#endif

struct zen_error_span { uint32_t begin, end; };
struct zen_error_span zen_first_syntax_error(TSNode node);

#ifdef __cplusplus
}
#endif

#endif
