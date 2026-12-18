#ifndef __APPLE__
#define _XOPEN_SOURCE 700
#endif

#include "package_sources.h"
#include "import_c.h"
#include "zen_std.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char child_path[] = "%s/%s", module_file[] = "%s/.module-%zu.%s";
static const char std_source[] = "%s/%.*s.z", std_native[] = "%s/native/%.*s.%c";
static const char error_duplicate[] = "%s: duplicate package module %s\n";
static const char error_cycle[] = "%s: package dependency cycle\n";
static const char error_import[] = "%s:%zu-%zu: missing or ambiguous package binding '%.*s'\n";
static const char error_external[] = "%s: external package must be a standalone module\n";
static const char source_suffix[] = ".z", header_suffix[] = "h";
static const char missing_header[] = "NativeLibrary: header '%s' was not found in the declared include directories\n";
static const char missing_library[] = "NativeLibrary: library '%s' was not found in the declared library directories\n";
static char umbrella[] = "zen_native.h";
static const char include_line[] = "#include <%s>\n";
static const char library_path[] = "%s/lib%s%s";
#ifdef __APPLE__
static const char shared_suffix[] = ".dylib";
#else
static const char shared_suffix[] = ".so";
#endif
static const char letters[] = "_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

// The driver supplies paths and byte buffers. Zen binds each import to a
// one-based file ID before we follow it or make any interface visible.
struct package_bindings {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator names, items;
    struct zen_record_RecordCount count;
};
struct dependency { size_t id, first; };
struct package_imports {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator dependencies, expanded;
    struct zen_record_Span error;
};
struct package_bindings zen_package_bindings(void);
void zen_release_package_bindings(struct package_bindings);
bool zen_bind_package_file(struct package_bindings *, size_t, size_t, struct zen_slice_u8);
bool zen_bind_package_exports(struct package_bindings *, size_t, struct zen_slice_u8, struct zen_slice_u8, size_t);
struct package_imports zen_resolve_package_imports(const struct package_bindings *, size_t,
    struct zen_slice_u8, struct zen_slice_u8, size_t, struct zen_variant_TargetOs);
void zen_release_package_imports(struct package_imports);

struct library_file { char *path, *runtime; };
struct native_library {
    struct library_object compiled;
    char *header, **symbols;
    struct library_file *links;
    size_t selected, link_count;
    bool pending;
};

enum module_state { AVAILABLE, LOADING, READY };
struct package_file {
    char *name, *path, *generated, *object;
    size_t scope;
    enum module_state state;
    struct package_sources *provider;
};
struct package_sources {
    struct zen_record_BuildOptions build;
    const char *directory, *entry;
    struct package_sources *previous, *libraries, *next_library, **tail;
    struct package_bindings index;
    struct native_library *binding;
    struct package_file *files;
    size_t count, capacity, compiled;
    bool indexed, inherited;
    const char *native[];
};

static void release_target(struct package_sources *s) {
    for (size_t i = 0; i < s->count; ++i) {
        free(s->files[i].path);
        free(s->files[i].name);
        free(s->files[i].generated);
        free(s->files[i].object);
    }
    free(s->files);
    if (s->binding) {
        struct native_library *lib = s->binding;
        for (size_t i = 0; i < lib->selected; ++i) free(lib->symbols[i]);
        for (size_t i = 0; i < lib->link_count; ++i) free(lib->links[i].path);
        free(lib->symbols);
        free(lib->links);
        free(lib->compiled.includes);
        free(lib);
    }
    zen_release_package_bindings(s->index);
    free(s);
}

void close_sources(struct package_sources *s) {
    while (s) {
        struct package_sources *previous = s->previous;
        release_target(s);
        s = previous;
    }
}

