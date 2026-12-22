// Process and borrowed slice bindings for the native Zen runner.
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct { const uint8_t *bytes; size_t len; } Slice;
extern bool zen_benchmark(size_t argc);
extern char **environ;
static char **arguments;
static char *log_bytes;

int main(int argc, char **argv) {
    if (access("previous", X_OK) || access("bench.o", R_OK)) {
        fputs("Use the benchmark launcher to prepare a private build directory\n", stderr);
        return EXIT_FAILURE;
    }
    arguments = argv;
    bool ok = zen_benchmark(argc);
    free(log_bytes);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

Slice zen_argument(size_t index) {
    return (Slice){(const uint8_t *)arguments[index], strlen(arguments[index])};
}

Slice zen_diagnostics(void) {
    static size_t capacity;
    FILE *f = fopen("child.err", "rb");
    if (!f) return (Slice){0};
    ssize_t n = getdelim(&log_bytes, &capacity, '\0', f);
    fclose(f);
    return (Slice){(const uint8_t *)log_bytes, n < 0 ? 0 : (size_t)n};
}

// Only fixed command literals are split. Paths from the user travel in
// the environment. There is no shell or expansion between Zen and spawn.
int zen_spawn(Slice command, bool capture) {
    char *words = strndup((const char *)command.bytes, command.len);
    if (!words) return -1;
    char *argv[32] = {0}, *cursor = words;
    size_t n = 0;
    while (cursor && n + 1 < sizeof argv / sizeof *argv) argv[n++] = strsep(&cursor, " ");
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error || cursor) {
        if (!error) posix_spawn_file_actions_destroy(&actions);
        free(words);
        return -1;
    }
    if (capture) {
        int flags = O_WRONLY | O_CREAT | O_TRUNC;
        error = posix_spawn_file_actions_addopen(&actions, 1, "child.out", flags, 0600);
        if (!error) error = posix_spawn_file_actions_addopen(&actions, 2, "child.err", flags, 0600);
    }
    fflush(stdout);
    pid_t pid;
    if (!error) error = posix_spawnp(&pid, argv[0], &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    free(words);
    if (error) {
        fprintf(stderr, "%.*s: %s\n", (int)command.len, command.bytes, strerror(error));
        return -1;
    }
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
}
