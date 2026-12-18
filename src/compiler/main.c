#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif

#include "batch_driver.h"
#include "mac_link_driver.h"
#include "package_driver.h"
#include "import_c.h"
#include "package_sources.h"
#include "zen_std.h"
#include "zen_host_file.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#ifdef ZEN_PROFILE_BUILD
#include <time.h>
#endif

static const char flag_build[] = "build";
static const char flag_test[] = "test";
static const char flag_import_c[] = "import-c";
static const char flag_link_mac[] = "--link-mac";
static const char flag_short_help[] = "-h";
static const char flag_help[] = "--help";
static const char flag_build_mac[] = "--build-mac";
static const char flag_batch_headers[] = "--batch-with-headers";
static const char flag_batch[] = "--batch";
static const char flag_list_backends[] = "--list-backends";
static const char flag_output[] = "-o";
static const char flag_jobs[] = "--jobs=";
static const char flag_emit[] = "--emit=";
static const char flag_objects[] = "--objects";
static const char flag_wait_for_objects[] = "--wait-for-objects";
static const char flag_registry[] = "--registry";
static const char flag_memory[] = "--memory";
static const char flag_separator[] = "--";

static const char empty_string[] = "";
static const char read_binary[] = "rb";
static const char output_template[] = ".zen-output.XXXXXX";
static const char standard_input_name[] = "source";
static const char interface_catalog_name[] = "interface catalog";

static const char error_inspect_output[] = "zen-compiler: could not inspect output %s: %s\n";
static const char error_output_type[] = "zen-compiler: output is not a regular file: %s\n";
static const char error_allocate_output_path[] =
    "zen-compiler: could not allocate a temporary output path for %s\n";
static const char error_open_output[] = "zen-compiler: could not open output %s: %s\n";
static const char error_close_output[] = "zen-compiler: could not close output %s: %s\n";
static const char error_publish_output[] = "zen-compiler: could not publish output %s: %s\n";
static const char error_overwrite_source[] = "zen-compiler: output would overwrite the source: %s\n";
static const char error_existing_output[] = "zen-compiler: batch output already exists: %s\n";

static const char error_allocate_snapshot[] = "zen-compiler: could not allocate a CST snapshot\n";
static const char error_read_source[] = "zen-compiler: could not read %s\n";
static const char error_invalid_syntax[] = "%s:%" PRIu32 "-%" PRIu32 ": invalid Zen syntax\n";
static const char error_snapshot_capacity[] = "%s: CST snapshot exceeds compiler capacity\n";
static const char error_parse_source[] = "zen-compiler: could not parse %s into a CST snapshot\n";
static const char error_open_source[] = "zen-compiler: could not open %s\n";

static const char error_cache_interface[] = "zen-compiler: could not cache interface\n";
static const char error_allocate_catalog[] = "zen-compiler: could not allocate the interface CST catalog\n";
static const char error_package_import[] = "@pkg.local selections and @pkg.remote imports require a build target";
static const char error_std_import[] = "@pkg.std requires a build target or --interfaces and a standard library (set ZEN_STD)";
static const char error_module_collision[] = "different modules share one interface name";
static const char error_std_dependency[] = "standard library interfaces can only import @pkg.std modules";
static const char error_self_import[] = "module cannot import itself";
static const char error_cyclic_import[] = "cyclic interface import through";
static const char error_interface_pending[] = "interface is not ready";
static const char error_open_interface[] = "could not open interface";
static const char error_add_interface[] = "zen-compiler: could not add %s to the interface catalog\n";
static const char error_module_selection[] =
    "invalid target.os match, builtin import or compile-time module selection";
static const char source_suffix[] = ".z";
static const char error_open_sibling[] = "could not open sibling source";
static const char error_paired_sibling[] = "paired sibling modules require --interfaces";
static const char error_nested_sibling[] = "imported bootstrap source modules cannot have their own imports";
static const char error_sibling_import[] = "bootstrap imports require a sibling module name";
static const char error_allocate_interface_path[] = "zen-compiler: could not allocate an interface path\n";
static const char error_allocate_interface[] = "zen-compiler: could not allocate an interface entry\n";
static const char error_allocate_adjacent_header[] =
    "zen-compiler: could not allocate an adjacent header path\n";
static const char error_expected_header[] = "zen-compiler: expected a .zh interface path\n";
static const char error_mac_target[] = "Mac output requires macOS\n";

static const char import_diagnostic[] = "%s:%zu-%zu: %s";
static const char import_target_suffix[] = " %s";
static const char diagnostic_path[] = "%s:";
static const char diagnostic_span[] = "%zu-%zu: %.*s\n";
static const char interface_ast_stats[] = "interface ASTs: %zu built, %zu reused\n";
static const char interface_parse_stats[] = "interfaces: %zu parsed, %zu reused\n";
static const char backend_heading[] = "\nOutput selector and --emit target (default c)\n";

#ifdef ZEN_PROFILE_BUILD
static const char phase_format[] = "zen-phase %s %llu\n";
static const char phase_main[] = "main";
static const char phase_inventory[] = "inventory";
static const char phase_publish[] = "publish";
#endif

