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
struct zen_result_8_Artifact_CompileError {
    bool present;
    union {
        struct zen_record_Artifact ok;
        struct zen_record_CompileError error;
    } value;
};
void zen_artifact_release(struct zen_record_Artifact artifact);
struct zen_res_record_CompileError zen_artifact_flush(struct zen_record_Artifact artifact, size_t fd);

struct zen_slice_u8 zen_backend_inventory(void);
bool zen_link_mac(size_t fd, struct zen_slice_u8 inputs);

struct zen_variant_CompileOutput {
    uint32_t tag;
};

struct zen_variant_CompileOutput zen_default_output(void);
struct zen_variant_CompileOutput zen_mac_object_output(void);

struct zen_variant_Optimization { uint32_t tag; };
struct zen_variant_TargetOs { uint32_t tag; };
struct zen_record_BuildOptions {
    struct zen_variant_Optimization field_optimization;
    struct zen_variant_TargetOs field_target_os;
    bool field_debug;
};
struct zen_record_BuildOptions zen_compiler_build(void);
struct zen_res_record_BuildOptions { bool present; struct zen_record_BuildOptions value; };
struct zen_res_record_BuildOptions zen_resolve_target(struct zen_variant_CompileOutput output, struct zen_record_BuildOptions options);

struct zen_record_CompilerArgs {
    size_t field_next, field_input, field_destination, field_header, field_directory;
    struct zen_variant_CompileOutput field_output;
    bool field_extract_header;
    struct zen_record_BuildOptions field_build;
};

struct zen_res_record_CompilerArgs {
    bool present;
    struct zen_record_CompilerArgs value;
};

struct zen_res_record_CompilerArgs zen_parse_argument(struct zen_record_CompilerArgs args,
    struct zen_slice_u8 token, struct zen_slice_u8 value, size_t argc);

struct zen_record_Span {
    size_t field_begin;
    size_t field_end;
};

struct zen_record_CatalogRow {
    uint8_t field_kind;
    uint8_t field_field;
    size_t field_parent;
    struct zen_record_Span field_source;
};

struct zen_record_CatalogRow zen_catalog_row(struct zen_slice_u8 rows, size_t offset, size_t base,
                                             struct zen_record_Span name);
struct zen_record_Span zen_interface_name(struct zen_slice_u8 path);
size_t zen_source_stem(struct zen_slice_u8 path);
struct zen_slice_u8 zen_header_suffix(void);

struct zen_res_record_Span {
    bool present;
    struct zen_record_Span value;
};

enum { ZEN_IMPORT_DECLARED, ZEN_IMPORT_LOCAL, ZEN_IMPORT_REMOTE, ZEN_IMPORT_ROOT, ZEN_IMPORT_STD };

struct zen_record_SourceImport {
    struct zen_record_Span field_module;
    size_t field_next;
    bool field_sibling, field_invalid;
    size_t field_scope, field_first;
    struct zen_record_Span field_declaration;
};

struct zen_res_record_SourceImport {
    bool present;
    struct zen_record_SourceImport value;
};

struct zen_res_record_SourceImport zen_next_source_import(struct zen_slice_u8 text, struct zen_slice_u8 cst, size_t start, struct zen_variant_TargetOs os);

struct zen_record_PackageName {
    struct zen_record_Span field_name;
    size_t field_next;
};
struct zen_res_record_PackageName {
    bool present;
    struct zen_record_PackageName value;
};
struct zen_res_record_PackageName zen_next_package_name(struct zen_slice_u8 rows, size_t start, bool selections);

struct zen_res_record_CompileError zen_compile_module_with_headers(
    size_t fd, struct zen_variant_CompileOutput output, struct zen_slice_u8 source, struct zen_slice_u8 cst,
    struct zen_slice_u8 interface_source, struct zen_slice_u8 interface_cst,
    struct zen_slice_u8 header_source, struct zen_slice_u8 header_cst);
struct zen_res_record_CompileError zen_compile_with_allocator(
    struct zen_record_SystemAllocator mem, size_t fd, struct zen_variant_CompileOutput output, struct zen_record_BuildOptions build, bool extract_header, struct zen_slice_u8 path,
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

bool zen_valid_module_inputs(struct zen_slice_u8 local, struct zen_slice_u8 header, struct zen_slice_u8 interface);
struct zen_record_PreparedModule zen_prepare_module(struct zen_record_SystemAllocator mem, struct zen_variant_TargetOs os,
    struct zen_slice_u8 source, struct zen_slice_u8 rows, struct zen_slice_u8 header, struct zen_slice_u8 header_rows,
    struct zen_slice_u8 interface, struct zen_slice_u8 interface_rows);
void zen_release_prepared(struct zen_record_PreparedModule tree);
struct zen_result_8_Artifact_CompileError zen_render_header(struct zen_record_SystemAllocator mem,
    const struct zen_record_PreparedModule *input, struct zen_slice_u8 source, struct zen_slice_u8 header);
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
struct zen_result_8_Artifact_CompileError zen_render_prepared(struct zen_record_SystemAllocator mem,
    struct zen_variant_CompileOutput output, struct zen_record_BuildOptions build, bool extract_header, struct zen_slice_u8 path, const struct zen_record_PreparedModule *input, struct zen_slice_u8 source,
    struct zen_slice_u8 header, struct zen_record_ImportedAst imports);

struct zen_record_RegistryFiles {
    struct zen_record_Artifact field_types, field_dispatch;
};
struct zen_result_13_RegistryFiles_CompileError {
    bool present;
    union {
        struct zen_record_RegistryFiles ok;
        struct zen_record_CompileError error;
    } value;
};
struct zen_result_13_RegistryFiles_CompileError zen_render_registry(struct zen_variant_TargetOs os, struct zen_slice_u8 source,
    struct zen_slice_u8 rows, struct zen_record_ImportedAst imports);
struct zen_slice_u8 zen_diagnostic_message(struct zen_variant_DiagnosticCode code);

#ifdef __cplusplus
}
#endif

#endif
