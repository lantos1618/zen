#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif

// Only the C++ bootstrap uses this implementation. See zen_host_tools.z.
#include "zen_host_tools.h"

#include <ctype.h>
#include <errno.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static const char error_command[] = "%s failed\n";
static const char error_flags[] = "invalid pkg-config output for %s\n";
static const char error_name[] = "invalid system library name: %s\n";
static const char package_chars[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_+.-";

static char *host_tool(const char *key, char *fallback) {
    char *value = getenv(key);
    return value && *value ? value : fallback;
}

// Use argument vectors throughout. A temporary stream avoids pipe backpressure
// and allows concurrent imports to run without fixed filenames.
static FILE *capture_tool(char **args, FILE *input) {
    FILE *output = tmpfile();
    if (!output) { perror("tmpfile"); return NULL; }
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (!error) {
        pid_t pid;
        if (input) error = posix_spawn_file_actions_adddup2(&actions, fileno(input), STDIN_FILENO);
        if (!error) error = posix_spawn_file_actions_adddup2(&actions, fileno(output), STDOUT_FILENO);
        if (!error) error = posix_spawnp(&pid, args[0], &actions, NULL, args, environ);
        posix_spawn_file_actions_destroy(&actions);
        if (!error) {
            int status;
            while (waitpid(pid, &status, 0) < 0) {
                if (errno == EINTR) continue;
                error = errno;
                break;
            }
            if (!error && WIFEXITED(status) && !WEXITSTATUS(status) && !fseek(output, 0, SEEK_SET)) return output;
        }
    }
    if (error) { errno = error; perror(args[0]); }
    else fprintf(stderr, error_command, args[0]);
    fclose(output);
    return NULL;
}

static void free_c_args(char **args) {
    if (!args) return;
    for (size_t i = 0; args[i]; ++i) free(args[i]);
    free(args);
}

void release_c_package(struct c_package *pkg) {
    free_c_args(pkg->cflags);
    free_c_args(pkg->libs);
    *pkg = (struct c_package){0};
}

// pkg-config quotes spaces and escapes punctuation. Interpret only argument
// boundaries, quotes and escapes, never substitutions or shell operators.
static char **split_flags(char *text) {
    char **args = calloc(strlen(text) + 1, sizeof *args);
    if (!args) return NULL;
    size_t count = 0;
    while (*text) {
        if (isspace((unsigned char)*text)) { ++text; continue; }
        char *start = text, *end = text, quote = 0;
        while (*text && (quote || !isspace((unsigned char)*text))) {
            char c = *text++;
            if (quote && c == quote) { quote = 0; continue; }
            if (!quote && (c == '\'' || c == '"')) { quote = c; continue; }
            if (c == '\\' && quote != '\'') {
                if (!*text) { free_c_args(args); return NULL; }
                c = *text++;
            }
            *end++ = c;
        }
        if (quote || !(args[count++] = strndup(start, (size_t)(end - start)))) {
            free_c_args(args);
            return NULL;
        }
    }
    return args;
}

static char **package_flags(char **args, char *option) {
    args[1] = option;
    FILE *output = capture_tool(args, NULL);
    if (!output) return NULL;
    char *text = NULL;
    size_t capacity = 0;
    const ssize_t size = getdelim(&text, &capacity, '\0', output);
    char **flags = NULL;
    if (feof(output) && !ferror(output)) flags = split_flags(size > 0 ? text : "");
    if (!flags) fprintf(stderr, error_flags, args[2]);
    free(text);
    fclose(output);
    return flags;
}

bool discover_c_packages(struct c_package *out, char **names) {
    *out = (struct c_package){0};
    if (!*names) return true;
    size_t count = 0;
    for (; names[count]; ++count) {
        char *name = names[count];
        if (!*name || *name == '-' || name[strspn(name, package_chars)]) {
            fprintf(stderr, error_name, name);
            return false;
        }
    }
    char **args = calloc(count + 3, sizeof *args);
    if (!args) return false;
    args[0] = host_tool("PKG_CONFIG", "pkg-config");
    memcpy(args + 2, names, count * sizeof *args);
    out->cflags = package_flags(args, "--cflags");
    if (out->cflags) out->libs = package_flags(args, "--libs");
    free(args);
    if (out->libs) return true;
    release_c_package(out);
    return false;
}