static const char usage[] =
    "usage: zen-compiler [-O0|-O1|-O2] [--target-os=macos|linux|web|windows] [--emit=target|zh] [input.z] [-o output] [--header own.zh]\n"
    "                    [--interfaces directory]\n"
    "       -g includes source lines in mac-object and --build-mac programs.\n"
    "       -O0 skips folding and register allocation, -O1 is the default, -O2 adds ARM64 optimizations.\n"
    "       All levels check overflow. Batch and --build-mac commands also accept these flags.\n"
    "       zen-compiler build|test [directory|build.z|Package.z] [--target os_arch] [--pkg=name]\n"
    "                    [-o directory] [-- CFLAGS [-- LDFLAGS [-- CXXFLAGS]]]\n"
    "       zen-compiler import-c <header> <symbol>... -o <module.z> [--pkg=name] [-- CFLAGS...]\n"
    "       zen-compiler --list-backends\n"
    "       zen-compiler --link-mac -o executable module.o ...\n"
    "       zen-compiler --build-mac [--jobs=N] [--registry imports.z outputs.zh registry.z]\n"
    "                    --interfaces directory -o new-program [--wait-for-objects] [--objects host.o ...]\n"
    "                    -- input.z new.zh|- ...\n"
    "       add --memory after --jobs to keep interfaces and registry private, with -- input.z ...\n"
    "       omit input.z to read stdin\n"
    "       zen-compiler --batch [--emit=...] [--interfaces directory] -- input.z new-output ...\n"
    "       zen-compiler --batch-with-headers [--jobs=N] [--registry imports.z outputs.zh registry.z]\n"
    "                    [--emit=...] --interfaces directory -- input.z new-output new.zh|- ...\n";

// The snapshot pointer identifies immutable bytes in this batch. Include
// the logical name because aliases need distinct boundaries in source text.
struct shared_header {
    struct shared_header *next;
    const uint8_t *snapshot;
    struct zen_record_Span name;
    struct zen_record_ModuleRange tree;
    struct zen_record_Span text;
};

struct interface_pool {
    struct parsed_source source;
    struct zen_record_AstBuilder arena;
    struct shared_header *headers;
    size_t built, reused;
};

bool same_file(struct file_identity first, struct file_identity second) {
    if (first.memory) return first.memory == second.memory;
    return first.known && second.known && first.device == second.device && first.inode == second.inode;
}

static bool check_destination(struct output_file *output) {
    if (!output->path) return true;
    struct stat info;
    if (stat(output->path, &info) != 0) {
        if (errno == ENOENT) return true;
        fprintf(stderr, error_inspect_output, output->path, strerror(errno));
        return false;
    }
    if (!S_ISREG(info.st_mode)) {
        fprintf(stderr, error_output_type, output->path);
        return false;
    }
    output->identity = (struct file_identity){info.st_dev, info.st_ino, true, NULL};
    return true;
}

int open_output(struct output_file *output) {
    if (!output->path) return STDOUT_FILENO;
    const char *slash = strrchr(output->path, '/');
    const size_t directory_length = slash ? (size_t)(slash + 1 - output->path) : 0;
    char *temporary = directory_length <= SIZE_MAX - sizeof(output_template) ? malloc(directory_length + sizeof(output_template)) : NULL;
    if (!temporary) {
        fprintf(stderr, error_allocate_output_path, output->path);
        return -1;
    }
    memcpy(temporary, output->path, directory_length);
    memcpy(temporary + directory_length, output_template, sizeof(output_template));
    const int fd = mkstemp(temporary);
    if (fd < 0) {
        fprintf(stderr, error_open_output, output->path, strerror(errno));
        free(temporary);
        return -1;
    }
    output->temporary_path = temporary;
    return fd;
}

bool close_output(const struct output_file *file, int fd) {
    if (!file->temporary_path || !close(fd)) return true;
    fprintf(stderr, error_close_output, file->path, strerror(errno));
    return false;
}

// Both operations refuse to replace an existing path, including aliases.
static bool publish_new(struct output_file *file) {
#ifdef __APPLE__
    if (!renamex_np(file->temporary_path, file->path, RENAME_EXCL)) {
        free(file->temporary_path);
        file->temporary_path = NULL;
        return true;
    }
    if (errno != ENOTSUP && errno != EINVAL) return false;
#endif
    return !link(file->temporary_path, file->path);
}

bool publish_output(struct output_file *file) {
    if (!file->temporary_path) return true;
    file->published = file->fresh ? publish_new(file) : !rename(file->temporary_path, file->path);
    if (!file->published) fprintf(stderr, error_publish_output, file->path, strerror(errno));
    return file->published;
}

void discard_output(struct output_file file, bool rollback) {
    if (file.fresh && file.published && rollback) unlink(file.path);
    if (!file.temporary_path) return;
    if (file.fresh || !file.published) unlink(file.temporary_path);
    free(file.temporary_path);
}

static bool finish_output(struct output_file output, int fd, bool compiled) {
    const bool ok = close_output(&output, fd) && compiled && publish_output(&output);
    discard_output(output, false);
    return ok;
}

static bool init_buffer(struct parsed_source *source, size_t snapshot_bytes) {
    const struct zen_res_record_SourceBuffer storage = zen_source_buffer(source->mem, snapshot_bytes);
    if (!storage.present) return false;
    source->buffer = storage.value;
    source->snapshot = source->buffer.field_snapshot.field_storage.field_address;
    return true;
}

bool init_source(struct parsed_source *source) {
    return init_buffer(source, ZEN_CST_MAX_BYTES);
}

// Borrow only until the next extend or release.
struct zen_slice_u8 vector_bytes(const struct zen_record_generic_6_DynVec_r15_SystemAllocator *bytes) {
    return (struct zen_slice_u8){bytes->field_block.field_storage.field_address, bytes->field_len};
}

struct zen_slice_u8 text_of(const struct parsed_source *source) {
    return vector_bytes(&source->buffer.field_bytes);
}

struct zen_record_ImportedAst imported_ast(const struct parse_cache *cache, const struct parsed_source *catalog) {
    const struct interface_pool *pool = cache->pool;
    return (struct zen_record_ImportedAst){text_of(&pool->source), vector_bytes(&pool->arena.field_entries.field_storage),
        vector_bytes(&pool->arena.field_bodies.field_storage), text_of(catalog), vector_bytes(&pool->arena.field_selections)};
}