static bool register_file(struct package_sources *s, const char *name, size_t length,
                          size_t scope, const char *path) {
    if (s->count == s->capacity) {
        size_t capacity = s->capacity ? 2 * s->capacity : 16;
        void *files = realloc(s->files, capacity * sizeof *s->files);
        if (!files) return false;
        s->files = files;
        s->capacity = capacity;
    }
    struct package_file *file = &s->files[s->count++];
    *file = (struct package_file){.name = strndup(name, length), .path = strdup(path), .scope = scope,
                                 .state = scope == ZEN_IMPORT_DECLARED ? READY : AVAILABLE};
    if (!file->name || !file->path) return false;
    if (scope == ZEN_IMPORT_STD || zen_bind_package_file(&s->index, s->count, scope, argument(file->name))) return true;
    fprintf(stderr, error_duplicate, path, file->name);
    return false;
}

// The plan visits each reachable provider once, including diamond dependencies.
// Only explicitly named libraries become importable by the consumer.
bool add_dependency(struct package_sources *s, const char *original, const char *header, bool direct) {
    const char *slash = strrchr(original, '/');
    if (!slash) return false;
    size_t length = (size_t)(slash - original);
    struct package_sources *lib = s->previous;
    while (lib && (strlen(lib->directory) != length || memcmp(lib->directory, original, length)))
        lib = lib->previous;
    if (!lib) return false;
    // Keep the planner's consumer-first order for native archives.
    *s->tail = lib;
    s->tail = &lib->next_library;
    lib->next_library = NULL;
    if (!direct) return true;
    const struct zen_record_Span name = zen_interface_name(argument(header));
    if (!register_file(s, header + name.field_begin, name.field_end - name.field_begin, ZEN_IMPORT_DECLARED, header)) return false;
    if (lib->binding) s->files[s->count - 1].provider = lib;
    return true;
}

bool add_package(struct package_sources *s, const char *name, const char *source) {
    return register_file(s, name, strlen(name), ZEN_IMPORT_REMOTE, source);
}

static bool scan_directory(struct package_sources *s, const char *directory, const struct stat *entry) {
    DIR *dir = opendir(directory);
    if (!dir) { perror(directory); return false; }
    bool ok = true;
    while (ok) {
        errno = 0;
        const struct dirent *item = readdir(dir);
        if (!item) { ok = !errno; break; }
        const char *name = item->d_name;
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        char path[PATH_MAX];
        if ((size_t)snprintf(path, sizeof path, child_path, directory, name) >= sizeof path) { ok = false; break; }
        struct stat file;
        if (lstat(path, &file)) { perror(path); ok = false; break; }
        if (S_ISDIR(file.st_mode)) {
            ok = scan_directory(s, path, entry);
            continue;
        }
        if (!S_ISREG(file.st_mode) || (file.st_dev == entry->st_dev && file.st_ino == entry->st_ino)) continue;
        size_t length = strspn(name, letters);
        if (length && !(name[0] >= '0' && name[0] <= '9') && !strcmp(name + length, source_suffix))
            ok = register_file(s, name, length, ZEN_IMPORT_LOCAL, path);
    }
    closedir(dir);
    return ok;
}

bool open_sources(struct package_sources **current, const char *directory, const char *entry,
                  const char *local, char **native) {
    size_t n = 0;
    while (native[n]) ++n;
    struct package_sources *s = calloc(1, sizeof *s + (n + 1) * sizeof *native);
    if (!s) return false;
    s->tail = &s->libraries;
    s->previous = *current;
    *current = s;
    s->directory = directory;
    s->entry = entry;
    memcpy(s->native, native, n * sizeof *native);
    s->index = zen_package_bindings();
    struct stat file;
    return !*local || (!stat(entry, &file) && scan_directory(s, local, &file));
}

// Lists are delimited by empty arguments in the Zen plan.
static size_t path_count(char **paths) {
    size_t n = 0;
    while (*paths[n]) ++n;
    return n;
}

static bool regular(const char *path) {
    struct stat file;
    return !stat(path, &file) && S_ISREG(file.st_mode);
}

static bool local_header(const char *name, char **dirs) {
    if (!*name || name[0] == '/' || strstr(name, "..") || strpbrk(name, "<>\"\\\r\n")) return false;
    char path[PATH_MAX];
    for (; **dirs; ++dirs)
        if ((size_t)snprintf(path, sizeof path, child_path, *dirs, name) < sizeof path && regular(path)) return true;
    return false;
}

