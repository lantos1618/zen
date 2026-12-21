#define _POSIX_C_SOURCE 200809L

#include "main.hpp"
#include "zen_host_file.h"
#include "zen_host_parse.h"

#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

struct file_identity {
    dev_t device;
    ino_t inode;
    bool known;
};

struct output_file {
    const char *path;
    char *temporary_path;
    struct file_identity identity;
};

struct parsed_source {
    uint8_t *bytes;
    size_t length;
    uint8_t *snapshot;
    size_t snapshot_length;
    struct file_identity identity;
};

static const char interface_extension[] = ".zh";
static const char implementation_extension[] = ".z";
static const char interface_catalog_name[] = "interface catalog";
static const char source_input[] = "source";
static const char adjacent_input[] = "automatically discovered header";
static const char explicit_input[] = "explicit header";
static const char usage[] =
    "usage: zen-compiler [--emit=c|ir] [input.z] [-o output] [--header own.zh]\n"
    "                    [--interfaces directory]\n"
    "       omit input.z to read stdin\n";

struct compiler_options {
    struct zen_variant_CompileOutput output;
    struct output_file destination;
    const char *input;
    const char *header;
    const char *directory;
};

static bool same_file(struct file_identity first, struct file_identity second) {
    return first.known && second.known && first.device == second.device && first.inode == second.inode;
}

static bool check_destination(struct output_file *output) {
    if (!output->path) return true;
    struct stat info;
    if (stat(output->path, &info) == 0) {
        if (S_ISREG(info.st_mode)) {
            output->identity = (struct file_identity){info.st_dev, info.st_ino, true};
            return true;
        }
        fprintf(stderr, "zen-compiler: output is not a regular file: %s\n", output->path);
        return false;
    }
    if (errno == ENOENT) return true;
    fprintf(stderr, "zen-compiler: could not inspect output %s: %s\n", output->path, strerror(errno));
    return false;
}

// Let write(2) report EFBIG so finish_output can remove an incomplete file.
static void file_limit(int signum) { (void)signum; }

static bool prepare_writes(void) {
    struct sigaction current;
    if (sigaction(SIGXFSZ, NULL, &current) != 0) return false;
    if (current.sa_handler != SIG_DFL) return true;
    struct sigaction action = { .sa_handler = file_limit };
    sigemptyset(&action.sa_mask);
    return sigaction(SIGXFSZ, &action, NULL) == 0;
}

static int open_output(struct output_file *output) {
    if (!output->path) return STDOUT_FILENO;
    static const char template[] = ".zen-output.XXXXXX";
    const char *slash = strrchr(output->path, '/');
    const size_t directory_length = slash ? (size_t)(slash + 1 - output->path) : 0;
    char *temporary = directory_length <= SIZE_MAX - sizeof(template) ? malloc(directory_length + sizeof(template)) : NULL;
    if (!temporary) {
        fprintf(stderr, "zen-compiler: could not allocate a temporary output path for %s\n", output->path);
        return -1;
    }
    memcpy(temporary, output->path, directory_length);
    memcpy(temporary + directory_length, template, sizeof(template));
    const int fd = mkstemp(temporary);
    if (fd < 0) {
        fprintf(stderr, "zen-compiler: could not open output %s: %s\n", output->path, strerror(errno));
        free(temporary);
        return -1;
    }
    output->temporary_path = temporary;
    return fd;
}

static bool finish_output(struct output_file output, int fd, bool compiled) {
    if (!output.temporary_path) return compiled;
    bool published = false;
    if (close(fd) != 0 && compiled) {
        fprintf(stderr, "zen-compiler: could not close output %s: %s\n", output.path, strerror(errno));
    } else if (compiled) {
        published = rename(output.temporary_path, output.path) == 0;
        if (!published) fprintf(stderr, "zen-compiler: could not publish output %s: %s\n", output.path, strerror(errno));
    }
    if (!published) unlink(output.temporary_path);
    free(output.temporary_path);
    return published;
}

static bool read_source(FILE *input, uint8_t **source, size_t *length) {
    size_t capacity = 4096;
    for (;;) {
        uint8_t *extended = realloc(*source, capacity);
        if (!extended) return false;
        *source = extended;
        *length += fread(extended + *length, 1, capacity - *length, input);
        if (ferror(input)) return false;
        if (feof(input)) return true;
        if (capacity == UINT32_MAX) return fgetc(input) == EOF && feof(input) && !ferror(input);
        capacity = capacity > UINT32_MAX / 2 ? UINT32_MAX : capacity * 2;
    }
}

