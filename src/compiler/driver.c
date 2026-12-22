#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif

#include "driver.h"

#include <inttypes.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#ifdef ZEN_PROFILE_BUILD
#include <time.h>
#endif

static const char interface_catalog_name[] = "interface catalog";

static const char error_invalid_syntax[] = "%s:%" PRIu32 "-%" PRIu32 ": invalid Zen syntax\n";
static const char error_snapshot_capacity[] = "%s: CST snapshot exceeds compiler capacity\n";
static const char error_parse_source[] = "zen-compiler: could not parse %s into a CST snapshot\n";
static const char error_cache_interface[] = "zen-compiler: could not cache interface\n";
static const char import_diagnostic[] = "%s:%zu-%zu: %.*s";
static const char import_target_suffix[] = " %s";
static const char diagnostic_path[] = "%s:";
static const char diagnostic_span[] = "%zu-%zu: %.*s\n";
static const char inspection_error[] = ".error", inspection_path[] = "%s/%.*s%s";
static const char inspection_limit_env[] = "ZEN_INSPECT_LIMIT";
static const char inspection_limit[] = "Compiler output exceeds the file size limit.\n";
static const char inspection_mac[] = "mac-arm64";
static const char inspection_import[] = "Could not resolve macOS imports.\n";
static const char interface_ast_stats[] = "interface ASTs: %zu built, %zu reused\n";
static const char interface_parse_stats[] = "interfaces: %zu parsed, %zu reused\n";
#ifdef ZEN_PROFILE_BUILD
static const char phase_format[] = "zen-phase %.*s %llu\n";
#endif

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

static bool init_buffer(struct parsed_source *source, size_t snapshot_bytes) {
    const struct zen_res_record_SourceBuffer storage = zen_source_buffer(source->mem, snapshot_bytes);
    if (!storage.present) return false;
    source->buffer = storage.value;
    source->snapshot = source->buffer.field_snapshot.field_storage.field_address;
    return true;
}

bool zen_init_source(struct parsed_source *source) {
    return init_buffer(source, ZEN_CST_MAX_BYTES);
}

// Borrow only until the next extend or release.
static struct zen_slice_u8 vector_bytes(const struct zen_record_generic_6_DynVec_r15_SystemAllocator *bytes) {
    return (struct zen_slice_u8){bytes->field_block.field_storage.field_address, bytes->field_len};
}

static struct zen_slice_u8 text_of(const struct parsed_source *source) {
    return vector_bytes(&source->buffer.field_bytes);
}

struct zen_record_ImportedAst zen_batch_imports(const struct parse_cache *cache, struct parsed_source catalog) {
    const struct interface_pool *pool = cache->pool;
    return (struct zen_record_ImportedAst){text_of(&pool->source), vector_bytes(&pool->arena.field_entries.field_storage),
        vector_bytes(&pool->arena.field_bodies.field_storage), text_of(&catalog), vector_bytes(&pool->arena.field_selections)};
}

struct zen_cst_result zen_snapshot_source(const struct parsed_source *input) {
    const struct zen_slice_u8 text = text_of(input);
    return zen_host_snapshot_cst_checked(text.bytes, text.len, text.len, input->snapshot, ZEN_CST_MAX_BYTES);
}