bool read_source(FILE *input, struct zen_record_SourceBuffer *text) {
    enum { SOURCE_CHUNK_BYTES = 4096 };
    uint8_t chunk[SOURCE_CHUNK_BYTES];
    const int fd = fileno(input);
    for (;;) {
        const size_t result = zen_host_read_chunk(fd, chunk, sizeof(chunk));
        if (result <= ZEN_READ_EOF) return result == ZEN_READ_EOF;
        if (!zen_source_buffer_extend(text, (struct zen_slice_u8){chunk, result - ZEN_READ_BIAS})) return false;
    }
}

static bool load_bytes(FILE *input, const char *path, struct parsed_source *parsed) {
    if (!init_source(parsed)) {
        fputs(error_allocate_snapshot, stderr);
        return false;
    }
    if (!read_source(input, &parsed->buffer)) {
        fprintf(stderr, error_read_source, path);
        return false;
    }
    return true;
}

struct zen_cst_result snapshot_source(const struct parsed_source *input) {
    const struct zen_slice_u8 text = text_of(input);
    return zen_host_snapshot_cst_checked(text.bytes, text.len, text.len, input->snapshot, ZEN_CST_MAX_BYTES);
}

bool accept_snapshot(struct parsed_source *parsed, const char *path, struct zen_cst_result snapshot) {
    switch (snapshot.status) {
    case ZEN_CST_COPIED:
        parsed->snapshot_length = snapshot.byte_count;
        return true;
    case ZEN_CST_INVALID_SYNTAX:
        fprintf(stderr, error_invalid_syntax, path, snapshot.error_begin, snapshot.error_end);
        break;
    case ZEN_CST_CAPACITY_EXCEEDED:
        fprintf(stderr, error_snapshot_capacity, path);
        break;
    case ZEN_CST_FAILED:
        fprintf(stderr, error_parse_source, path);
        break;
    }
    return false;
}

static bool borrow_interface(struct parse_cache *cache, struct parsed_source *parsed) {
    if (!cache || !parsed->identity.known) return false;
    for (struct cached_interface *item = cache->first; item; item = item->next) {
        if (!same_file(parsed->identity, item->source.identity)) continue;
        *parsed = item->source;
        parsed->borrowed = true;
        // Count a speculative snapshot only when its first caller consumes it.
        if (item->prefetched) ++cache->parsed;
        else ++cache->reused;
        item->prefetched = false;
        return true;
    }
    return false;
}

static bool parse_source(FILE *input, const char *path, const struct output_file *output,
                         struct parsed_source *parsed, struct parse_cache *cache) {
    if (same_file(output->identity, parsed->identity)) {
        fprintf(stderr, error_overwrite_source, output->path);
        return false;
    }
    if (borrow_interface(cache, parsed)) return true;
    if (!load_bytes(input, path, parsed) || !accept_snapshot(parsed, path, snapshot_source(parsed))) return false;
    if (!cache) return true;
    struct cached_interface *item = malloc(sizeof(*item));
    if (!item) {
        fputs(error_cache_interface, stderr);
        return false;
    }
    *item = (struct cached_interface){*parsed, cache->first, false};
    cache->first = item;
    parsed->borrowed = true;
    ++cache->parsed;
    return true;
}

struct file_identity identify_file(FILE *input) {
    struct stat info;
    if (fstat(fileno(input), &info) == 0 && S_ISREG(info.st_mode)) {
        return (struct file_identity){info.st_dev, info.st_ino, true, NULL};
    }
    return (struct file_identity){0};
}

static void free_entries(struct interface_entry *entries);

void release_source(struct parsed_source parsed) {
    if (!parsed.borrowed) free_entries(parsed.interfaces);
    if (!parsed.borrowed && (parsed.snapshot || parsed.buffer.field_bytes.field_block.field_storage.field_address))
        zen_source_buffer_release(parsed.buffer);
}

struct zen_slice_u8 argument(const char *value) {
    return (struct zen_slice_u8){(const uint8_t *)value, value ? strlen(value) : 0};
}

struct zen_slice_u8 interface_name(const char *path) {
    const struct zen_record_Span name = zen_interface_name(argument(path));
    return (struct zen_slice_u8){(const uint8_t *)path + name.field_begin, name.field_end - name.field_begin};
}

static bool read_path(const char *path, const struct output_file *output, struct parsed_source *parsed,
                      struct parse_cache *cache, bool defer_snapshot) {
    FILE *input = fopen(path, read_binary);
    if (!input) {
        fprintf(stderr, error_open_source, path);
        return false;
    }
    parsed->identity = identify_file(input);
    const bool ok = defer_snapshot ? load_bytes(input, path, parsed) : parse_source(input, path, output, parsed, cache);
    fclose(input);
    return ok;
}

static char *named_path(const char *directory, size_t length, struct zen_slice_u8 name, struct zen_slice_u8 suffix) {
    const bool slash = length && directory[length - 1] != '/';
    if (length > SIZE_MAX - slash - suffix.len - 1 ||
        name.len > SIZE_MAX - length - slash - suffix.len - 1) return NULL;
    const size_t start = length + slash;
    const size_t end = start + name.len;
    char *path = malloc(end + suffix.len + 1);
    if (!path) return NULL;
    memcpy(path, directory, length);
    if (slash) path[length] = '/';
    memcpy(path + start, name.bytes, name.len);
    memcpy(path + end, suffix.bytes, suffix.len);
    path[end + suffix.len] = 0;
    return path;
}

