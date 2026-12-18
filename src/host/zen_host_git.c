#ifndef __APPLE__
#define _XOPEN_SOURCE 700
#endif
#include "zen_host_git.h"

#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { commit_length = 40 };
static const char hex[] = "0123456789abcdefABCDEF";
static const char https[] = "https://", file[] = "file:///";
static const char temporary[] = "%s.git.XXXXXX", revision[] = "%s^{commit}:%s";
static const char git[] = "git", directory[] = "-C";

/* Keep the caller's repository, hooks, URL rewrites and credential helpers out of the build. */
static char *const environment[] = {
    "PATH=/usr/bin:/bin", "TMPDIR=/tmp", "GIT_TERMINAL_PROMPT=0", "GIT_CONFIG_NOSYSTEM=1",
    "GIT_CONFIG_GLOBAL=/dev/null", "GIT_ALLOW_PROTOCOL=https:file", NULL
};

static bool valid_package(const char *url, const char *commit, const char *source) {
    if (!url || !commit || !source || strlen(commit) != commit_length ||
        strspn(commit, hex) != commit_length) return false;
    const bool remote = !strncmp(url, https, sizeof https - 1) &&
        strcspn(url + sizeof https - 1, "/?#") != 0;
    const bool local = !strncmp(url, file, sizeof file - 1) && url[sizeof file - 1];
    if ((!remote && !local) || strpbrk(url, "\r\n")) return false;
    const size_t size = strlen(source);
    if (size < 3 || strcmp(source + size - 2, ".z") || strpbrk(source, ":\\\r\n")) return false;
    for (const char *part = source; part; ) {
        const size_t n = strcspn(part, "/");
        if (!n || *part == '-' || (n == 1 && *part == '.') || (n == 2 && !strncmp(part, "..", n))) return false;
        part = part[n] ? part + n + 1 : NULL;
    }
    return true;
}

static bool run_git(const char *const args[], int output) {
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions)) return false;
    int error = output < 0 ? 0 : posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    pid_t pid;
    if (!error) error = posix_spawnp(&pid, git, &actions, NULL, (char *const *)args, environment);
    posix_spawn_file_actions_destroy(&actions);
    if (error) { errno = error; perror(git); return false; }
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return false;
    return WIFEXITED(status) && !WEXITSTATUS(status);
}

static int discard(const char *path, const struct stat *st, int type, struct FTW *info) {
    (void)st; (void)type; (void)info;
    return remove(path);
}

bool zen_fetch_package(const char *destination, const char *url, const char *commit, const char *source) {
    if (!destination || !*destination || !valid_package(url, commit, source)) return false;
    char repo[PATH_MAX], blob[PATH_MAX];
    if ((size_t)snprintf(repo, sizeof repo, temporary, destination) >= sizeof repo ||
        (size_t)snprintf(blob, sizeof blob, revision, commit, source) >= sizeof blob || !mkdtemp(repo)) return false;

    const char *init[] = {git, directory, repo, "init", "-q", "--bare", "--template=", NULL};
    const char *fetch[] = {git, directory, repo, "fetch", "-q", "--depth=1", "--no-tags",
                           "--no-recurse-submodules", "--", url, commit, NULL};
    const char *read[] = {git, directory, repo, "cat-file", "blob", blob, NULL};
    bool ok = false;
    if (run_git(init, -1) && run_git(fetch, -1)) {
        int fd = open(destination, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd >= 0) {
            ok = run_git(read, fd);
            if (close(fd)) ok = false;
            if (!ok) unlink(destination);
        }
    }
    nftw(repo, discard, 8, FTW_DEPTH | FTW_PHYS);
    return ok;
}