bool zen_accept_snapshot(struct parsed_source *parsed, const char *path, struct zen_cst_result snapshot) {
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

void zen_release_parse_cache(struct parse_cache *cache) {
    while (cache->first) {
        struct cached_interface *item = cache->first;
        cache->first = item->next;
        zen_release_source(item->source);
        free(item);
    }
}

bool zen_borrow_interface(struct parse_cache *cache, struct parsed_source *parsed) {
    if (!cache || !parsed->identity.known) return false;
    for (struct cached_interface *item = cache->first; item; item = item->next) {
        if (!zen_same_file(parsed->identity, item->source.identity)) continue;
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

bool zen_cache_interface(struct parse_cache *cache, struct parsed_source *parsed) {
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

static void free_entries(struct interface_entry *entries);

void zen_release_source(struct parsed_source parsed) {
    if (!parsed.borrowed) free_entries(parsed.interfaces);
    if (!parsed.borrowed && (parsed.snapshot || parsed.buffer.field_bytes.field_block.field_storage.field_address))
        zen_source_buffer_release(parsed.buffer);
}

static struct zen_slice_u8 argument(const char *value) {
    return (struct zen_slice_u8){(const uint8_t *)value, value ? strlen(value) : 0};
}

// The process ABI supplies untyped pointers. Zen owns the lifetime of each
// allocation and the extent of each view passed to the rest of the compiler.
struct zen_slice_u8 zen_raw_slice(uintptr_t address, size_t length) {
    return (struct zen_slice_u8){(const uint8_t *)address, length};
}

uintptr_t zen_raw_address(struct zen_slice_u8 bytes) { return (uintptr_t)bytes.bytes; }
struct zen_slice_u8 zen_raw_string(uintptr_t address) { return argument((const char *)address); }
uint8_t zen_load_byte(uintptr_t address) { return *(const uint8_t *)address; }
void zen_store_byte(uintptr_t address, uint8_t value) { *(uint8_t *)address = value; }

// Slots may belong to differently typed C structs or to an unaligned buffer.
uintptr_t zen_load_word(uintptr_t address, size_t index) {
    uintptr_t value;
    memcpy(&value, (const uint8_t *)address + index * sizeof value, sizeof value);
    return value;
}

void zen_store_word(uintptr_t address, size_t index, uintptr_t value) {
    memcpy((uint8_t *)address + index * sizeof value, &value, sizeof value);
}

uintptr_t zen_raw_alloc(size_t size) { return (uintptr_t)calloc(1, size); }
void zen_raw_free(uintptr_t address) { free((void *)address); }

uintptr_t zen_process_once(uintptr_t value) {
    // The native image stores initialized data. A path allocation is aligned.
    static atomic_uintptr_t published = UINTPTR_MAX;
    uintptr_t current = UINTPTR_MAX;
    if (value && atomic_compare_exchange_strong(&published, &current, value)) return value;
    if (!value) current = atomic_load(&published);
    return current == UINTPTR_MAX ? 0 : current;
}

uintptr_t zen_process_environment(void) {
    extern char **environ;
    return (uintptr_t)environ;
}

enum interface_state { INTERFACE_LOADING, INTERFACE_LOADED };

struct interface_entry {
    struct interface_entry *next;
    char *path;
    struct file_identity identity;
    enum interface_state state;
    bool standard;
    struct zen_slice_u8 name;
    struct zen_record_Span module;
    size_t source_end;
};

struct zen_res_record_Span zen_append_interface(struct parsed_source *, struct zen_slice_u8,
                                                const struct parsed_source *, bool);

static bool append_interface(struct parsed_source *catalog, struct interface_entry *entry,
                             const struct parsed_source *file, bool sibling) {
    const struct zen_res_record_Span appended = zen_append_interface(catalog, entry->name, file, sibling);
    if (appended.present) entry->module = appended.value;
    return appended.present;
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
    if (!pool->source.snapshot && !zen_init_source(&pool->source)) return false;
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
    zen_release_source(pool->source);
}

// Keep the storage of the per-module graph stable for diagnostics, including
// while the batch reuses immutable snapshots for other modules.
bool zen_catalog_start(struct parse_cache *cache, struct parsed_source *catalog, bool standalone) {
    if (cache && cache->pool) return init_buffer(catalog, 0);
    if (!zen_init_source(catalog)) return false;
    catalog->snapshot_length = ZEN_CST_ROW_BYTES;
    memset(catalog->snapshot, 0, ZEN_CST_ROW_BYTES);
    if (standalone) catalog->snapshot[0] = ZEN_CST_INTERFACE_BOUNDARY;
    return true;
}

struct catalog_entry {
    const char *path;
    struct file_identity identity;
    bool standard, loading;
};

struct catalog_entry zen_catalog_find(const struct parsed_source *catalog, struct zen_slice_u8 name) {
    for (const struct interface_entry *entry = catalog->interfaces; entry; entry = entry->next) {
        if (entry->name.len == name.len && !memcmp(entry->name.bytes, name.bytes, name.len))
            return (struct catalog_entry){entry->path, entry->identity, entry->standard, entry->state == INTERFACE_LOADING};
    }
    return (struct catalog_entry){0};
}

struct interface_entry *zen_catalog_add(struct parsed_source *catalog, char *path,
                                        bool standard, struct zen_slice_u8 name) {
    struct interface_entry *entry = malloc(sizeof(*entry) + name.len);
    if (!entry) return NULL;
    // An alias can differ from the basename and outlive its requester's text.
    uint8_t *alias = (uint8_t *)(entry + 1);
    memcpy(alias, name.bytes, name.len);
    *entry = (struct interface_entry){.next = catalog->interfaces, .path = path, .standard = standard,
        .name = {alias, name.len}, .state = INTERFACE_LOADING};
    catalog->interfaces = entry;
    return entry;
}

bool zen_catalog_identify(struct interface_entry *entry, struct file_identity identity) {
    entry->identity = identity;
    for (const struct interface_entry *ancestor = entry->next; ancestor; ancestor = ancestor->next)
        if (ancestor->state == INTERFACE_LOADING && zen_same_file(ancestor->identity, identity)) return false;
    return true;
}

bool zen_catalog_finish(struct parse_cache *cache, struct parsed_source *catalog, struct interface_entry *entry,
                        const struct parsed_source *file, bool sibling) {
    if (!(cache && cache->pool ? share_interface(cache->pool, catalog, entry, file) :
          append_interface(catalog, entry, file, sibling))) return false;
    entry->source_end = entry->module.field_end + text_of(file).len;
    entry->state = INTERFACE_LOADED;
    return true;
}

bool zen_catalog_memory(struct parse_cache *cache, const char *path, struct parsed_source *source) {
    if (!cache->memory) return false;
    for (size_t i = 0; i < cache->staged_count; ++i) {
        const struct memory_interface *module = &cache->memory[i];
        if (strcmp(module->path, path)) continue;
        if (!module->source.snapshot) return true;
        *source = module->source;
        source->borrowed = true;
        ++cache->reused;
        return true;
    }
    return false;
}

// Diagnostics retain the logical path. Identity and bytes come from the
// unpublished temporary file when the current batch staged the interface.
const char *zen_catalog_staged(const struct parse_cache *cache, const char *path) {
    if (!cache->staged) return NULL;
    for (size_t i = 0; i < cache->staged_count; ++i) {
        const struct output_file *file = &cache->staged[i];
        if (file->temporary_path && !strcmp(file->path, path)) return file->temporary_path;
    }
    return path;
}

static const char *module_name(const char *path) {
    const char *slash = path ? strrchr(path, '/') : NULL;
    return slash ? slash + 1 : path;
}

// A target-specific import failure belongs to the view that requested it.
struct import_note { char text[PATH_MAX]; };

bool zen_catalog_error(struct import_note *note, const char *path, struct zen_record_Span span,
                       struct zen_slice_u8 message, const char *target) {
    if (note) {
        const size_t size = sizeof note->text;
        int n = snprintf(note->text, size, import_diagnostic, module_name(path), span.field_begin,
                         span.field_end, (int)message.len, (const char *)message.bytes);
        if (target && n > 0 && (size_t)n < size)
            snprintf(note->text + n, size - n, import_target_suffix, module_name(target));
        return false;
    }
    fprintf(stderr, import_diagnostic, path, span.field_begin, span.field_end, (int)message.len, (const char *)message.bytes);
    if (target) fprintf(stderr, import_target_suffix, target);
    fputc('\n', stderr);
    return false;
}

static void free_entries(struct interface_entry *entries) {
    while (entries) {
        struct interface_entry *entry = entries;
        entries = entry->next;
        free(entry->path);
        free(entry);
    }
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

static void print_compile_error(FILE *stream, const struct compiler_options *options, const struct parsed_source *catalog,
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
    if (stream != stderr) path = module_name(path);
    if (path) fprintf(stream, diagnostic_path, path);
    const struct zen_slice_u8 message = zen_diagnostic_message(error.field_code);
    fprintf(stream, diagnostic_span, span.field_begin, span.field_end, (int)message.len, (const char *)message.bytes);
}

void zen_report_compile_error(const struct compiler_options *options, const struct parsed_source *catalog,
                          struct zen_record_CompileError error) {
    print_compile_error(stderr, options, catalog, error);
}

// The synchronous publication callback borrows source bytes from the active
// compile request. Store the views by value, never a pointer into a Zen stack.
struct inspection_sink {
    struct compiler_options options;
    struct parsed_source catalog;
    struct import_note note;
    size_t limit;
};

static FILE *inspection_file(const char *dir, const uint8_t *name, size_t len, bool error) {
    char file[PATH_MAX];
    if (!len || len >= sizeof file || name[0] == '.' || memchr(name, '/', len) || memchr(name, 0, len)) return NULL;
    int n = snprintf(file, sizeof file, inspection_path, dir, (int)len, (const char *)name, error ? inspection_error : "");
    if (n < 0 || (size_t)n >= sizeof file) return NULL;
    FILE *stream = fopen(file, "wx");
    if (!stream) perror(file);
    return stream;
}

bool zen_host_publish_inspection(size_t handle, const uint8_t *name, size_t len,
                                 const uint8_t *bytes, size_t size, const uint8_t *error, size_t error_len) {
    struct inspection_sink *sink = (struct inspection_sink *)handle;
    struct zen_record_CompileError diagnostic;
    if (error_len && error_len != sizeof diagnostic) return false;
    const bool oversized = size > sink->limit;
    FILE *stream = inspection_file(sink->options.inspect, name, len, error_len || oversized);
    if (!stream) return false;
    if (error_len) {
        memcpy(&diagnostic, error, sizeof diagnostic);
        print_compile_error(stream, &sink->options, &sink->catalog, diagnostic);
    } else if (oversized) fputs(inspection_limit, stream);
    else if (size) fwrite(bytes, 1, size, stream);
    const bool ok = !ferror(stream);
    return !fclose(stream) && ok;
}

struct inspection_sink *zen_open_inspection(const struct compiler_options *options) {
    if (mkdir(options->inspect, 0700)) {
        perror(options->inspect);
        return NULL;
    }
    struct inspection_sink *sink = calloc(1, sizeof(*sink));
    if (!sink) return NULL;
    const char *limit = getenv(inspection_limit_env);
    sink->options = *options;
    sink->limit = limit && *limit ? strtoull(limit, NULL, 10) : SIZE_MAX;
    return sink;
}

void zen_inspection_catalog(struct inspection_sink *sink, struct parsed_source catalog) {
    if (sink) sink->catalog = catalog;
}

struct import_note *zen_inspection_note(struct inspection_sink *sink) { return &sink->note; }

bool zen_inspection_import_error(const struct inspection_sink *sink) {
    const struct zen_slice_u8 name = argument(inspection_mac);
    FILE *stream = inspection_file(sink->options.inspect, name.bytes, name.len, true);
    if (!stream) return false;
    if (*sink->note.text) { fputs(sink->note.text, stream); fputc('\n', stream); }
    else fputs(inspection_import, stream);
    return !fclose(stream);
}

// Let write(2) return EFBIG so the CLI can close and discard staged files.
// A caught disposition resets on exec. Ignoring the signal would leak into
// programs launched by "zen test". Preserve any inherited non-default policy.
static void file_limit(int signum) { (void)signum; }

bool zen_cli_prepare_writes(void) {
    struct sigaction current;
    if (sigaction(SIGXFSZ, NULL, &current) == 0) {
        if (current.sa_handler != SIG_DFL) return true;
        struct sigaction action = { .sa_handler = file_limit };
        sigemptyset(&action.sa_mask);
        if (sigaction(SIGXFSZ, &action, NULL) == 0) return true;
    }
    perror("zen-compiler: sigaction(SIGXFSZ)");
    return false;
}

void zen_cli_phase(struct zen_slice_u8 name) {
#ifdef ZEN_PROFILE_BUILD
    fprintf(stderr, phase_format, (int)name.len, name.bytes, clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW));
#else
    (void)name;
#endif
}

// The cache owns C-layout snapshot nodes and the compiler's mutable AST arena.
struct parse_cache *zen_open_batch_cache(const struct compiler_options *options) {
    struct batch_cache {
        struct parse_cache cache;
        struct interface_pool pool;
    } *batch = calloc(1, sizeof(*batch));
    if (!batch) return NULL;
    if (options->directory) {
        batch->pool.source.mem = zen_system_allocator();
        batch->pool.arena = zen_ast_builder(batch->pool.source.mem, options->build.field_target_os);
        batch->cache.pool = &batch->pool;
    }
    return &batch->cache;
}

void zen_close_batch_cache(struct parse_cache *cache, bool success) {
    if (cache->pool) {
        if (success) fprintf(stderr, interface_ast_stats, cache->pool->built, cache->pool->reused);
        release_interfaces(cache->pool);
    }
    zen_release_parse_cache(cache);
    if (success) fprintf(stderr, interface_parse_stats, cache->parsed, cache->reused);
    free(cache);
}
