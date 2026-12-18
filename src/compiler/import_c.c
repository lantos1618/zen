#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif

#include "import_c.h"
#include "zen_host_tools.h"
#include "driver.h"

#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char usage[] =
    "usage: zen import-c <header> <symbol>... -o <module.z> [--pkg=<name>] [-- CFLAGS...]\n";
static const char package_option[] = "--pkg=";
static const char names[] = "_ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
static const char header_chars[] = "_ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789./-";
static const char error_signature[] = "zen import-c: %.*s in %s is missing or has an unsupported C type\n";
static const char error_bindings[] = "zen import-c: cannot generate bindings for %s\n";
static const char probe_start[] =
    "#include %c%s%c\n"
    "#if __CHAR_BIT__ != 8 || __SIZEOF_SHORT__ != 2 || __SIZEOF_INT__ != 4 || "
    "__SIZEOF_LONG__ != 8 || __SIZEOF_LONG_LONG__ != 8 || __SIZEOF_POINTER__ != 8\n"
    "#error zen import-c requires an LP64 target\n#endif\n";
static const char probe_line[] = "#ifdef %s\nextern __typeof__(%s) __zen_import_%s;\n#endif\n";
static const char ast_function[] = "FunctionDecl ";
static const char ast_record[] = "RecordDecl ";
static const char ast_typedef[] = "TypedefDecl ";
static const char ast_field[] = "FieldDecl ";
static const char layout_union[] = "| union ";
static const char layout_size[] = "| [sizeof=";

struct zen_record_generic_6_DynVec_r15_SystemAllocator zen_c_import_text(
    struct zen_slice_u8 header, struct zen_slice_u8 selections, struct zen_slice_u8 declarations, bool public_interface);

struct request {
    char *header, *source, *package;
    char **symbols, **flags;
    size_t count, flag_count;
};

static bool parse_request(struct request *req, int argc, char **argv) {
    if (!argc || !*argv[0] || argv[0][strspn(argv[0], header_chars)]) return false;
    req->header = argv[0];
    req->symbols = argv + 1;
    for (int i = 1; i < argc; ++i) {
        char *word = argv[i];
        if (!strcmp(word, "--")) {
            req->flags = argv + i + 1;
            req->flag_count = (size_t)(argc - i - 1);
            break;
        }
        if (!strcmp(word, "-o") && !req->source && i + 1 < argc) {
            req->source = argv[++i];
            continue;
        }
        if (!strncmp(word, package_option, sizeof package_option - 1) && !req->package) {
            req->package = word + sizeof package_option - 1;
            continue;
        }
        if (!*word || isdigit((unsigned char)*word) || word[strspn(word, names)]) return false;
        for (size_t j = 0; j < req->count; ++j) if (!strcmp(req->symbols[j], word)) return false;
        req->symbols[req->count++] = word;
    }
    const char *suffix = req->source ? strrchr(req->source, '.') : NULL;
    return req->count && suffix && suffix != req->source && !strcmp(suffix, ".z");
}

static FILE *clang_input(const struct request *req, char **cflags, FILE *input, char *path) {
    char *options[] = {"-x", "c", "-std=c11", "-fsyntax-only", "-fno-color-diagnostics"};
    char *dump[] = {"-Xclang", "-fdump-record-layouts-complete", "-Xclang", "-ast-dump"};
    size_t n = 0;
    while (cflags && cflags[n]) ++n;
    char **args = calloc(3 + n + req->flag_count + (sizeof options + sizeof dump) / sizeof(char *), sizeof *args);
    if (!args) return NULL;
    args[0] = host_tool("CLANG", "clang");
    if (n) memcpy(args + 1, cflags, n * sizeof *args);
    if (req->flag_count) memcpy(args + 1 + n, req->flags, req->flag_count * sizeof *args);
    n += 1 + req->flag_count;
    for (size_t i = 0; i < sizeof options / sizeof *options; ++i) args[n++] = options[i];
    if (input) for (size_t i = 0; i < sizeof dump / sizeof *dump; ++i) args[n++] = dump[i];
    args[n] = path;
    FILE *result = capture_tool(args, input);
    free(args);
    return result;
}

