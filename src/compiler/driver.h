#ifndef ZEN_COMPILER_DRIVER_H
#define ZEN_COMPILER_DRIVER_H

// Shared layouts for the native storage behind Zen file and batch jobs.
#include "main.h"
#include "zen_host_parse.h"

#include <stdio.h>
#include <sys/types.h>

bool zen_cli_prepare_writes(void);
void zen_cli_phase(struct zen_slice_u8 name);

struct file_identity {
    size_t device;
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
    bool extract_header, web_executable;
    FILE *bindings;
    const char *inspect;
    struct package_sources *package;
    struct zen_slice_u8 preamble;
    struct output_file destination;
    const char *input;
    const char *header;
    const char *directory;
    const char *source_root;
    struct parse_cache *cache;
};

struct module_input {
    struct parsed_source source, header, catalog;
    char *adjacent;
};

bool zen_same_file(struct file_identity first, struct file_identity second);
void zen_release_source(struct parsed_source parsed);

#endif