char *module_path(const char *directory, struct zen_slice_u8 name) {
    return named_path(directory, strlen(directory), name, zen_header_suffix());
}

static char *import_path(const char *directory, const char *input, struct zen_slice_u8 name) {
    if (directory) return module_path(directory, name);
    const char *slash = strrchr(input, '/');
    return named_path(input, slash ? (size_t)(slash + 1 - input) : 0, name, argument(source_suffix));
}

static bool adjacent_header(const char *input, char **header) {
    const struct zen_slice_u8 source = argument(input);
    const size_t stem = zen_source_stem(source);
    if (stem == source.len) return true;
    char *path = module_path(empty_string, (struct zen_slice_u8){source.bytes, stem});
    if (!path) return false;
    struct stat file;
    if (stat(path, &file) == 0 && S_ISREG(file.st_mode)) *header = path;
    else free(path);
    return true;
}

void write_le(uint8_t *bytes, size_t width, uint32_t value) {
    for (size_t i = 0; i < width; ++i) bytes[i] = (uint8_t)(value >> (i * 8));
}

enum interface_state { INTERFACE_LOADING, INTERFACE_LOADED };

struct interface_entry {
    struct interface_entry *next;
    char *path;
    struct file_identity identity;
    enum interface_state state;
    struct zen_slice_u8 rows, name;
    struct zen_record_Span module;
    size_t base, source_end;
};

static void write_interface_rows(const struct parsed_source *catalog, const struct interface_entry *entry) {
    const struct zen_slice_u8 rows = entry->rows;
    for (size_t offset = 0; offset < rows.len; offset += ZEN_CST_ROW_BYTES) {
        const struct zen_record_CatalogRow item = zen_catalog_row(rows, offset, entry->base, entry->module);
        uint8_t *row = catalog->snapshot + entry->base + offset;
        // The old module root becomes a leaf marker. Other subtrees keep their sizes.
        if (offset == 0) write_le(row + ZEN_CST_DESCENDANTS_OFFSET, sizeof(uint16_t), 0);
        else memcpy(row + ZEN_CST_DESCENDANTS_OFFSET, rows.bytes + offset + ZEN_CST_DESCENDANTS_OFFSET, sizeof(uint16_t));
        row[0] = item.field_kind;
        row[ZEN_CST_FIELD_OFFSET] = item.field_field;
        write_le(row + ZEN_CST_PARENT_OFFSET, sizeof(uint16_t), item.field_parent);
        write_le(row + ZEN_CST_BEGIN_OFFSET, sizeof(uint32_t), item.field_source.field_begin);
        write_le(row + ZEN_CST_END_OFFSET, sizeof(uint32_t), item.field_source.field_end);
    }
}

static bool append_interface(struct parsed_source *catalog, struct interface_entry *entry,
                             const struct parsed_source *file, bool standalone) {
    const struct zen_slice_u8 name = entry->name;
    const size_t start = text_of(catalog).len;
    if (!zen_source_buffer_extend(&catalog->buffer, name) ||
        !zen_source_buffer_extend(&catalog->buffer, text_of(file))) return false;
    entry->module = (struct zen_record_Span){start, start + name.len};
    entry->rows = (struct zen_slice_u8){file->snapshot, file->snapshot_length};
    entry->base = catalog->snapshot_length;
    write_interface_rows(catalog, entry);
    if (standalone) {
        catalog->snapshot_length += file->snapshot_length;
        write_le(catalog->snapshot + ZEN_CST_DESCENDANTS_OFFSET, sizeof(uint16_t),
                 catalog->snapshot_length / ZEN_CST_ROW_BYTES - 1);
        write_le(catalog->snapshot + ZEN_CST_END_OFFSET, sizeof(uint32_t), text_of(catalog).len);
    }
    return true;
}

// The job that introduces a header checks its imports. Workers can run in
// any order because no outputs are published until every job succeeds.
static bool select_header(struct parsed_source *catalog, const struct shared_header *header, bool validate) {
    const struct zen_record_ImportedRange range = {header->tree, header->text, validate};
    return zen_source_buffer_extend(&catalog->buffer,
        (struct zen_slice_u8){(const uint8_t *)&range, sizeof range});
}

// The pool owns the concatenated text and ASTs. Reuse one scratch snapshot
// to translate spans for a new header. Consumers store only ordered ranges.
static bool share_interface(struct interface_pool *pool, struct parsed_source *catalog,
                            struct interface_entry *entry, const struct parsed_source *file) {
    const struct zen_slice_u8 name = entry->name;
    for (struct shared_header *item = pool->headers; item; item = item->next) {
        if (item->snapshot != file->snapshot || item->name.field_end - item->name.field_begin != name.len) continue;
        if (memcmp(text_of(&pool->source).bytes + item->name.field_begin, name.bytes, name.len)) continue;
        entry->module = item->name;
        ++pool->reused;
        return select_header(catalog, item, false);
    }
    if (!pool->source.snapshot && !init_source(&pool->source)) return false;
    if (!append_interface(&pool->source, entry, file, false)) return false;
    const struct zen_slice_u8 rows = {pool->source.snapshot, file->snapshot_length};
    const struct zen_record_ModuleRange range = zen_append_interface_ast(&pool->arena, text_of(&pool->source), rows);
    if (!range.field_length || !zen_cache_selections(&pool->arena, range,
            vector_bytes(&pool->arena.field_entries.field_storage), text_of(&pool->source))) return false;
    struct shared_header *item = malloc(sizeof(*item));
    if (!item) return false;
    const struct zen_record_Span text = {entry->module.field_begin, text_of(&pool->source).len};
    *item = (struct shared_header){pool->headers, file->snapshot, entry->module, range, text};
    pool->headers = item;
    ++pool->built;
    return select_header(catalog, item, true);
}