// Only macros need synthetic declarations. Other selections can be C
// declarations or Zen types generated from the selected function prototypes.
static FILE *inspect(const struct request *req, char **cflags) {
    FILE *input = tmpfile();
    if (!input) { perror("tmpfile"); return NULL; }
    // Manifest bindings must look in the declared include directories
    // before any similarly named header in the caller's working directory.
    fprintf(input, probe_start, req->source ? '"' : '<', req->header, req->source ? '"' : '>');
    for (size_t i = 0; i < req->count; ++i) {
        const char *name = req->symbols[i];
        fprintf(input, probe_line, name, name, name);
    }
    FILE *ast = ferror(input) || fseek(input, 0, SEEK_SET) ? NULL : clang_input(req, cflags, input, "-");
    fclose(input);
    return ast;
}

// Check the pair in Zen and let Clang validate the C emitter's _Generic
// assertions against the actual header before either file becomes visible.
static bool validate(const struct request *req, char **cflags, const char *source, const char *header) {
    struct output_file c = {.path = req->source, .fresh = true};
    const int fd = open_output(&c);
    if (fd < 0) return false;
    struct compiler_options options = {
        .output = zen_default_output(), .build = zen_compiler_build(), .input = source, .header = header,
        .destination.path = c.temporary_path
    };
    FILE *result = close_output(&c, fd) && !compile_one(options) ? clang_input(req, cflags, NULL, c.temporary_path) : NULL;
    if (result) fclose(result);
    discard_output(c, false);
    return result != NULL;
}

// Retain file-scope declarations and the record subtrees. Clang indents
// each level by two characters. Preserve the depth without its tree art.
static bool branch(const char *line) {
    return (line[0] == '|' || line[0] == '`') && line[1] == '-';
}

static struct zen_slice_u8 declarations(char *dump) {
    char *out = dump;
    bool record = false, layout = false;
    for (char *line = dump; *line;) {
        char *end = strchr(line, '\n');
        if (!end) break;
        char *start = NULL;
        // Keep union size and alignment from the same target as the AST.
        // The field list alone cannot account for padding or alignment.
        char *bar = line;
        while (bar < end && *bar == ' ') ++bar;
        if (bar < end && *bar == '0') ++bar;
        while (bar < end && *bar == ' ') ++bar;
        if (!strncmp(bar, layout_union, sizeof layout_union - 1)) {
            start = bar + 2;
            memmove(out, start, end - start);
            out += end - start;
            *out++ = ' ';
            start = NULL;
            layout = true;
        } else if (layout && !strncmp(bar, layout_size, sizeof layout_size - 1)) {
            start = bar + 2;
            layout = false;
        } else if (branch(line)) {
            record = !strncmp(line + 2, ast_record, sizeof ast_record - 1);
            if (record || !strncmp(line + 2, ast_function, sizeof ast_function - 1) ||
                !strncmp(line + 2, ast_typedef, sizeof ast_typedef - 1)) start = line + 2;
        } else if (record) {
            char *node = line + 2;
            while (node < end && !branch(node)) node += 2;
            if (node < end && (!strncmp(node + 2, ast_field, sizeof ast_field - 1) ||
                               !strncmp(node + 2, ast_record, sizeof ast_record - 1))) {
                size_t depth = (size_t)(node - line) / 2;
                memset(out, '+', depth);
                out += depth;
                start = node + 2;
            }
        }
        line = end + 1;
        if (!start) continue;
        memmove(out, start, line - start);
        out += line - start;
    }
    return (struct zen_slice_u8){(const uint8_t *)dump, (size_t)(out - dump)};
}

