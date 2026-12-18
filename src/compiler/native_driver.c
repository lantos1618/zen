#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif
#include "native_driver.h"
#include "batch_driver.h"
#include "mac_link_driver.h"
#include "zen_std.h"

#include <errno.h>
#include <limits.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static const char mac_target[] = "macos_arm64";
static const char target_error[] = "NativeExecutable requires the macos_arm64 object backend\n";
static const char invalid_list[] = "%s: expected one relative Zen source path per line\n";
static const char cache_name[] = "%s/host-%016llx";
static const char temp_name[] = "%s/host.XXXXXX";
static const char dep_name[] = "%s/deps";
static const char object_name[] = "%s/object.o";
static const char source_path[] = "%s/%s";
static const char *const defaults[] = {"-O2", "-std=c11", "-Wno-parentheses-equality"};
enum { parallel_jobs = 10, host_limit = 16 };

// The planner terminates each list with an empty string, even if it has no entries.
struct paths { char **items; size_t count; };
static struct paths consume(char ***cursor) {
    char **first = *cursor;
    while (***cursor) ++*cursor;
    size_t count = (size_t)(*cursor - first);
    ++*cursor;
    return (struct paths){first, count};
}

static bool read_modules(const char *root, const char *list, struct paths extra, struct paths *modules) {
    FILE *file = fopen(list, "r");
    if (!file) { perror(list); return false; }
    size_t size = 0, capacity = 0;
    char *line = NULL;
    bool ok = true;
    ssize_t n;
    while ((n = getline(&line, &size, file)) > 0) {
        while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        if (!n) continue;
        if (line[0] == '/' || (size_t)n != strlen(line) || n < 3 || strcmp(line + n - 2, ".z")) {
            ok = false;
            break;
        }
        if (modules->count == capacity) {
            capacity = capacity ? capacity * 2 : 16;
            char **items = realloc(modules->items, (capacity + extra.count) * sizeof *items);
            if (!items) { ok = false; break; }
            modules->items = items;
        }
        size_t length = strlen(root) + n + 2;
        char *path = malloc(length);
        if (!path) { ok = false; break; }
        snprintf(path, length, source_path, root, line);
        modules->items[modules->count++] = path;
    }
    ok = ok && feof(file) && modules->count;
    free(line);
    fclose(file);
    if (!ok) { fprintf(stderr, invalid_list, list); return false; }
    for (size_t i = 0; i < extra.count; ++i) {
        char *path = strdup(extra.items[i]);
        if (!path) return false;
        modules->items[modules->count++] = path;
    }
    return true;
}

#ifdef __APPLE__
#define modtime st_mtimespec
#else
#define modtime st_mtim
#endif

// cc -MMD -MT obj emits "obj: source header ...". A missing file or
// unfamiliar escape invalidates the cache instead of reusing stale code.
static bool current(const char *dir) {
    char path[PATH_MAX];
    struct stat object;
    if (snprintf(path, sizeof path, object_name, dir) >= PATH_MAX || stat(path, &object)) return false;
    if (snprintf(path, sizeof path, dep_name, dir) >= PATH_MAX) return false;
    FILE *file = fopen(path, "r");
    if (!file) return false;
    char *line = NULL;
    size_t capacity = 0, count = 0;
    bool ok = true, first = true;
    while (ok && getline(&line, &capacity, file) > 0) {
        char *p = line;
        if (first) {
            first = false;
            if (strncmp(p, "obj:", 4)) { ok = false; break; }
            p += 4;
        }
        while (*p && ok) {
            while (*p == ' ' || *p == '\t') ++p;
            if (!*p || *p == '\n' || (*p == '\\' && p[1] == '\n')) break;
            char *start = p, *out = p;
            while (*p && *p != ' ' && *p != '\n' && *p != '\t') {
                if (*p == '\\' && p[1]) ++p;
                *out++ = *p++;
            }
            if (*p) ++p;
            *out = 0;
            struct stat input;
            ok = !stat(start, &input) && (input.modtime.tv_sec < object.modtime.tv_sec ||
                (input.modtime.tv_sec == object.modtime.tv_sec && input.modtime.tv_nsec < object.modtime.tv_nsec));
            ++count;
        }
    }
    ok = ok && count && feof(file);
    free(line);
    fclose(file);
    return ok;
}

struct job { pid_t pid; char temp[PATH_MAX], dest[PATH_MAX]; };

