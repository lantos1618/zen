#ifndef ZEN_COMPILER_MAIN_HPP
#define ZEN_COMPILER_MAIN_HPP

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct zen_slice_u8 {
    const uint8_t *bytes;
    size_t len;
};

struct zen_variant_DiagnosticCode {
    uint32_t tag;
};

enum { ZEN_DIAGNOSTIC_INPUT, ZEN_DIAGNOSTIC_HEADER, ZEN_DIAGNOSTIC_INTERFACE };

struct zen_variant_DiagnosticSource {
    uint32_t tag;
};

struct zen_record_CompileError {
    struct zen_variant_DiagnosticCode field_code;
    struct zen_variant_DiagnosticSource field_source;
    size_t field_begin;
    size_t field_end;
};

struct zen_res_record_CompileError {
    bool present;
    struct zen_record_CompileError value;
};

enum { ZEN_OUTPUT_C, ZEN_OUTPUT_IR };

struct zen_variant_CompileOutput {
    uint32_t tag;
};

struct zen_record_Span {
    size_t field_begin;
    size_t field_end;
};

struct zen_res_record_Span {
    bool present;
    struct zen_record_Span value;
};

struct zen_record_SourceImport {
    struct zen_record_Span field_module;
    size_t field_next;
    bool field_sibling;
};

struct zen_res_record_SourceImport {
    bool present;
    struct zen_record_SourceImport value;
};

struct zen_res_record_SourceImport zen_next_source_import(struct zen_slice_u8 cst, size_t start);
struct zen_res_record_Span zen_catalog_error_module(struct zen_slice_u8 cst, struct zen_record_Span error);

struct zen_res_record_CompileError zen_compile_module_with_headers(
    size_t fd, struct zen_variant_CompileOutput output, struct zen_slice_u8 source, struct zen_slice_u8 cst,
    struct zen_slice_u8 interface_source, struct zen_slice_u8 interface_cst,
    struct zen_slice_u8 header_source, struct zen_slice_u8 header_cst);
struct zen_slice_u8 zen_diagnostic_message(struct zen_variant_DiagnosticCode code);

#ifdef __cplusplus
}
#endif

#endif
