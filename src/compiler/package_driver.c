#ifndef __APPLE__
#define _XOPEN_SOURCE 700
#endif

#include "package_driver.h"
#include "package_sources.h"
#include "zen_host_tools.h"
#include "native_driver.h"
#include "zen_host_git.h"
#include "zen_std.h"

#include <errno.h>
#include <ftw.h>
#include <limits.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static const char build_file[] = "build.z";
static const char git_file[] = "%s/.fetch-%zu.z";
static const char error_fetch[] = "%s: could not fetch pinned Git source %s\n";
static const char package_file[] = "Package.z";
static const char output_flag[] = "-o";
static const char target_flag[] = "--target", library_flag[] = "--pkg=";
static const char error_target[] = "unsupported package target '%s', host toolchain builds %s\n";
static const char separator[] = "--";
static const char default_output[] = "build";
static const char temp[] = "TMPDIR";
static char fallback_temp[] = "/tmp";
static const char join_path[] = "%s/%s";
static const char std_include[] = "-I%s/native";
static const char workspace[] = "zen-package.XXXXXX";
static const char cc[] = "CC", cxx[] = "CXX", ar[] = "AR";
static char fallback_cc[] = "cc", fallback_cxx[] = "c++", fallback_ar[] = "ar";
static const char error_plan[] = "%s: %.*s\n";
static const char error_args[] = "usage: zen-compiler build|test [directory|build.z|Package.z] [--target os_arch] [--pkg=name] [-o directory] [-- CFLAGS [-- LDFLAGS [-- CXXFLAGS]]]\n";
static const char error_input[] = "%s: invalid package input\n";
static const char error_native[] = "%s: duplicate native source in this target\n";
static const char error_tool[] = "%s: package command failed\n";
static const char error_native_flags[] = "NativeExecutable accepts relocatable objects and C flags only\n";
static const char error_workspace[] = "could not create package directory";

// Mirror the package.z plan ABI. Only this layer touches files and processes.
enum operation { INPUT, DIRECTORY, NATIVE, MKDIR, DEPENDENCY, EMIT, EXECUTABLE, INTERFACE,
                 CC_OBJECT, CXX_OBJECT, ARCHIVE, LINK, LINKXX, RUN, PROJECT, VENDOR, GIT, INDIRECT, BATCH, SYSTEM_LIBRARIES, NATIVE_LIBRARY };
struct zen_record_Action { size_t op, end; };
struct zen_variant_PackageProblem { uint32_t tag; };
struct zen_record_PackagePlan {
    struct zen_record_generic_6_DynVec_r15_SystemAllocator actions, words;
    struct zen_variant_PackageProblem error;
};

struct zen_record_BuildOptions zen_package_build(struct zen_slice_u8 target);
struct zen_record_PackagePlan zen_package_plan(struct zen_slice_u8 text, struct zen_slice_u8 rows,
    struct zen_slice_u8 root, struct zen_slice_u8 out, bool testing, bool external, struct zen_variant_TargetOs os);
struct zen_slice_u8 zen_package_message(struct zen_variant_PackageProblem error);
void zen_release_package_plan(struct zen_record_PackagePlan plan);

enum group { C_FLAGS, LINK_FLAGS, CXX_FLAGS, GROUP_COUNT };
struct flags { char **words; size_t count; };
struct tools {
    struct flags flags[GROUP_COUNT];
    struct zen_record_BuildOptions build;
    struct c_package library;
    char *cc, *cxx, *ar, *library_name;
    const char *root, *out, *cache;
    struct package_sources *sources;
    struct zen_record_PackagePlan packages;
    size_t git_index;
    bool fetched;
};

static bool manifest_plan(struct tools *tools, const char *manifest, bool testing, bool external);

static bool spawn(char **args) {
    pid_t pid;
    int error = posix_spawnp(&pid, *args, NULL, NULL, args, environ);
    if (error) { errno = error; perror(*args); return false; }
    int status;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) { perror(*args); return false; }
    }
    if (WIFEXITED(status) && !WEXITSTATUS(status)) return true;
    fprintf(stderr, error_tool, *args);
    return false;
}