static void release_interfaces(struct interface_pool *pool) {
    while (pool->headers) {
        struct shared_header *item = pool->headers;
        pool->headers = item->next;
        free(item);
    }
    zen_release_ast_builder(pool->arena);
    release_source(pool->source);
}

static bool start_interface_catalog(struct parsed_source *catalog) {
    if (!init_source(catalog)) {
        fputs(error_allocate_catalog, stderr);
        return false;
    }
    catalog->snapshot_length = ZEN_CST_ROW_BYTES;
    memset(catalog->snapshot, 0, ZEN_CST_ROW_BYTES);
    return true;
}

struct interface_loader {
    struct parsed_source *catalog;
    const char *directory;
    const struct output_file *output;
    struct file_identity own_header;
    struct interface_entry *entries;
    size_t reserved_cst_bytes;
    struct parse_cache *cache;
    struct interface_pool *pool;
    struct zen_variant_TargetOs os;
    const char *input;
    struct file_identity own_source;
    struct package_sources *package;
};

struct import_request {
    const char *path;
    struct file_identity identity;
    struct zen_record_Span span;
};

static bool import_failed(struct import_request request, const char *message, const char *target) {
    fprintf(stderr, import_diagnostic, request.path, request.span.field_begin, request.span.field_end, message);
    if (target) fprintf(stderr, import_target_suffix, target);
    fputc('\n', stderr);
    return false;
}

static bool discover_imports(struct interface_loader *loader, bool standard, const char *requester,
                             const struct parsed_source *source);

static bool self_import(const struct interface_loader *loader, struct import_request request, struct file_identity target) {
    return same_file(request.identity, target) || same_file(loader->own_header, target) || same_file(loader->own_source, target);
}

static bool check_interface_target(const struct interface_loader *loader, const struct interface_entry *entry,
                                   struct import_request request) {
    if (self_import(loader, request, entry->identity)) {
        return import_failed(request, error_self_import, NULL);
    }
    for (const struct interface_entry *ancestor = entry->next; ancestor; ancestor = ancestor->next) {
        if (ancestor->state == INTERFACE_LOADING && same_file(ancestor->identity, entry->identity)) {
            return import_failed(request, error_cyclic_import, entry->path);
        }
    }
    return true;
}

static bool read_interface(struct interface_loader *loader, struct interface_entry *entry,
                           struct import_request request, struct parsed_source *source) {
    if (loader->cache && loader->cache->memory) {
        for (size_t i = 0; i < loader->cache->staged_count; ++i) {
            const struct memory_interface *module = &loader->cache->memory[i];
            if (strcmp(module->path, entry->path)) continue;
            if (!module->source.snapshot)
                return import_failed(request, error_interface_pending, entry->path);
            *source = module->source;
            source->borrowed = true;
            entry->identity = source->identity;
            ++loader->cache->reused;
            return check_interface_target(loader, entry, request);
        }
    }
    // An unpublished interface shadows no existing path. Diagnostics retain
    // the requested path, while identity and parsed bytes come from the temp file.
    const char *path = entry->path;
    if (loader->cache && loader->cache->staged) {
        for (size_t i = 0; i < loader->cache->staged_count; ++i) {
            const struct output_file *file = &loader->cache->staged[i];
            if (file->temporary_path && !strcmp(file->path, path)) {
                path = file->temporary_path;
                break;
            }
        }
    }
    // Recheck file identity for each import, including symlinks. A batch
    // cache hit still needs the caller's own self-import and cycle checks.
    struct stat info;
    if (loader->cache && loader->cache->staged && stat(path, &info) == 0 && S_ISREG(info.st_mode)) {
        source->identity = (struct file_identity){info.st_dev, info.st_ino, true, NULL};
        if (!same_file(loader->output->identity, source->identity) && borrow_interface(loader->cache, source)) {
            entry->identity = source->identity;
            return check_interface_target(loader, entry, request);
        }
    }
    FILE *input = fopen(path, read_binary);
    if (!input) return import_failed(request, loader->directory ? error_open_interface : error_open_sibling, entry->path);
    entry->identity = identify_file(input);
    source->identity = entry->identity;
    const bool parsed = check_interface_target(loader, entry, request) &&
        parse_source(input, entry->path, loader->output, source, loader->cache);
    fclose(input);
    return parsed;
}

static bool load_interface(struct interface_loader *loader, struct interface_entry *entry,
                           struct import_request request, bool standard) {
    struct parsed_source source = {.mem = loader->catalog->mem};
    bool loaded = false;
    if (!read_interface(loader, entry, request, &source)) goto release;
    if (source.snapshot_length > ZEN_CST_MAX_BYTES - loader->reserved_cst_bytes) {
        fprintf(stderr, error_add_interface, entry->path);
        goto release;
    }
    // Count active ancestors too, since their rows will be appended after their dependencies.
    loader->reserved_cst_bytes += source.snapshot_length;
    if (loader->directory) {
        if (!discover_imports(loader, standard, entry->path, &source)) goto release;
    } else {
        if (zen_next_source_import(text_of(&source), snapshot_of(&source), ZEN_CST_ROW_BYTES, loader->os).present) {
            import_failed(request, error_nested_sibling, entry->path);
            goto release;
        }
        char *header = NULL;
        if (!adjacent_header(entry->path, &header) || header) {
            import_failed(request, error_paired_sibling, header);
            free(header);
            goto release;
        }
    }
    loaded = loader->pool ? share_interface(loader->pool, loader->catalog, entry, &source) :
        append_interface(loader->catalog, entry, &source, true);
    if (!loaded) fprintf(stderr, error_add_interface, entry->path);
    else {
        entry->source_end = entry->module.field_end + text_of(&source).len;
        entry->state = INTERFACE_LOADED;
    }

release:
    release_source(source);
    return loaded;
}