// A full pathname prevents a missing sibling from silently becoming -lfoo
// from a system SDK. Only shared objects need a runtime search path.
static bool resolve_library(struct native_library *lib, const char *name, char **dirs) {
    if (!*name || strpbrk(name, "/\\") || strstr(name, "..")) return false;
    const char *suffixes[] = {shared_suffix, ".a"};
    for (; **dirs; ++dirs) {
        char path[PATH_MAX];
        for (size_t i = 0; i < sizeof suffixes / sizeof *suffixes; ++i) {
            if ((size_t)snprintf(path, sizeof path, library_path, *dirs, name, suffixes[i]) >= sizeof path ||
                !regular(path)) continue;
            struct library_file *file = lib->links + lib->link_count;
            file->path = strdup(path);
            if (!file->path) return false;
            if (suffixes[i] == shared_suffix) {
                file->runtime = *dirs;
                for (size_t j = 0; j < lib->link_count; ++j)
                    if (lib->links[j].runtime == *dirs) file->runtime = NULL;
            }
            ++lib->link_count;
            return true;
        }
    }
    return false;
}

bool open_native_library(struct package_sources **current, char **args, size_t count) {
    enum { DIRECTORY, SOURCE, HEADER, GENERATED, OBJECT, INCLUDES };
    if (!open_sources(current, args[DIRECTORY], args[SOURCE], "", args + count)) return false;
    struct package_sources *s = *current;
    struct native_library *lib = s->binding = calloc(1, sizeof *lib);
    if (!lib) return false;
    char **includes = args + INCLUDES;
    const size_t n = path_count(includes);
    char **dirs = includes + n + 1;
    char **headers = dirs + path_count(dirs) + 1;
    const size_t header_count = path_count(headers);
    char **names = headers + header_count + 1;
    for (size_t i = 0; i < header_count; ++i) {
        if (!local_header(headers[i], includes)) { fprintf(stderr, missing_header, headers[i]); return false; }
    }
    lib->header = header_count == 1 ? headers[0] : umbrella;
    struct library_object *obj = &lib->compiled;
    obj->source = args[GENERATED];
    obj->object = args[OBJECT];
    obj->includes = calloc(2 * (n + 1) + 1, sizeof(char *));
    lib->links = calloc(path_count(names), sizeof *lib->links);
    if (!obj->includes || !lib->links) return false;
    if (header_count > 1) {
        obj->includes[obj->count++] = "-I";
        obj->includes[obj->count++] = args[DIRECTORY];
    }
    for (size_t i = 0; i < n; ++i) {
        obj->includes[obj->count++] = "-I";
        obj->includes[obj->count++] = includes[i];
    }
    for (; **names; ++names) {
        if (!resolve_library(lib, *names, dirs)) { fprintf(stderr, missing_library, *names); return false; }
    }
    // An empty interface lets the normal dependency graph link this file
    // into each direct consumer before it selects any functions.
    FILE *file = fopen(args[HEADER], "w");
    if (!file || fclose(file)) return false;
    if (header_count == 1) return true;
    char path[PATH_MAX];
    if ((size_t)snprintf(path, sizeof path, child_path, s->directory, umbrella) >= sizeof path) return false;
    file = fopen(path, "w");
    if (!file) return false;
    bool ok = true;
    for (; **headers && ok; ++headers) ok = fprintf(file, include_line, *headers) > 0;
    return fclose(file) == 0 && ok;
}

static bool add_selection(struct native_library *lib, const char *name, size_t len) {
    for (size_t i = 0; i < lib->selected; ++i)
        if (strlen(lib->symbols[i]) == len && !memcmp(lib->symbols[i], name, len)) return true;
    char **symbols = realloc(lib->symbols, (lib->selected + 1) * sizeof *symbols);
    if (!symbols) return false;
    lib->symbols = symbols;
    if (!(symbols[lib->selected] = strndup(name, len))) return false;
    ++lib->selected;
    return true;
}