static bool compile_module(struct tools *tools, enum operation op, char **args) {
    struct zen_slice_u8 prefix = {0};
    if (op == EXECUTABLE) prefix = argument(*args++);
    struct compiler_options options = {
        .preamble = prefix, .output = zen_default_output(), .build = tools->build, .extract_header = op == INTERFACE,
        .input = args[0], .directory = args[1], .destination.path = args[2], .header = args[3]
    };
    return compile_package_module(tools->sources, options);
}

static bool validate_inputs(enum operation op, char **args) {
    for (size_t i = 0; args[i]; ++i) {
        struct stat input;
        if (stat(args[i], &input) || !(op == DIRECTORY ? S_ISDIR(input.st_mode) : S_ISREG(input.st_mode))) {
            fprintf(stderr, error_input, args[i]);
            return false;
        }
        if (op == NATIVE) for (size_t j = 0; j < i; ++j) {
            struct stat previous;
            if (stat(args[j], &previous)) return false;
            if (input.st_dev == previous.st_dev && input.st_ino == previous.st_ino) {
                fprintf(stderr, error_native, args[i]);
                return false;
            }
        }
    }
    return true;
}

static bool fetch_package(struct tools *tools, char **args) {
    char path[PATH_MAX];
    if ((size_t)snprintf(path, sizeof path, git_file, tools->out, tools->git_index++) >= sizeof path) return false;
    if (!tools->fetched && !zen_fetch_package(path, args[1], args[2], args[3])) {
        fprintf(stderr, error_fetch, args[0], args[3]);
        return false;
    }
    return add_package(tools->sources, args[0], path);
}

static bool execute(struct tools *tools, enum operation op, char **args, size_t n) {
    switch (op) {
        case NATIVE_LIBRARY: return open_native_library(&tools->sources, args, n);
        case SYSTEM_LIBRARIES:
            release_c_package(&tools->library);
            // The first slot is reserved for the optional CLI package.
            if (tools->library_name) args[0] = tools->library_name;
            else ++args;
            return discover_c_packages(&tools->library, args);
        case BATCH:
            if (tools->library_name || tools->flags[LINK_FLAGS].count || tools->flags[CXX_FLAGS].count) {
                fputs(error_native_flags, stderr);
                return false;
            }
            return native_program(tools->build, tools->cache, tools->cc, tools->flags[C_FLAGS].words,
                                  tools->flags[C_FLAGS].count, args);
        case INPUT: case DIRECTORY: case NATIVE: return validate_inputs(op, args);
        case MKDIR: if (!mkdir(*args, 0700)) return true; break;
        case PROJECT:
            return open_sources(&tools->sources, args[0], args[1], args[2], args + 4) &&
                (!*args[3] || manifest_plan(tools, args[3], false, true));
        case GIT: return fetch_package(tools, args);
        case VENDOR: return validate_inputs(INPUT, args + 1) && add_package(tools->sources, args[0], args[1]);
        case DEPENDENCY: case INDIRECT:
            if (!link(args[0], args[1])) return add_dependency(tools->sources, args[0], args[1], op == DEPENDENCY);
            break;
        case EMIT: case EXECUTABLE: case INTERFACE: return compile_module(tools, op, args);
        case CC_OBJECT: {
            if (!spawn(args)) return false;
            // Reuse the compiler, global flags and C dialect. A consuming
            // project's include_dirs must never shadow standard headers.
            const size_t prefix = 2 + tools->flags[C_FLAGS].count;
            struct library_object *lib;
            while ((lib = next_library_object(tools->sources))) {
                char **command = calloc(prefix + lib->count + 5, sizeof *command);
                if (!command) return false;
                memcpy(command, args, prefix * sizeof *args);
                memcpy(command + prefix, lib->includes, lib->count * sizeof *args);
                char **tail = command + prefix + lib->count;
                tail[0] = args[n-4];
                tail[1] = lib->source;
                tail[2] = args[n-2];
                tail[3] = lib->object;
                bool ok = spawn(command);
                free(command);
                if (!ok) return false;
            }
            char include[PATH_MAX];
            bool standard;
            while (next_package_object(tools->sources, &args[n-3], &args[n-1], &standard)) {
                if (!standard) {
                    if (!spawn(args)) return false;
                    continue;
                }
                if ((size_t)snprintf(include, sizeof include, std_include, zen_std_root()) >= sizeof include)
                    return false;
                // The planner ends each command with "-c input -o object".
                char *command[prefix + 6];
                memcpy(command, args, prefix * sizeof *args);
                command[prefix] = include;
                memcpy(command + prefix + 1, args + n - 4, 5 * sizeof *args);
                if (!spawn(command)) return false;
            }
            return true;
        }
        case CXX_OBJECT: case ARCHIVE: case LINK: case LINKXX: case RUN: return spawn(args);
        default: return false;
    }
    perror(*args);
    return false;
}