static bool discover_interface(struct interface_loader *loader, const char *requester,
                               const struct parsed_source *source, struct zen_record_SourceImport imported) {
    const struct zen_record_Span span = imported.field_module;
    const struct import_request request = {requester, source->identity, span};
    if (imported.field_invalid)
        return import_failed(request, error_module_selection, NULL);
    const bool standard = imported.field_scope == ZEN_IMPORT_STD;
    if (standard && (!loader->directory || !zen_std_root()))
        return import_failed(request, error_std_import, NULL);
    if (!standard && !loader->package && imported.field_scope != ZEN_IMPORT_LOCAL)
        return import_failed(request, error_package_import, NULL);
    if (!imported.field_sibling || span.field_end <= span.field_begin || text_of(source).len < span.field_end) {
        return import_failed(request, error_sibling_import, NULL);
    }
    const struct zen_slice_u8 name = {text_of(source).bytes + span.field_begin, span.field_end - span.field_begin};
    char *path = import_path(standard ? zen_std_root() : loader->directory, loader->input, name);
    if (!path) {
        fputs(error_allocate_interface_path, stderr);
        return false;
    }
    for (const struct interface_entry *entry = loader->entries; entry; entry = entry->next) {
        if (strcmp(entry->path, path) != 0) {
            const char *base = strrchr(entry->path, '/');
            const char *wanted = strrchr(path, '/');
            if (strcmp(base ? base + 1 : entry->path, wanted ? wanted + 1 : path)) continue;
            free(path);
            return import_failed(request, error_module_collision, entry->path);
        }
        free(path);
        if (self_import(loader, request, entry->identity)) return import_failed(request, error_self_import, NULL);
        if (entry->state == INTERFACE_LOADING) return import_failed(request, error_cyclic_import, entry->path);
        return true;
    }

    struct interface_entry *entry = malloc(sizeof(*entry));
    if (!entry) {
        fputs(error_allocate_interface, stderr);
        free(path);
        return false;
    }
    *entry = (struct interface_entry){.next = loader->entries, .path = path, .name = name, .state = INTERFACE_LOADING};
    loader->entries = entry;
    return load_interface(loader, entry, request, standard) &&
        (!standard || !loader->package || require_standard(loader->package, name));
}

static bool discover_imports(struct interface_loader *loader, bool standard, const char *requester,
                             const struct parsed_source *source) {
    const struct zen_slice_u8 cst = {source->snapshot, source->snapshot_length};
    size_t offset = ZEN_CST_ROW_BYTES;
    while (offset < cst.len) {
        const struct zen_res_record_SourceImport imported = zen_next_source_import(text_of(source), cst, offset, loader->os);
        if (!imported.present) return true;
        if (standard && imported.value.field_scope != ZEN_IMPORT_STD) {
            const struct import_request request = {requester, source->identity, imported.value.field_module};
            return import_failed(request, error_std_dependency, NULL);
        }
        if (!discover_interface(loader, requester, source, imported.value)) return false;
        offset = imported.value.field_next;
    }
    return true;
}

static void free_entries(struct interface_entry *entries) {
    while (entries) {
        struct interface_entry *entry = entries;
        entries = entry->next;
        free(entry->path);
        free(entry);
    }
}

static bool discover_catalog(const struct compiler_options *options, const struct parsed_source *source,
                             const struct parsed_source *header, struct parsed_source *catalog) {
    struct interface_pool *pool = options->cache ? options->cache->pool : NULL;
    if (!(pool ? init_buffer(catalog, 0) : start_interface_catalog(catalog))) return false;
    // Mark the root of a source catalog; its module boundaries still identify each sibling.
    if (!options->directory) catalog->snapshot[0] = ZEN_CST_INTERFACE_BOUNDARY;
    struct interface_loader loader = {catalog, options->directory, &options->destination, header->identity, NULL,
        ZEN_CST_ROW_BYTES, options->cache, pool, options->build.field_target_os, options->input, source->identity, options->package};
    const bool ok = discover_imports(&loader, false, options->input ? options->input : standard_input_name, source) &&
        discover_imports(&loader, false, options->header, header);
    catalog->interfaces = loader.entries;
    return ok;
}

// Keep the resolved origin alongside its span. A local, installed or
// shared interface can have the same basename in different compilations.
static const char *interface_error_path(const struct parsed_source *catalog, struct zen_record_Span *span) {
    for (const struct interface_entry *entry = catalog->interfaces; entry; entry = entry->next) {
        size_t start = entry->module.field_end;
        if (span->field_begin < start || span->field_end > entry->source_end) continue;
        span->field_begin -= start;
        span->field_end -= start;
        return entry->path;
    }
    return interface_catalog_name;
}

void report_compile_error(const struct compiler_options *options, const struct parsed_source *catalog,
                          struct zen_record_CompileError error) {
    struct zen_record_Span span = {error.field_begin, error.field_end};
    const char *path = options->input;
    switch (error.field_source.tag) {
    case ZEN_DIAGNOSTIC_HEADER:
        path = options->header;
        break;
    case ZEN_DIAGNOSTIC_INTERFACE:
        path = interface_error_path(catalog, &span);
        break;
    case ZEN_DIAGNOSTIC_INPUT:
        break;
    }
    if (path) fprintf(stderr, diagnostic_path, path);
    const struct zen_slice_u8 message = zen_diagnostic_message(error.field_code);
    fprintf(stderr, diagnostic_span, span.field_begin, span.field_end, (int)message.len, (const char *)message.bytes);
}