static bool select_native(const struct package_file *file, size_t at, struct zen_slice_u8 text,
                          struct zen_slice_u8 rows, struct zen_record_BuildOptions build) {
    struct native_library *lib = file->provider->binding;
    size_t before = lib->selected;
    for (;;) {
        struct zen_res_record_PackageName next = zen_next_package_name(rows, at, true);
        if (!next.present) break;
        const struct zen_record_Span name = next.value.field_name;
        if (!add_selection(lib, (const char *)text.bytes + name.field_begin, name.field_end - name.field_begin)) return false;
        at = next.value.field_next;
    }
    if (before == lib->selected) return true;
    lib->pending = true;
    return import_c_bindings(lib->header, file->provider->entry, file->path, lib->compiled.source,
                             lib->symbols, lib->selected, lib->compiled.includes, build);
}

struct library_object *next_library_object(struct package_sources *s) {
    for (struct package_sources *item = s->libraries; item; item = item->next_library) {
        if (!item->binding || !item->binding->pending) continue;
        item->binding->pending = false;
        return &item->binding->compiled;
    }
    return NULL;
}

// Direct consumers can include the SDK, never another target's private headers.
size_t package_includes(const struct package_sources *s, char **out) {
    size_t n = 0;
    for (size_t i = 0; i < s->count; ++i) {
        if (!s->files[i].provider) continue;
        const struct native_library *lib = s->files[i].provider->binding;
        const size_t start = lib->header == umbrella ? 2 : 0;
        size_t count = lib->compiled.count - start;
        if (out) memcpy(out + n, lib->compiled.includes + start, count * sizeof *out);
        n += count;
    }
    return n;
}

size_t package_libraries(const struct package_sources *s, char **out) {
    size_t n = 0;
    for (const struct package_sources *item = s->libraries; item; item = item->next_library) {
        const struct native_library *lib = item->binding;
        if (!lib) continue;
        if (lib->selected) {
            if (out) out[n] = lib->compiled.object;
            ++n;
        }
        for (size_t i = 0; i < lib->link_count; ++i) {
            struct library_file file = lib->links[i];
            if (out) out[n] = file.path;
            ++n;
            if (!file.runtime) continue;
            char *flags[] = {"-Xlinker", "-rpath", "-Xlinker", file.runtime};
            if (out) memcpy(out + n, flags, sizeof flags);
            n += sizeof flags / sizeof *flags;
        }
    }
    return n;
}

// Inspect public declarations only on the first aggregate selection. A
// syntactically broken, unreferenced file is not a provider.
static bool index_exports(struct package_sources *s) {
    for (size_t i = 0; i < s->count; ++i) {
        const struct package_file *file = &s->files[i];
        if (file->scope != ZEN_IMPORT_LOCAL) continue;
        char header[PATH_MAX];
        if ((size_t)snprintf(header, sizeof header, "%s%s", file->path, header_suffix) >= sizeof header) return false;
        FILE *input = fopen(header, "rb");
        if (!input && errno == ENOENT) input = fopen(file->path, "rb");
        if (!input) { perror(file->path); return false; }
        struct parsed_source src = {.mem = zen_system_allocator()};
        bool ok = init_source(&src) && read_source(input, &src.buffer);
        fclose(input);
        if (ok) {
            const struct zen_cst_result snapshot = snapshot_source(&src);
            if (snapshot.status != ZEN_CST_INVALID_SYNTAX)
                ok = accept_snapshot(&src, file->path, snapshot) && zen_bind_package_exports(&s->index,
                    i + 1, text_of(&src), snapshot_of(&src), ZEN_CST_ROW_BYTES);
        }
        release_source(src);
        if (!ok) return false;
    }
    s->indexed = true;
    return true;
}

static bool require_module(struct package_sources *s, size_t id);