static bool parse_source(FILE *input, const char *path, const struct output_file *output,
                         struct parsed_source *parsed, const char *role) {
    if (same_file(output->identity, parsed->identity)) {
        fprintf(stderr, "zen-compiler: output would overwrite the %s: %s\n", role, output->path);
        return false;
    }
    if (!read_source(input, &parsed->bytes, &parsed->length)) {
        fprintf(stderr, "zen-compiler: could not read %s\n", path);
        return false;
    }
    parsed->snapshot = malloc(ZEN_CST_MAX_BYTES);
    if (!parsed->snapshot) {
        fputs("zen-compiler: could not allocate a CST snapshot\n", stderr);
        return false;
    }
    const struct zen_cst_result snapshot = zen_host_snapshot_cst_checked(parsed->bytes, parsed->length, parsed->length,
                                                                        parsed->snapshot, ZEN_CST_MAX_BYTES);
    switch (snapshot.status) {
    case ZEN_CST_COPIED:
        parsed->snapshot_length = snapshot.byte_count;
        return true;
    case ZEN_CST_INVALID_SYNTAX:
        fprintf(stderr, "%s:%" PRIu32 "-%" PRIu32 ": invalid Zen syntax\n", path, snapshot.error_begin, snapshot.error_end);
        break;
    case ZEN_CST_CAPACITY_EXCEEDED:
        fprintf(stderr, "%s: CST snapshot exceeds compiler capacity\n", path);
        break;
    case ZEN_CST_FAILED:
        fprintf(stderr, "zen-compiler: could not parse %s into a CST snapshot\n", path);
        break;
    }
    return false;
}

static struct file_identity identify_file(FILE *input) {
    struct stat info;
    if (fstat(fileno(input), &info) == 0 && S_ISREG(info.st_mode)) {
        return (struct file_identity){info.st_dev, info.st_ino, true};
    }
    return (struct file_identity){0};
}

static void release_source(struct parsed_source parsed) {
    free(parsed.snapshot);
    free(parsed.bytes);
}

static struct zen_slice_u8 interface_name(const char *path) {
    const char *start = strrchr(path, '/');
    start = start ? start + 1 : path;
    const size_t length = strlen(start);
    const size_t extension = sizeof(interface_extension) - 1;
    if (length <= extension || strcmp(start + length - extension, interface_extension) != 0) {
        return (struct zen_slice_u8){NULL, 0};
    }
    return (struct zen_slice_u8){(const uint8_t *)start, length - extension};
}

static bool read_path(const char *path, const struct output_file *output, struct parsed_source *parsed, const char *role) {
    FILE *input = fopen(path, "rb");
    if (!input) {
        fprintf(stderr, "zen-compiler: could not open %s\n", path);
        return false;
    }
    parsed->identity = identify_file(input);
    const bool ok = parse_source(input, path, output, parsed, role);
    fclose(input);
    return ok;
}

static bool parse_options(int argc, char **argv, struct compiler_options *options) {
    for (int index = 1; index < argc; ++index) {
        const char *argument = argv[index];
        const bool emit_ir = strcmp(argument, "--emit=ir") == 0;
        if (emit_ir || strcmp(argument, "--emit=c") == 0) {
            options->output.tag = emit_ir ? ZEN_OUTPUT_IR : ZEN_OUTPUT_C;
            continue;
        }
        if (argument[0] != '-') {
            if (options->input) return false;
            options->input = argument;
            continue;
        }

        if (++index == argc) return false;
        const char *path = argv[index];
        if (strcmp(argument, "-o") == 0) {
            if (options->destination.path || !*path) return false;
            options->destination.path = path;
            continue;
        }
        if (strcmp(argument, "--interfaces") == 0) {
            if (options->directory) return false;
            options->directory = path;
        } else if (strcmp(argument, "--header") == 0) {
            if (options->header) return false;
            if (interface_name(path).len == 0) {
                fputs("zen-compiler: expected a .zh interface path\n", stderr);
                return false;
            }
            options->header = path;
        } else {
            return false;
        }
    }
    return true;
}

static bool adjacent_header(const char *input, char **header) {
    const char *name = strrchr(input, '/');
    const char *extension = strrchr(name ? name + 1 : input, '.');
    if (!extension || strcmp(extension, implementation_extension) != 0) return true;
    const size_t stem = (size_t)(extension - input);
    char *path = malloc(stem + sizeof(interface_extension));
    if (!path) return false;
    memcpy(path, input, stem);
    memcpy(path + stem, interface_extension, sizeof(interface_extension));
    struct stat file;
    if (stat(path, &file) == 0 && S_ISREG(file.st_mode)) *header = path;
    else free(path);
    return true;
}