bool prepare_output(struct output_file *file, bool fresh) {
    file->fresh = fresh;
    if (!check_destination(file)) return false;
    if (!fresh || !file->identity.known) return true;
    fprintf(stderr, error_existing_output, file->path);
    return false;
}

void release_input(struct module_input input) {
    release_source(input.catalog);
    release_source(input.header);
    release_source(input.source);
    free(input.adjacent);
}

struct zen_slice_u8 snapshot_of(const struct parsed_source *source) {
    return (struct zen_slice_u8){source->snapshot, source->snapshot_length};
}

bool load_input(struct compiler_options *options, struct module_input *input, const char *source_path,
                enum input_mode mode) {
    if (!prepare_output(&options->destination, options->cache != NULL)) return false;
    if (mode != STANDALONE_SOURCE && !options->header && options->input) {
        if (!adjacent_header(options->input, &input->adjacent)) {
            fputs(error_allocate_adjacent_header, stderr);
            return false;
        }
        options->header = input->adjacent;
    }
    input->source.mem = input->header.mem = input->catalog.mem = zen_system_allocator();
    if (!options->input) input->source.identity = identify_file(stdin);
    if (mode != GENERATED_MODULE) {
        const bool ok = source_path ?
            read_path(source_path, &options->destination, &input->source, NULL, mode == DEFERRED_MODULE) :
            parse_source(stdin, standard_input_name, &options->destination, &input->source, NULL);
        if (!ok) return false;
    }
    return !options->header || read_path(options->header, &options->destination, &input->header, options->cache, false);
}

bool load_catalog(struct compiler_options *options, struct module_input *input) {
    if (!options->directory) {
        if (!options->input || options->cache) return true;
        const struct zen_variant_TargetOs os = options->build.field_target_os;
        if (!zen_next_source_import(text_of(&input->source), snapshot_of(&input->source), ZEN_CST_ROW_BYTES, os).present &&
            !zen_next_source_import(text_of(&input->header), snapshot_of(&input->header), ZEN_CST_ROW_BYTES, os).present) return true;
    }
    return discover_catalog(options, &input->source, &input->header, &input->catalog);
}

static struct zen_res_record_CompileError compile_input(const struct compiler_options *options,
                                                        const struct module_input *input, int fd) {
    return zen_compile_with_allocator(input->source.mem, fd, options->output, options->build, options->extract_header,
        argument(options->input ? options->input : standard_input_name),
        text_of(&input->source), snapshot_of(&input->source), text_of(&input->catalog), snapshot_of(&input->catalog),
        text_of(&input->header), snapshot_of(&input->header));
}

bool emit_loaded(struct compiler_options options, const struct module_input *input) {
    const int fd = open_output(&options.destination);
    if (fd < 0) return false;
    if (options.preamble.len && !zen_host_write_slice(fd, options.preamble.bytes, options.preamble.len)) {
        perror(options.destination.path);
        return finish_output(options.destination, fd, false);
    }
    const struct zen_res_record_CompileError error = compile_input(&options, input, fd);
    if (error.present) report_compile_error(&options, &input->catalog, error.value);
    return finish_output(options.destination, fd, !error.present);
}

int compile_one(struct compiler_options options) {
    struct module_input input = {0};
    const bool ok = load_input(&options, &input, options.input, MODULE) &&
        load_catalog(&options, &input) && emit_loaded(options, &input);
    release_input(input);
    return ok ? 0 : 1;
}

static int link_mac_files(int argc, char **argv) {
    enum { OUTPUT_FLAG = 2, PROGRAM_PATH, FIRST_OBJECT };
    if (argc <= FIRST_OBJECT || strcmp(argv[OUTPUT_FLAG], flag_output) || !argv[PROGRAM_PATH][0]) {
        fputs(usage, stderr);
        return 2;
    }
    struct mac_build build = {.output.path = argv[PROGRAM_PATH], .objects = argv + FIRST_OBJECT,
                              .count = (size_t)argc - FIRST_OBJECT};
    const bool ok = check_destination(&build.output) && stage_mac(&build, NULL, 0) &&
        publish_output(&build.output);
    discard_output(build.output, false);
    return ok ? 0 : 1;
}

// Only benchmark builds emit timestamps. Mark boundaries on the driver thread
// so worker times overlap exactly as they do in a normal parallel build.
#ifdef ZEN_PROFILE_BUILD
void build_phase(const char *name) {
    fprintf(stderr, phase_format, name, clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW));
}
#endif

struct batch_flags {
    struct mac_build *build;
    size_t workers;
    char **registry;
};

// Consume driver switches only at option boundaries. Paths and object names
// that happen to look like flags must stay untouched.
static bool parse_batch_flag(struct batch_flags *batch, size_t argc, char **argv, size_t *next) {
    enum { DECIMAL = 10, JOBS_PREFIX = sizeof flag_jobs - 1 };
    const char *token = argv[*next];
    if (!strncmp(token, flag_jobs, JOBS_PREFIX)) {
        if (batch->workers) return false;
        char *end;
        batch->workers = strtoull(token + JOBS_PREFIX, &end, DECIMAL);
        ++*next;
        return !*end && batch->workers && batch->workers <= MAX_WORKERS;
    }
    if (!strcmp(token, flag_registry)) {
        if (batch->registry || *next + REGISTRY_PATH_COUNT >= argc) return false;
        batch->registry = argv + *next + 1;
        *next += 1 + REGISTRY_PATH_COUNT;
        return true;
    }
    struct mac_build *build = batch->build;
    if (!build) return true;
    if (!strcmp(token, flag_memory)) {
        if (build->memory) return false;
        build->memory = true;
        ++*next;
        return true;
    }
    const bool wait = !strcmp(token, flag_wait_for_objects);
    if (wait || !strcmp(token, flag_objects)) {
        build->wait_for_objects = wait;
        const size_t first = *next + build->wait_for_objects;
        if (first + 1 >= argc || strcmp(argv[first], flag_objects)) return false;
        build->objects = argv + first + 1;
        build->count = argc - first - 1;
        *next = argc;
        return true;
    }
    // --build-mac always requests MacObject. Leave compiler flags to Zen.
    return strncmp(token, flag_emit, sizeof flag_emit - 1) != 0;
}