static bool run_action(struct tools *tools, enum operation op, char *bytes, size_t len) {
    struct flags before = {0}, after = {0};
    if (op == CC_OBJECT || op == LINK) before = tools->flags[C_FLAGS];
    if (op == CXX_OBJECT) before = tools->flags[CXX_FLAGS];
    if (op == LINK || op == LINKXX) after = tools->flags[LINK_FLAGS];
    bool linking = op == LINK || op == LINKXX;
    bool compiling = op == CC_OBJECT || op == CXX_OBJECT;
    char **extra = linking ? tools->library.libs : compiling ? tools->library.cflags : NULL;
    size_t includes = compiling ? package_includes(tools->sources, NULL) : 0;
    size_t count = before.count + after.count + includes + 2;
    if (extra) for (size_t i = 0; extra[i]; ++i) ++count;
    if (linking) count += package_objects(tools->sources, NULL) + package_libraries(tools->sources, NULL);
    for (size_t i = 0; i < len; ++i) count += !bytes[i];
    char **args = calloc(count, sizeof *args);
    if (!args) return false;
    size_t n = 0;
    if (op == CC_OBJECT || op == LINK) args[n++] = tools->cc;
    if (op == CXX_OBJECT || op == LINKXX) args[n++] = tools->cxx;
    if (op == ARCHIVE) args[n++] = tools->ar;
    for (size_t i = 0; i < before.count; ++i) args[n++] = before.words[i];
    // The leading dialect flag also applies to standard objects. Keep
    // package-specific include paths out of that shared prefix.
    if (compiling && (extra || includes)) {
        args[n++] = bytes;
        size_t first = strlen(bytes) + 1;
        bytes += first;
        len -= first;
        if (includes) n += package_includes(tools->sources, args + n);
        if (extra) for (size_t i = 0; extra[i]; ++i) args[n++] = extra[i];
    }
    if (linking) n += package_objects(tools->sources, args + n);
    for (size_t i = 0; i < len; i += strlen(bytes + i) + 1) args[n++] = bytes + i;
    if (linking) n += package_libraries(tools->sources, args + n);
    for (size_t i = 0; i < after.count; ++i) args[n++] = after.words[i];
    if (extra && linking) for (size_t i = 0; extra[i]; ++i) args[n++] = extra[i];
    bool ok = execute(tools, op, args, n);
    free(args);
    return ok;
}

static bool run_plan(struct tools *tools, struct zen_record_PackagePlan *plan) {
    struct zen_slice_u8 actions = vector_bytes(&plan->actions), words = vector_bytes(&plan->words);
    size_t start = 0;
    if (actions.len % sizeof(struct zen_record_Action)) return false;
    for (size_t i = 0; i < actions.len; i += sizeof(struct zen_record_Action)) {
        struct zen_record_Action step;
        memcpy(&step, actions.bytes + i, sizeof step);
        if (step.end <= start || step.end > words.len || words.bytes[step.end - 1]) return false;
        if (!run_action(tools, step.op, (char *)words.bytes + start, step.end - start)) return false;
        start = step.end;
    }
    return true;
}

static bool manifest_plan(struct tools *tools, const char *manifest, bool testing, bool external) {
    // A build reads packages.z once. Replay the same immutable bindings
    // for each opted-in target, with one fetched file per Git declaration.
    if (external) {
        tools->git_index = 0;
        if (tools->fetched) return run_plan(tools, &tools->packages);
    }
    bool ok = false;
    struct compiler_options options = {0};
    struct module_input input = {0};
    if (load_input(&options, &input, manifest, STANDALONE_SOURCE)) {
        struct zen_record_PackagePlan plan = zen_package_plan(text_of(&input.source), snapshot_of(&input.source),
                                                              argument(tools->root), argument(tools->out), testing, external, tools->build.field_target_os);
        struct zen_slice_u8 error = zen_package_message(plan.error);
        if (error.len) fprintf(stderr, error_plan, manifest, (int)error.len, error.bytes);
        else ok = run_plan(tools, &plan);
        if (external && ok) {
            tools->packages = plan;
            tools->fetched = true;
        } else zen_release_package_plan(plan);
    }
    release_input(input);
    return ok;
}