static uint32_t read_le(const uint8_t *bytes, size_t width) {
    uint32_t value = 0;
    for (size_t i = 0; i < width; ++i) value |= (uint32_t)bytes[i] << (i * 8);
    return value;
}

static void write_le(uint8_t *bytes, size_t width, uint32_t value) {
    for (size_t i = 0; i < width; ++i) bytes[i] = (uint8_t)(value >> (i * 8));
}

static bool append_interface(struct parsed_source *catalog, struct zen_slice_u8 name,
                             const struct parsed_source *file) {
    const size_t row_width = ZEN_CST_ROW_BYTES;
    if (file->snapshot_length > ZEN_CST_MAX_BYTES - catalog->snapshot_length ||
        name.len > UINT32_MAX - catalog->length ||
        file->length > UINT32_MAX - catalog->length - name.len) return false;

    const size_t text_start = catalog->length + name.len;
    const size_t text_end = text_start + file->length;
    uint8_t *bytes = realloc(catalog->bytes, text_end);
    if (!bytes) return false;
    catalog->bytes = bytes;
    memcpy(bytes + catalog->length, name.bytes, name.len);
    memcpy(bytes + text_start, file->bytes, file->length);

    // The boundary carries the module name in its source span. Each parsed root is omitted.
    uint8_t *boundary = catalog->snapshot + catalog->snapshot_length;
    memset(boundary, 0, row_width);
    boundary[0] = ZEN_CST_INTERFACE_BOUNDARY;
    write_le(boundary + ZEN_CST_BEGIN_OFFSET, sizeof(uint32_t), (uint32_t)catalog->length);
    write_le(boundary + ZEN_CST_END_OFFSET, sizeof(uint32_t), (uint32_t)text_start);
    const uint32_t row_base = (uint32_t)(catalog->snapshot_length / row_width);
    for (size_t offset = row_width; offset < file->snapshot_length; offset += row_width) {
        uint8_t *row = boundary + offset;
        memcpy(row, file->snapshot + offset, row_width);
        const uint32_t parent = read_le(row + ZEN_CST_PARENT_OFFSET, sizeof(uint16_t));
        const uint32_t begin = read_le(row + ZEN_CST_BEGIN_OFFSET, sizeof(uint32_t));
        const uint32_t end = read_le(row + ZEN_CST_END_OFFSET, sizeof(uint32_t));
        if (parent) write_le(row + ZEN_CST_PARENT_OFFSET, sizeof(uint16_t), parent + row_base);
        write_le(row + ZEN_CST_BEGIN_OFFSET, sizeof(uint32_t), (uint32_t)text_start + begin);
        write_le(row + ZEN_CST_END_OFFSET, sizeof(uint32_t), (uint32_t)text_start + end);
    }
    catalog->length = text_end;
    catalog->snapshot_length += file->snapshot_length;
    write_le(catalog->snapshot + ZEN_CST_END_OFFSET, sizeof(uint32_t), (uint32_t)text_end);
    return true;
}

static bool start_interface_catalog(struct parsed_source *catalog) {
    catalog->snapshot = malloc(ZEN_CST_MAX_BYTES);
    if (!catalog->snapshot) {
        fputs("zen-compiler: could not allocate the interface CST catalog\n", stderr);
        return false;
    }
    catalog->snapshot_length = ZEN_CST_ROW_BYTES;
    memset(catalog->snapshot, 0, ZEN_CST_ROW_BYTES);
    return true;
}

enum interface_state { INTERFACE_LOADING, INTERFACE_LOADED };

struct interface_entry {
    struct interface_entry *next;
    char *path;
    struct file_identity identity;
    enum interface_state state;
};

struct interface_loader {
    struct parsed_source *catalog;
    const char *directory;
    const struct output_file *output;
    struct file_identity own_header;
    struct interface_entry *entries;
    size_t reserved_cst_bytes;
};

struct import_request {
    const char *path;
    struct file_identity identity;
    struct zen_record_Span span;
};

static char *module_path(const char *directory, struct zen_slice_u8 name) {
    const size_t dir_length = strlen(directory);
    const bool slash = dir_length != 0 && directory[dir_length - 1] != '/';
    if (dir_length > SIZE_MAX - slash - sizeof(interface_extension) ||
        name.len > SIZE_MAX - dir_length - slash - sizeof(interface_extension)) return NULL;
    const size_t start = dir_length + slash;
    char *path = malloc(start + name.len + sizeof(interface_extension));
    if (!path) return NULL;
    memcpy(path, directory, dir_length);
    if (slash) path[dir_length] = '/';
    memcpy(path + start, name.bytes, name.len);
    memcpy(path + start + name.len, interface_extension, sizeof(interface_extension));
    return path;
}

