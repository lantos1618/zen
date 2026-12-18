#include "launcher.h"
#include <signal.h>
#include <stdio.h>
#include <sys/resource.h>

void playground_report(size_t port, bool started) {
    if (!started) {
        fprintf(stderr, "Zen Playground could not serve on 127.0.0.1:%zu\n", port);
        return;
    }
    printf("http://127.0.0.1:%zu\n", port);
    fflush(stdout);
}

bool playground_prepare(size_t limit) {
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) return false;
    struct rlimit core = {0, 0}, file = {limit, limit};
    if (setrlimit(RLIMIT_CORE, &core) || setrlimit(RLIMIT_FSIZE, &file)) return false;
#ifdef __APPLE__
    // Bound the descriptor sweep before exec on hosts without accept4.
    enum { max_fds = 128 };
    struct rlimit files;
    if (getrlimit(RLIMIT_NOFILE, &files)) return false;
    if (files.rlim_cur > max_fds) {
        files.rlim_cur = max_fds;
        if (setrlimit(RLIMIT_NOFILE, &files)) return false;
    }
#endif
    return true;
}