static bool join(char *path, const char *parent, const char *name) {
    int n = snprintf(path, PATH_MAX, join_path, parent, name);
    if (n >= 0 && n < PATH_MAX) return true;
    errno = ENAMETOOLONG;
    return false;
}

static bool make_workspace(char *path, const char *base) {
    char root[PATH_MAX];
    size_t length = strlen(base);
    if (!length || length >= sizeof root) { errno = ENAMETOOLONG; return false; }
    memcpy(root, base, length + 1);
    for (char *p = root + 1; ; ++p) {
        if (*p && *p != '/') continue;
        char c = *p;
        *p = 0;
        if (mkdir(root, 0755) && errno != EEXIST) return false;
        if (!c) break;
        *p = c;
    }
    return realpath(base, root) && join(path, root, workspace) && mkdtemp(path);
}

static int remove_output(const char *path, const struct stat *st, int type, struct FTW *info) {
    (void)st; (void)type; (void)info;
    return remove(path);
}

int run_package(int argc, char **argv, bool testing) {
    const char *manifest = NULL, *out = NULL, *target = NULL;
    char *library = NULL;
    int i = 2;
    for (; i < argc && strcmp(argv[i], separator); ++i) {
        if (!strcmp(argv[i], output_flag) && !out && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], target_flag) && !target && i + 1 < argc) target = argv[++i];
        else if (!strncmp(argv[i], library_flag, sizeof library_flag - 1) && !library && argv[i][sizeof library_flag - 1])
            library = argv[i] + sizeof library_flag - 1;
        else if (*argv[i] && *argv[i] != '-' && !manifest) manifest = argv[i];
        else { fputs(error_args, stderr); return 1; }
    }
    struct tools tools = {.cc = host_tool(cc, fallback_cc), .cxx = host_tool(cxx, fallback_cxx), .ar = host_tool(ar, fallback_ar)};
    for (int group = 0; i < argc && group < GROUP_COUNT; ++group) {
        int start = ++i;
        while (i < argc && (group == CXX_FLAGS || strcmp(argv[i], separator))) ++i;
        tools.flags[group] = (struct flags){argv + start, (size_t)(i - start)};
    }

    const char *host = zen_host_target();
    if (target && strcmp(target, host)) { fprintf(stderr, error_target, target, host); return 1; }
    tools.build = zen_package_build(argument(host));
    if (!manifest) manifest = ".";
    struct stat input;
    char file[PATH_MAX];
    if (!stat(manifest, &input) && S_ISDIR(input.st_mode)) {
        if (!join(file, manifest, build_file)) { perror(manifest); return 1; }
        if (access(file, F_OK) && !join(file, manifest, package_file)) { perror(manifest); return 1; }
        manifest = file;
    }
    const bool keep = out || !testing;
    char root[PATH_MAX], path[PATH_MAX], child[PATH_MAX];
    if (!realpath(manifest, root)) { perror(manifest); return 1; }
    *strrchr(root, '/') = 0;
    if (!out && !testing && !join(child, root, default_output)) return 1;
    if (!out) out = testing ? host_tool(temp, fallback_temp) : child;
    if (!make_workspace(path, out)) { perror(error_workspace); return 1; }

    tools.cache = out;
    tools.root = root;
    tools.out = path;
    tools.library_name = library;
    bool ok = manifest_plan(&tools, manifest, testing, false);
    release_c_package(&tools.library);
    close_sources(tools.sources);
    if (tools.fetched) zen_release_package_plan(tools.packages);
    if (ok && keep) puts(path);
    else if (nftw(path, remove_output, 8, FTW_DEPTH | FTW_PHYS)) { perror(path); return 1; }
    return ok ? 0 : 1;
}