static bool import_failed(struct import_request request, const char *message, const char *target) {
    fprintf(stderr, "%s:%zu-%zu: %s", request.path, request.span.field_begin, request.span.field_end, message);
    if (target) fprintf(stderr, " %s", target);
    fputc('\n', stderr);
    return false;
}

static bool discover_imports(struct interface_loader *loader, const char *requester,
                             const struct parsed_source *source);

static bool self_import(const struct interface_loader *loader, struct import_request request, struct file_identity target) {
    return same_file(request.identity, target) || same_file(loader->own_header, target);
}

static bool check_interface_target(const struct interface_loader *loader, const struct interface_entry *entry,
                                   struct import_request request) {
    if (self_import(loader, request, entry->identity)) {
        return import_failed(request, "module cannot import itself", NULL);
    }
    for (const struct interface_entry *ancestor = entry->next; ancestor; ancestor = ancestor->next) {
        if (ancestor->state == INTERFACE_LOADING && same_file(ancestor->identity, entry->identity)) {
            return import_failed(request, "cyclic interface import through", entry->path);
        }
    }
    return true;
}

static bool load_interface(struct interface_loader *loader, struct interface_entry *entry, struct import_request request) {
    FILE *input = fopen(entry->path, "rb");
    if (!input) return import_failed(request, "could not open interface", entry->path);

    struct parsed_source source = {0};
    entry->identity = identify_file(input);
    source.identity = entry->identity;
    bool loaded = false;
    const bool parsed = check_interface_target(loader, entry, request) &&
        parse_source(input, entry->path, loader->output, &source, source_input);
    fclose(input);
    if (!parsed) goto release;

    if (source.snapshot_length > ZEN_CST_MAX_BYTES - loader->reserved_cst_bytes) {
        fprintf(stderr, "zen-compiler: could not add %s to the interface catalog\n", entry->path);
        goto release;
    }
    // Count active ancestors too, since their rows will be appended after their dependencies.
    loader->reserved_cst_bytes += source.snapshot_length;
    if (!discover_imports(loader, entry->path, &source)) goto release;
    loaded = append_interface(loader->catalog, interface_name(entry->path), &source);
    if (!loaded) fprintf(stderr, "zen-compiler: could not add %s to the interface catalog\n", entry->path);
    else entry->state = INTERFACE_LOADED;

release:
    release_source(source);
    return loaded;
}

static bool discover_interface(struct interface_loader *loader, const char *requester,
                               const struct parsed_source *source, struct zen_record_SourceImport imported) {
    const struct zen_record_Span span = imported.field_module;
    const struct import_request request = {requester, source->identity, span};
    if (!imported.field_sibling || span.field_end <= span.field_begin || source->length < span.field_end) {
        return import_failed(request, "bootstrap imports require a sibling module name", NULL);
    }
    const struct zen_slice_u8 name = {source->bytes + span.field_begin, span.field_end - span.field_begin};
    char *path = module_path(loader->directory, name);
    if (!path) {
        fputs("zen-compiler: could not allocate an interface path\n", stderr);
        return false;
    }
    for (const struct interface_entry *entry = loader->entries; entry; entry = entry->next) {
        if (strcmp(entry->path, path) != 0) continue;
        free(path);
        if (self_import(loader, request, entry->identity)) return import_failed(request, "module cannot import itself", NULL);
        if (entry->state == INTERFACE_LOADING) return import_failed(request, "cyclic interface import through", entry->path);
        return true;
    }

    struct interface_entry *entry = malloc(sizeof(*entry));
    if (!entry) {
        fputs("zen-compiler: could not allocate an interface entry\n", stderr);
        free(path);
        return false;
    }
    *entry = (struct interface_entry){.next = loader->entries, .path = path, .state = INTERFACE_LOADING};
    loader->entries = entry;
    return load_interface(loader, entry, request);
}

static bool discover_imports(struct interface_loader *loader, const char *requester,
                             const struct parsed_source *source) {
    const struct zen_slice_u8 cst = {source->snapshot, source->snapshot_length};
    size_t offset = ZEN_CST_ROW_BYTES;
    while (offset < cst.len) {
        const struct zen_res_record_SourceImport imported = zen_next_source_import(cst, offset);
        if (!imported.present) return true;
        if (!discover_interface(loader, requester, source, imported.value)) return false;
        offset = imported.value.field_next;
    }
    return true;
}