static bool parse_options(size_t argc, char **argv, struct compiler_options *options,
                          struct batch_flags *batch) {
    struct zen_record_CompilerArgs args = {
        .field_next = 1, .field_output = zen_default_output(), .field_build = zen_compiler_build()
    };
    while (args.field_next < argc) {
        const size_t index = args.field_next;
        if (batch && !parse_batch_flag(batch, argc, argv, &args.field_next)) return false;
        if (args.field_next != index) continue;
        const struct zen_res_record_CompilerArgs parsed =
            zen_parse_argument(args, argument(argv[index]), argument(argv[index + 1]), argc);
        if (!parsed.present) return false;
        args = parsed.value;
        if (args.field_header == index + 1 && !interface_name(argv[index + 1]).len) {
            fputs(error_expected_header, stderr);
            return false;
        }
    }
    options->output = args.field_output;
    options->build = args.field_build;
    options->extract_header = args.field_extract_header;
    if (args.field_input) options->input = argv[args.field_input];
    if (args.field_destination) options->destination.path = argv[args.field_destination];
    if (args.field_header) options->header = argv[args.field_header];
    if (args.field_directory) options->directory = argv[args.field_directory];
    if (batch && batch->build) {
        if (!options->destination.path) return false;
        batch->build->output = options->destination;
        options->destination = (struct output_file){0};
        options->output = zen_mac_object_output();
    }
    if (options->build.field_debug &&
        (options->output.tag != zen_mac_object_output().tag || options->extract_header)) return false;
    const struct zen_res_record_BuildOptions target = zen_resolve_target(options->output, options->build);
    if (!target.present) {
        fputs(error_mac_target, stderr);
        return false;
    }
    options->build = target.value;
    return true;
}

static int usage_error(void) {
    fputs(usage, stderr);
    return 1;
}

int main(int argc, char **argv) {
    build_phase(phase_main);
    const char *command = argc > 1 ? argv[1] : empty_string;
    if (!strcmp(command, flag_build) || !strcmp(command, flag_test)) return run_package(argc, argv, !strcmp(command, flag_test));
    if (!strcmp(command, flag_import_c)) return import_c_command(argc - 2, argv + 2);
    if (!strcmp(command, flag_link_mac)) return link_mac_files(argc, argv);
    const bool help = argc == 2 && (!strcmp(command, flag_help) || !strcmp(command, flag_short_help));
    if (help || (argc == 2 && !strcmp(command, flag_list_backends))) {
        if (help) {
            fputs(usage, stdout);
            fputs(backend_heading, stdout);
        }
        struct zen_slice_u8 list = zen_backend_inventory();
        const bool written = fwrite(list.bytes, 1, list.len, stdout) == list.len;
        build_phase(phase_inventory);
        return written ? 0 : 1;
    }
    struct compiler_options options = {0};
    const bool build_mac = !strcmp(command, flag_build_mac);
    const bool paired = build_mac || !strcmp(command, flag_batch_headers);
    if (!paired && strcmp(command, flag_batch) != 0)
        return parse_options(argc, argv, &options, NULL) ? compile_one(options) : usage_error();

    struct mac_build build = {0};
    struct batch_flags flags = {.build = build_mac ? &build : NULL};
    int split = 2;
    while (split < argc && strcmp(argv[split], flag_separator) != 0) ++split;
    if (!parse_options(split - 1, argv + 1, &options, paired ? &flags : NULL)) return usage_error();
    const int width = paired ? batch_input_width(flags.build) : SOURCE_AND_DESTINATION;
    if (argc - split <= width || (argc - split - 1) % width ||
        (paired && (options.extract_header || !options.directory)) ||
        options.header || options.input || options.destination.path) return usage_error();
    return run_batch(options, argv + split + 1, (argc - split - 1) / width,
                     flags.workers ? flags.workers : 1, flags.registry, flags.build, paired);
}

int run_batch(struct compiler_options options, char **paths, size_t modules, size_t workers,
              char **registry, struct mac_build *build, bool paired) {
    if (build && !prepare_output(&build->output, true)) return 1;
    struct parse_cache cache = {0};
    options.cache = &cache;
    int status = 0;
    struct interface_pool pool = {.source.mem = zen_system_allocator()};
    if (options.directory) {
        pool.arena = zen_ast_builder(pool.source.mem, options.build.field_target_os);
        cache.pool = &pool;
    }
    if (paired) {
        status = compile_batch(options, paths, modules, workers, registry, build);
    } else {
        for (size_t i = 0; i < modules && !status; ++i) {
            options.input = *paths++;
            options.destination.path = *paths++;
            status = cache.pool ? compile_cached(options) : compile_one(options);
        }
    }
    if (cache.pool) {
        if (!status) fprintf(stderr, interface_ast_stats, pool.built, pool.reused);
        release_interfaces(&pool);
    }
    while (cache.first) {
        struct cached_interface *item = cache.first;
        cache.first = item->next;
        release_source(item->source);
        free(item);
    }
    if (!status) fprintf(stderr, interface_parse_stats, cache.parsed, cache.reused);
    build_phase(phase_publish);
    return status;
}
