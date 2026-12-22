#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#elif !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "process.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct zen_slice_u8 { const uint8_t *bytes; size_t len; } Slice;
typedef struct zen_record_ChildStatus {
    int32_t field_code;
    bool field_timeout, field_limit;
    size_t field_elapsed;
} ChildStatus;

static _Thread_local struct {
    char path[32];
    int dir;
    Slice view;
} job = { .dir = -1 };

static void release_view(void) {
    if (job.view.len) munmap((void *)job.view.bytes, job.view.len);
    job.view = (Slice){0};
}

Slice zen_file_view(void) { return job.view; }

Slice zen_get_variable(Slice name) {
    if (!name.len || name.len == SIZE_MAX || memchr(name.bytes, '=', name.len)) return (Slice){0};
    char *key = malloc(name.len + 1);
    if (!key) return (Slice){0};
    memcpy(key, name.bytes, name.len);
    key[name.len] = 0;
    const char *value = getenv(key);
    free(key);
    return value ? (Slice){(const uint8_t *)value, strlen(value)} : (Slice){0};
}

static int map_file(int fd, size_t limit) {
    struct stat info;
    release_view();
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) return EIO;
    if ((uintmax_t)info.st_size > limit) return EFBIG;
    if (info.st_size == 0) return 0;
    void *bytes = mmap(NULL, info.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (bytes == MAP_FAILED) return errno;
    job.view = (Slice){bytes, info.st_size};
    return 0;
}

bool process_map(int32_t fd, size_t limit) { return map_file(fd, limit) == 0; }

int32_t process_open_input(const uint8_t *name, size_t length) {
    char path[PATH_MAX];
    if (!name || length >= sizeof path || memchr(name, 0, length)) return -1;
    memcpy(path, name, length);
    path[length] = 0;
    return open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
}

bool process_begin(void) {
    if (job.dir >= 0) return false;
    strcpy(job.path, "job.XXXXXX");
    if (!mkdtemp(job.path)) return false;
    job.dir = open(job.path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (job.dir >= 0) return true;
    rmdir(job.path);
    return false;
}

void process_end(void) {
    release_view();
    if (job.dir < 0) return;
    DIR *dir = fdopendir(job.dir);
    if (dir) {
        struct dirent *file;
        while ((file = readdir(dir))) {
            if (strcmp(file->d_name, ".") && strcmp(file->d_name, "..")) unlinkat(job.dir, file->d_name, 0);
        }
        closedir(dir);
    } else close(job.dir);
    job.dir = -1;
    rmdir(job.path);
}

int32_t process_create_file(const uint8_t *names, size_t size, size_t start, size_t length) {
    char name[NAME_MAX + 1];
    if (job.dir < 0 || !names || !length || length >= sizeof name || start > size || length > size - start) return -1;
    memcpy(name, names + start, length);
    name[length] = 0;
    if (name[0] == '.' || strchr(name, '/') || memchr(name, 0, length)) return -1;
    return openat(job.dir, name, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
}

static size_t now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static ChildStatus rejected_child(void) {
    release_view();
    return (ChildStatus){ .field_code = -1 };
}

// argv is an ordered list of NUL-terminated arguments owned by the caller.
// Only async-signal-safe operations are allowed between fork and exec.
static ChildStatus capture_child(Slice args, Slice variable, uint32_t seconds, size_t limit) {
    enum { max_arguments = 256, exec_failed = 127 };
    ChildStatus result = { .field_code = -1 };
    char *argv[max_arguments + 1], *env[] = {NULL, NULL};
    // args may point into job.view. Keep that mapping until fork has copied
    // the argument pointers. map_file replaces the view after the child exits.
    if (job.dir < 0 || !seconds || !args.len || args.bytes[0] != '/' || args.bytes[args.len - 1]) return rejected_child();
    if (variable.len) {
        if (!variable.bytes || variable.len < 3 || variable.bytes[variable.len - 1] ||
            memchr(variable.bytes, 0, variable.len - 1)) return rejected_child();
        const uint8_t *equals = memchr(variable.bytes, '=', variable.len - 1);
        if (!equals || equals == variable.bytes) return rejected_child();
        env[0] = (char *)variable.bytes;
    }
    size_t argc = 0;
    for (size_t i = 0; i < args.len; ++i) {
        if (i && args.bytes[i - 1]) continue;
        if (argc == max_arguments) return rejected_child();
        argv[argc++] = (char *)args.bytes + i;
    }
    argv[argc] = NULL;
    int fd = openat(job.dir, ".output", O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return rejected_child();
    unlinkat(job.dir, ".output", 0);
#ifdef __APPLE__
    // Darwin has a window between accept and fcntl(FD_CLOEXEC).
    int max_fds = getdtablesize();
#endif
    size_t start = now_us();
    pid_t pid = fork();
    if (!pid) {
        if (fchdir(job.dir) || dup2(fd, STDOUT_FILENO) < 0 || dup2(fd, STDERR_FILENO) < 0) _exit(exec_failed);
#ifdef __APPLE__
        for (int i = STDERR_FILENO + 1; i < max_fds; ++i) close(i);
#endif
        alarm(seconds);
        execve(argv[0], argv, env);
        _exit(exec_failed);
    }
    int status;
    pid_t done = -1;
    if (pid > 0) do done = waitpid(pid, &status, 0); while (done < 0 && errno == EINTR);
    result.field_elapsed = now_us() - start;
    int map_error = map_file(fd, limit);
    close(fd);
    if (done < 0) return result;
    if (WIFSIGNALED(status)) {
        result.field_timeout = WTERMSIG(status) == SIGALRM;
        result.field_limit = WTERMSIG(status) == SIGXFSZ;
    } else if (map_error == EFBIG) {
        result.field_limit = true;
    } else if (!map_error && WIFEXITED(status) && WEXITSTATUS(status) != exec_failed) {
        result.field_code = WEXITSTATUS(status);
    }
    return result;
}

ChildStatus zen_capture_child_env(Slice args, Slice variable, uint32_t seconds, size_t limit) {
    return capture_child(args, variable, seconds, limit);
}