static bool discover_catalog(const struct compiler_options *options, const struct parsed_source *source,
                             const struct parsed_source *header, struct parsed_source *catalog) {
    if (!start_interface_catalog(catalog)) return false;
    struct interface_loader loader = {catalog, options->directory, &options->destination, header->identity, NULL, ZEN_CST_ROW_BYTES};
    const bool ok = discover_imports(&loader, options->input ? options->input : source_input, source) &&
        discover_imports(&loader, options->header, header);
    while (loader.entries) {
        struct interface_entry *entry = loader.entries;
        loader.entries = entry->next;
        free(entry->path);
        free(entry);
    }
    return ok;
}

static char *interface_error_path(const char *directory, const struct parsed_source *catalog,
                                  struct zen_record_Span *span) {
    if (!directory) return NULL;
    const struct zen_slice_u8 rows = {catalog->snapshot, catalog->snapshot_length};
    const struct zen_res_record_Span module = zen_catalog_error_module(rows, *span);
    if (!module.present) return NULL;
    const size_t name_begin = module.value.field_begin;
    const size_t source_begin = module.value.field_end;

    const struct zen_slice_u8 name = {catalog->bytes + name_begin, source_begin - name_begin};
    char *path = module_path(directory, name);
    if (!path) return NULL;
    span->field_begin -= source_begin;
    span->field_end -= source_begin;
    return path;
}

static void report_compile_error(const struct compiler_options *options, const struct parsed_source *catalog,
                                 struct zen_record_CompileError error) {
    struct zen_record_Span span = {error.field_begin, error.field_end};
    char *discovered_path = NULL;
    const char *path = options->input;
    switch (error.field_source.tag) {
    case ZEN_DIAGNOSTIC_HEADER:
        path = options->header;
        break;
    case ZEN_DIAGNOSTIC_INTERFACE:
        discovered_path = interface_error_path(options->directory, catalog, &span);
        path = discovered_path ? discovered_path : interface_catalog_name;
        break;
    case ZEN_DIAGNOSTIC_INPUT:
        break;
    }
    if (path) fprintf(stderr, "%s:", path);
    const struct zen_slice_u8 message = zen_diagnostic_message(error.field_code);
    fprintf(stderr, "%zu-%zu: %.*s\n", span.field_begin, span.field_end, (int)message.len, (const char *)message.bytes);
    free(discovered_path);
}

int main(int argc, char **argv) {
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        fputs(usage, stdout);
        return 0;
    }
    struct compiler_options options = {0};
    int status = 1;
    char *inferred_header = NULL;
    struct parsed_source source = {0}, interface = {0}, header = {0};
    if (!parse_options(argc, argv, &options)) {
        fputs(usage, stderr);
        goto release_inputs;
    }
    if (!check_destination(&options.destination)) goto release_inputs;
    if (!options.header && options.input) {
        if (!adjacent_header(options.input, &inferred_header)) {
            fputs("zen-compiler: could not allocate an adjacent header path\n", stderr);
            goto release_inputs;
        }
        options.header = inferred_header;
    }
    if (!options.input) source.identity = identify_file(stdin);
    const char *header_role = inferred_header ? adjacent_input : explicit_input;
    const bool source_loaded = options.input ? read_path(options.input, &options.destination, &source, source_input) :
        parse_source(stdin, source_input, &options.destination, &source, source_input);
    if (!source_loaded ||
        (options.header && !read_path(options.header, &options.destination, &header, header_role)) ||
        (options.directory && !discover_catalog(&options, &source, &header, &interface))) goto release_inputs;
    if (!prepare_writes()) {
        perror("zen-compiler: sigaction(SIGXFSZ)");
        goto release_inputs;
    }
    const int fd = open_output(&options.destination);
    if (fd < 0) goto release_inputs;
    const struct zen_slice_u8 bytes = {source.bytes, source.length};
    const struct zen_slice_u8 cst = {source.snapshot, source.snapshot_length};
    const struct zen_res_record_CompileError error = zen_compile_module_with_headers(fd, options.output, bytes, cst,
        (struct zen_slice_u8){interface.bytes, interface.length},
        (struct zen_slice_u8){interface.snapshot, interface.snapshot_length},
        (struct zen_slice_u8){header.bytes, header.length},
        (struct zen_slice_u8){header.snapshot, header.snapshot_length});
    const int write_error = zen_host_write_error();
    if (write_error) {
        fprintf(stderr, "zen-compiler: could not write output %s: %s\n",
                options.destination.path ? options.destination.path : "stdout", strerror(write_error));
    } else if (error.present) {
        report_compile_error(&options, &interface, error.value);
    }
    status = finish_output(options.destination, fd, !error.present && !write_error) ? 0 : 1;

release_inputs:
    release_source(header);
    release_source(interface);
    release_source(source);
    free(inferred_header);
    return status;
}
