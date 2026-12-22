#ifndef ZEN_COMPILER_MAIN_H
#define ZEN_COMPILER_MAIN_H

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

struct zen_record_SystemAllocator { size_t field_min_alignment; };
struct zen_record_Allocation { uint8_t *field_address; size_t field_size; };
struct zen_record_generic_5_Block_r15_SystemAllocator {
    struct zen_record_Allocation field_storage;
    struct zen_record_SystemAllocator field_allocator;
};
struct zen_record_generic_6_DynVec_r15_SystemAllocator {
    struct zen_record_generic_5_Block_r15_SystemAllocator field_block;
    size_t field_len;
};
struct zen_record_SourceBuffer {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator field_bytes;
    struct zen_record_generic_5_Block_r15_SystemAllocator field_snapshot;
};
struct zen_res_record_SourceBuffer {
    bool present;
    struct zen_record_SourceBuffer value;
};

struct zen_record_SystemAllocator zen_system_allocator(void);
struct zen_res_record_SourceBuffer zen_source_buffer(struct zen_record_SystemAllocator mem, size_t capacity);
bool zen_source_buffer_extend(struct zen_record_SourceBuffer *buffer, struct zen_slice_u8 chunk);
void zen_source_buffer_release(struct zen_record_SourceBuffer buffer);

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

struct zen_record_Artifact {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator field_bytes;
};

int32_t zen_main(size_t argc, size_t argv);
bool zen_write_output(size_t fd, struct zen_slice_u8 bytes);

struct zen_variant_CompileOutput {
    uint32_t tag;
};

struct zen_variant_Optimization { uint32_t tag; };
struct zen_variant_TargetOs { uint32_t tag; };
struct zen_record_BuildOptions {
    struct zen_variant_Optimization field_optimization;
    struct zen_variant_TargetOs field_target_os;
    bool field_debug;
};

struct zen_record_Span {
    size_t field_begin;
    size_t field_end;
};

struct zen_res_record_Span {
    bool present;
    struct zen_record_Span value;
};

struct zen_res_record_CompileError zen_compile_module_with_headers(
    size_t fd, struct zen_variant_CompileOutput output, struct zen_slice_u8 source, struct zen_slice_u8 cst,
    struct zen_slice_u8 interface_source, struct zen_slice_u8 interface_cst,
    struct zen_slice_u8 header_source, struct zen_slice_u8 header_cst);
struct zen_record_CompileRequest { bool field_header, field_executable, field_bindings; size_t field_descriptor, field_inspection; bool field_separate_mac; };
struct zen_res_record_CompileError zen_compile_with_allocator(
    struct zen_record_SystemAllocator mem, size_t fd, struct zen_variant_CompileOutput output, struct zen_record_BuildOptions build, struct zen_record_CompileRequest request, struct zen_slice_u8 path,
    struct zen_slice_u8 source, struct zen_slice_u8 cst, struct zen_slice_u8 interface_source,
    struct zen_slice_u8 interface_cst, struct zen_slice_u8 header_source, struct zen_slice_u8 header_cst);
// Owned by Zen. The file driver holds this tree across interface discovery.
struct zen_record_ModuleRange { size_t field_base, field_length; };
struct zen_record_ImportedRange {
    struct zen_record_ModuleRange field_tree;
    struct zen_record_Span field_text;
    size_t field_validate;
};
struct zen_record_ModuleRanges { struct zen_record_ModuleRange field_local, field_header, field_interface; };
struct zen_record_PreparedModule {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator field_entries, field_bodies;
    struct zen_record_ModuleRanges field_ranges;
    bool field_valid;
};

struct zen_record_RecordCount { size_t field_value; };
struct zen_record_generic_7_Records_r5_Entry {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator field_storage;
    struct zen_record_RecordCount field_count;
};
struct zen_record_generic_7_Records_r9_BodyEntry {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator field_storage;
    struct zen_record_RecordCount field_count;
};
struct zen_record_AstBuilder {
    struct zen_record_generic_7_Records_r5_Entry field_entries;
    struct zen_record_generic_7_Records_r9_BodyEntry field_bodies;
    struct zen_record_SystemAllocator field_mem;
    struct zen_record_generic_6_DynVec_r15_SystemAllocator field_selections;
    struct zen_variant_TargetOs field_os;
};
struct zen_record_ImportedAst {
    struct zen_slice_u8 field_text, field_entries, field_bodies, field_ranges, field_selections;
};

struct zen_record_AstBuilder zen_ast_builder(struct zen_record_SystemAllocator mem, struct zen_variant_TargetOs os);
void zen_release_ast_builder(struct zen_record_AstBuilder arena);
struct zen_record_ModuleRange zen_append_interface_ast(struct zen_record_AstBuilder *arena,
    struct zen_slice_u8 text, struct zen_slice_u8 rows);
bool zen_cache_selections(struct zen_record_AstBuilder *arena, struct zen_record_ModuleRange range,
    struct zen_slice_u8 entries, struct zen_slice_u8 text);

struct zen_slice_u8 zen_diagnostic_message(struct zen_variant_DiagnosticCode code);

#ifdef __cplusplus
}
#endif

#endif