static char *selections(const struct request *req) {
    size_t size = 1;
    for (size_t i = 0; i < req->count; ++i) {
        size_t length = strlen(req->symbols[i]);
        if (length >= SIZE_MAX - size) return NULL;
        size += length + 1;
    }
    char *list = malloc(size);
    if (!list) return NULL;
    char *out = list;
    for (size_t i = 0; i < req->count; ++i) {
        size_t length = strlen(req->symbols[i]);
        memcpy(out, req->symbols[i], length);
        out += length;
        *out++ = '\n';
    }
    *out = 0;
    return list;
}

static bool emit_import(const char *header, struct zen_slice_u8 selected, struct zen_slice_u8 ast,
                        bool public_interface, int fd) {
    struct zen_record_Artifact output = {zen_c_import_text(argument(header), selected, ast, public_interface)};
    struct zen_slice_u8 text = vector_bytes(&output.field_bytes);
    if (text.len && text.bytes[0] != '!') return !zen_artifact_flush(output, (size_t)fd).present;
    if (text.len > 1 && text.len - 1 <= INT_MAX)
        fprintf(stderr, error_signature, (int)(text.len - 1), (const char *)text.bytes + 1, header);
    else fprintf(stderr, error_bindings, header);
    zen_artifact_release(output);
    return false;
}

static bool generate(const struct request *req, FILE *ast, int source, int header) {
    char *list = selections(req), *dump = NULL;
    size_t capacity = 0;
    bool ok = list && getdelim(&dump, &capacity, '\0', ast) >= 0 && feof(ast) && !ferror(ast);
    if (ok) {
        struct zen_slice_u8 selected = argument(list), types = declarations(dump);
        ok = emit_import(req->header, selected, types, false, source) &&
             emit_import(req->header, selected, types, true, header);
    } else fprintf(stderr, error_bindings, req->header);
    free(list);
    free(dump);
    return ok;
}

// A library may serve several consumers. Rewrite the same interface inode
// so existing links in their private interface directories remain valid.
bool import_c_bindings(char *binding_header, const char *source, const char *header, const char *generated,
                       char **symbols, size_t count, char **includes, struct zen_record_BuildOptions build) {
    struct request req = {.header = binding_header, .symbols = symbols, .count = count};
    FILE *ast = inspect(&req, includes);
    if (!ast) return false;
    FILE *body = fopen(source, "w"), *api = fopen(header, "w");
    bool ok = body && api && generate(&req, ast, fileno(body), fileno(api));
    if (body && fclose(body)) ok = false;
    if (api && fclose(api)) ok = false;
    fclose(ast);
    struct compiler_options options = {
        .output = zen_default_output(), .build = build, .input = source, .header = header,
        .destination.path = generated
    };
    return ok && !compile_one(options);
}

int import_c_command(int argc, char **argv) {
    struct request req = {0};
    if (!parse_request(&req, argc, argv)) { fputs(usage, stderr); return 1; }
    const size_t length = strlen(req.source) + 2;
    char *path = malloc(length);
    if (!path) return 1;
    snprintf(path, length, "%sh", req.source);
    struct output_file source = {.path = req.source}, header = {.path = path};
    struct c_package pkg = {0};
    bool ok = prepare_output(&source, true) && prepare_output(&header, true) &&
        discover_c_packages(&pkg, (char *[]){req.package, NULL});
    FILE *ast = ok ? inspect(&req, pkg.cflags) : NULL;
    ok = false;
    if (ast) {
        int a = open_output(&source), b = open_output(&header);
        ok = a >= 0 && b >= 0 && generate(&req, ast, a, b);
        if (a >= 0 && !close_output(&source, a)) ok = false;
        if (b >= 0 && !close_output(&header, b)) ok = false;
        fclose(ast);
        if (ok) ok = validate(&req, pkg.cflags, source.temporary_path, header.temporary_path) &&
                     publish_output(&source) && publish_output(&header);
    }
    release_c_package(&pkg);
    discard_output(source, !ok);
    discard_output(header, !ok);
    free(path);
    return ok ? 0 : 1;
}