static bool expand_source(struct parsed_source *src, const char *path, struct zen_slice_u8 expanded) {
    struct parsed_source replacement = {.mem = src->mem, .identity = src->identity};
    if (!init_source(&replacement) || !zen_source_buffer_extend(&replacement.buffer, expanded) ||
        !accept_snapshot(&replacement, path, snapshot_source(&replacement))) {
        release_source(replacement);
        return false;
    }
    release_source(*src);
    *src = replacement;
    return true;
}

static bool bind_source(struct package_sources *s, size_t owner, struct parsed_source *src, const char *path) {
    if (!src->snapshot_length) return true;
    const struct zen_slice_u8 text = text_of(src), rows = snapshot_of(src);
    bool external = owner && (s->files[owner - 1].scope == ZEN_IMPORT_REMOTE ||
                              s->files[owner - 1].scope == ZEN_IMPORT_STD);
    size_t at = ZEN_CST_ROW_BYTES;
    while (external || !s->indexed) {
        const struct zen_res_record_SourceImport next =
            zen_next_source_import(text, rows, at, s->build.field_target_os);
        if (!next.present) break;
        if (external && next.value.field_scope != ZEN_IMPORT_STD) { fprintf(stderr, error_external, path); return false; }
        if (next.value.field_scope == ZEN_IMPORT_ROOT && !index_exports(s)) return false;
        at = next.value.field_next;
    }
    struct package_imports imports = zen_resolve_package_imports(&s->index, owner, text, rows, ZEN_CST_ROW_BYTES, s->build.field_target_os);
    const struct zen_record_Span error = imports.error;
    const struct zen_slice_u8 ids = vector_bytes(&imports.dependencies), expanded = vector_bytes(&imports.expanded);
    bool ok = !error.field_end && ids.len % sizeof(struct dependency) == 0;
    if (!ok) fprintf(stderr, error_import, path, error.field_begin, error.field_end,
                     (int)(error.field_end - error.field_begin), text.bytes + error.field_begin);
    for (size_t i = 0; ok && i < ids.len; i += sizeof(struct dependency)) {
        struct dependency dep;
        memcpy(&dep, ids.bytes + i, sizeof dep);
        if (!dep.id || dep.id > s->count) { ok = false; break; }
        const struct package_file *file = &s->files[dep.id - 1];
        ok = file->provider ? select_native(file, dep.first, text, rows, s->build) : require_module(s, dep.id);
    }
    if (ok && expanded.len) ok = expand_source(src, path, expanded);
    zen_release_package_imports(imports);
    return ok;
}

static bool emit_module(struct package_sources *s, size_t id, struct compiler_options options, const char *header) {
    struct module_input input = {0};
    options.package = s;
    bool ok = load_input(&options, &input, options.input, MODULE) &&
        bind_source(s, id, &input.source, options.input) && bind_source(s, id, &input.header, options.header) &&
        load_catalog(&options, &input) && emit_loaded(options, &input);
    if (ok && header) {
        options.destination = (struct output_file){.path = header};
        options.extract_header = true;
        ok = prepare_output(&options.destination, true) && emit_loaded(options, &input);
    }
    release_input(input);
    return ok;
}

static bool require_module(struct package_sources *s, size_t id) {
    struct package_file *file = &s->files[id - 1];
    if (file->state == READY) return true;
    if (file->state == LOADING) { fprintf(stderr, error_cycle, file->path); return false; }
    file->state = LOADING;
    char c[PATH_MAX], object[PATH_MAX];
    if ((size_t)snprintf(c, sizeof c, module_file, s->directory, id, "c") >= sizeof c ||
        (size_t)snprintf(object, sizeof object, module_file, s->directory, id, "o") >= sizeof object) return false;
    // Standard modules already have an authored interface in their own tree.
    const bool standard = file->scope == ZEN_IMPORT_STD;
    char *header = standard ? NULL : module_path(s->directory, argument(file->name));
    if (!standard && !header) return false;
    struct compiler_options options = {
        .output = zen_default_output(), .build = s->build,
        .input = file->path, .directory = s->directory, .destination.path = c
    };
    bool ok = emit_module(s, id, options, header);
    free(header);
    if (!ok) return false;
    // Recursively loading standard modules can grow the file array.
    file = &s->files[id - 1];
    file->object = strdup(object);
    file->generated = strdup(c);
    if (!file->object || !file->generated) return false;
    file->state = READY;
    return true;
}