static bool start_job(struct job *job, const char *cache, char **command, size_t n, char *source) {
    command[n++] = source;
    // Include argument boundaries, the toolchain and the source path in the cache key.
    unsigned long long hash = 14695981039346656037ULL;
    for (size_t i = 0; i < n; ++i) {
        const unsigned char *p = (const unsigned char *)command[i];
        do hash = (hash ^ *p) * 1099511628211ULL; while (*p++);
    }
    if (snprintf(job->dest, PATH_MAX, cache_name, cache, hash) >= PATH_MAX) return false;
    if (current(job->dest)) return true;
    if (snprintf(job->temp, PATH_MAX, temp_name, cache) >= PATH_MAX || !mkdtemp(job->temp)) {
        job->temp[0] = 0;
        return false;
    }
    char deps[PATH_MAX], obj[PATH_MAX];
    if (snprintf(deps, sizeof deps, dep_name, job->temp) >= PATH_MAX ||
        snprintf(obj, sizeof obj, object_name, job->temp) >= PATH_MAX) return false;
    command[n++] = "-MMD"; command[n++] = "-MT"; command[n++] = "obj";
    command[n++] = "-MF"; command[n++] = deps;
    command[n++] = "-o"; command[n++] = obj;
    command[n] = NULL;
    int error = posix_spawnp(&job->pid, command[0], NULL, NULL, command, environ);
    if (error) { job->pid = 0; errno = error; perror(command[0]); return false; }
    return true;
}

static bool finish_job(struct job *job, char **object) {
    char from[PATH_MAX], to[PATH_MAX];
    bool ok = true;
    if (job->pid) {
        int status;
        pid_t child;
        do child = waitpid(job->pid, &status, 0); while (child < 0 && errno == EINTR);
        ok = child == job->pid && WIFEXITED(status) && !WEXITSTATUS(status);
        if (ok) ok = !mkdir(job->dest, 0755) || errno == EEXIST;
    }
    if (*job->temp) {
        const char *files[] = {object_name, dep_name};
        for (size_t i = 0; i < 2; ++i) {
            if (snprintf(from, sizeof from, files[i], job->temp) >= PATH_MAX ||
                snprintf(to, sizeof to, files[i], job->dest) >= PATH_MAX) { ok = false; continue; }
            if (ok && job->pid) ok = !rename(from, to);
            if (!ok || !job->pid) unlink(from);
        }
        rmdir(job->temp);
    }
    if (!ok || snprintf(to, sizeof to, object_name, job->dest) >= PATH_MAX) return false;
    *object = strdup(to);
    return *object != NULL;
}

// Host compilers and the Zen batch run concurrently. Join before the
// linker opens the objects, or on the error path if the batch stops early.
struct host_jobs {
    struct job active[host_limit];
    size_t count;
    char **outputs;
};

bool finish_host_jobs(struct host_jobs *jobs) {
    bool ok = true;
    for (size_t i = 0; i < jobs->count; ++i)
        if (!finish_job(&jobs->active[i], jobs->outputs + i)) ok = false;
    jobs->count = 0;
    return ok;
}

static bool compile_host(struct host_jobs *jobs, const char *cache, char *cc, char **flags, size_t count,
                         struct paths includes, struct paths sources, char **objects) {
    char **command = calloc(16 + count + 2 * includes.count, sizeof *command);
    if (!command) return false;
    size_t n = 0;
    command[n++] = cc;
    for (size_t i = 0; i < sizeof defaults / sizeof *defaults; ++i) command[n++] = (char *)defaults[i];
    for (size_t i = 0; i < count; ++i) command[n++] = flags[i];
    for (size_t i = 0; i < includes.count; ++i) {
        command[n++] = "-I";
        command[n++] = includes.items[i];
    }
    command[n++] = "-c";
    bool ok = true;
    for (size_t i = 0; ok && i < sources.count; ++i) {
        if (jobs->count == host_limit && !finish_host_jobs(jobs)) { ok = false; break; }
        if (!jobs->count) jobs->outputs = objects + i;
        struct job *slot = &jobs->active[jobs->count++];
        *slot = (struct job){0};
        ok = start_job(slot, cache, command, n, sources.items[i]);
    }
    free(command);
    return ok;
}

bool native_program(struct zen_record_BuildOptions build, const char *cache, char *cc,
                    char **flags, size_t count, char **args) {
    if (strcmp(zen_host_target(), mac_target)) { fputs(target_error, stderr); return false; }
    char **cursor = args + 4;
    struct paths extra = consume(&cursor), registry = consume(&cursor), includes = consume(&cursor);
    struct paths sources = consume(&cursor), inputs = consume(&cursor), modules = {0};
    struct host_jobs jobs = {0};
    struct mac_build image = {.pending = &jobs, .memory = true, .output.path = args[0], .count = sources.count + inputs.count};
    image.objects = calloc(image.count ? image.count : 1, sizeof *image.objects);
    if (!image.objects) return false;
    bool ok = read_modules(args[1], args[2], extra, &modules) &&
              compile_host(&jobs, cache, cc, flags, count, includes, sources, image.objects);
    if (ok) {
        for (size_t i = 0; i < inputs.count; ++i) image.objects[sources.count + i] = inputs.items[i];
        struct compiler_options options = {.directory = args[3], .build = build, .output = zen_mac_object_output()};
        ok = run_batch(options, modules.items, modules.count, parallel_jobs,
                       registry.count ? registry.items : NULL, &image, true) == 0;
    }
    if (!finish_host_jobs(&jobs)) ok = false;
    for (size_t i = 0; i < sources.count; ++i) free(image.objects[i]);
    free(image.objects);
    for (size_t i = 0; i < modules.count; ++i) free(modules.items[i]);
    free(modules.items);
    return ok;
}
