#ifndef ZEN_COMPILER_DRIVER_H
#define ZEN_COMPILER_DRIVER_H

// Shared file, snapshot and catalog operations used by the C drivers.
#include "main.h"
#include "zen_host_parse.h"

#include <stdio.h>
#include <sys/types.h>

struct file_identity {
    dev_t device;
    ino_t inode;
    bool known;
    const void *memory;
};

struct output_file {
    const char *path;
    char *temporary_path;
    bool fresh;
    bool published;
    struct file_identity identity;
};

struct parsed_source {
    struct zen_record_SystemAllocator mem;
    struct zen_record_SourceBuffer buffer;
    uint8_t *snapshot;
    size_t snapshot_length;
    struct file_identity identity;
    bool borrowed;
    struct interface_entry *interfaces;
};

// A batch owns immutable interface snapshots. Each module still gets a fresh
// import graph, catalog, diagnostics and output transaction.
struct cached_interface {
    struct parsed_source source;
    struct cached_interface *next;
    bool prefetched;
};

// A memory build binds each logical import path to one immutable snapshot.
// Authored headers borrow the file cache. Generated headers own their bytes.
struct memory_interface {
    char *path;
    struct parsed_source source;
};

struct parse_cache {
    struct interface_pool *pool;
    struct cached_interface *first;
    size_t parsed, reused;
    const struct output_file *staged;
    struct memory_interface *memory;
    size_t staged_count;
};

struct compiler_options {
    struct zen_variant_CompileOutput output;
    struct zen_record_BuildOptions build;
    bool extract_header;
    struct package_sources *package;
    struct zen_slice_u8 preamble;
    struct output_file destination;
    const char *input;
    const char *header;
    const char *directory;
    struct parse_cache *cache;
};

struct module_input {
    struct parsed_source source, header, catalog;
    char *adjacent;
};

enum input_mode { MODULE, DEFERRED_MODULE, STANDALONE_SOURCE, GENERATED_MODULE };

bool same_file(struct file_identity first, struct file_identity second);
bool prepare_output(struct output_file *file, bool fresh);
int open_output(struct output_file *output);
bool close_output(const struct output_file *file, int fd);
bool publish_output(struct output_file *file);
void discard_output(struct output_file file, bool rollback);

struct file_identity identify_file(FILE *input);
bool init_source(struct parsed_source *source);
bool read_source(FILE *input, struct zen_record_SourceBuffer *text);
void release_source(struct parsed_source parsed);
struct zen_slice_u8 vector_bytes(const struct zen_record_generic_6_DynVec_r15_SystemAllocator *bytes);
struct zen_slice_u8 text_of(const struct parsed_source *source);
struct zen_slice_u8 snapshot_of(const struct parsed_source *source);
struct zen_cst_result snapshot_source(const struct parsed_source *input);
bool accept_snapshot(struct parsed_source *parsed, const char *path, struct zen_cst_result snapshot);

struct zen_slice_u8 argument(const char *value);
struct zen_slice_u8 interface_name(const char *path);
char *module_path(const char *directory, struct zen_slice_u8 name);
void write_le(uint8_t *bytes, size_t width, uint32_t value);

bool emit_loaded(struct compiler_options options, const struct module_input *input);
int compile_one(struct compiler_options options);
bool load_input(struct compiler_options *options, struct module_input *input, const char *source_path,
                enum input_mode mode);
bool load_catalog(struct compiler_options *options, struct module_input *input);
void release_input(struct module_input input);
struct zen_record_ImportedAst imported_ast(const struct parse_cache *cache, const struct parsed_source *catalog);
void report_compile_error(const struct compiler_options *options, const struct parsed_source *catalog,
                          struct zen_record_CompileError error);

#ifdef ZEN_PROFILE_BUILD
void build_phase(const char *name);
#else
#define build_phase(name) ((void)0)
#endif

#endif