static bool matches_source(const struct stat *file, const char *path) {
    struct stat other;
    return !stat(path, &other) && file->st_dev == other.st_dev && file->st_ino == other.st_ino;
}

// Keep standard objects out of archives. At the final link a module may
// already be provided explicitly, or shared by multiple library branches.
static bool supplied(const struct package_sources *s, const char *path) {
    for (size_t i = 0; i < s->count; ++i)
        if (s->files[i].scope == ZEN_IMPORT_STD && !strcmp(s->files[i].path, path)) return true;
    struct stat file;
    if (stat(path, &file)) return false;
    for (const struct package_sources *target = s; target;
         target = target == s ? s->libraries : target->next_library) {
        if (matches_source(&file, target->entry)) return true;
        for (size_t i = 0; target->native[i]; ++i)
            if (matches_source(&file, target->native[i])) return true;
    }
    return false;
}

bool compile_package_module(struct package_sources *s, struct compiler_options options) {
    s->build = options.build;
    if (!s->inherited) {
        s->inherited = true;
        for (const struct package_sources *lib = s->libraries; lib; lib = lib->next_library) {
            for (size_t i = 0; i < lib->count; ++i) {
                const struct package_file *file = &lib->files[i];
                if (file->scope != ZEN_IMPORT_STD || supplied(s, file->path)) continue;
                if (!register_file(s, file->name, strlen(file->name), ZEN_IMPORT_STD, file->path)) return false;
                struct package_file *copy = &s->files[s->count - 1];
                copy->state = READY;
                copy->object = strdup(file->object);
                if (!copy->object) return false;
            }
        }
    }
    return emit_module(s, 0, options, NULL);
}

static bool add_standard_native(struct package_sources *s, struct zen_slice_u8 name, char extension);

bool require_standard(struct package_sources *s, struct zen_slice_u8 name) {
    const char *root = zen_std_root();
    const char *key = (const char *)name.bytes;
    char path[PATH_MAX];
    if ((size_t)snprintf(path, sizeof path, std_source, root, (int)name.len, key) >= sizeof path) return false;
    if (!access(path, F_OK)) {
        if (!supplied(s, path) &&
            (!register_file(s, key, name.len, ZEN_IMPORT_STD, path) || !require_module(s, s->count))) return false;
    } else if (errno != ENOENT) return false;
    return add_standard_native(s, name, 'c') && add_standard_native(s, name, 'S');
}

static bool add_standard_native(struct package_sources *s, struct zen_slice_u8 name, char extension) {
    char path[PATH_MAX], object[PATH_MAX];
    const char *key = (const char *)name.bytes;
    if ((size_t)snprintf(path, sizeof path, std_native, zen_std_root(), (int)name.len, key, extension) >= sizeof path) return false;
    if (access(path, F_OK)) return errno == ENOENT;
    if (supplied(s, path)) return true;
    if (!register_file(s, key, name.len, ZEN_IMPORT_STD, path) ||
        (size_t)snprintf(object, sizeof object, module_file, s->directory, s->count, "o") >= sizeof object) return false;
    struct package_file *native = &s->files[s->count - 1];
    native->generated = strdup(path);
    native->object = strdup(object);
    native->state = READY;
    return native->generated && native->object;
}

bool next_package_object(struct package_sources *s, char **input, char **object, bool *standard) {
    while (s->compiled < s->count) {
        struct package_file *file = &s->files[s->compiled++];
        if (!file->generated) continue;
        *input = file->generated;
        *object = file->object;
        *standard = file->scope == ZEN_IMPORT_STD;
        return true;
    }
    return false;
}

size_t package_objects(const struct package_sources *s, char **out) {
    size_t n = 0;
    if (s) for (size_t i = 0; i < s->count; ++i) {
        if (!s->files[i].object) continue;
        if (out) out[n] = s->files[i].object;
        ++n;
    }
    return n;
}
