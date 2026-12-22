#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif
#include "zen_std.h"
#include <limits.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

static const char suffix[] = "/std/Package.z";
// Keep the discovery buffer in initialized data for the native Mach-O linker.
static char compiler[PATH_MAX] = "/";
static char path[PATH_MAX] = "/";
static pthread_once_t once = PTHREAD_ONCE_INIT;

// Search relative to the executable (up to build/zen-package.*/zen).
// Never fall back to an unrelated project's local tree.
static void discover(void) {
#ifdef __APPLE__
    char executable[PATH_MAX];
    uint32_t size = sizeof executable;
    if (_NSGetExecutablePath(executable, &size) || !realpath(executable, compiler)) compiler[0] = 0;
#else
    ssize_t n = readlink("/proc/self/exe", compiler, sizeof compiler - 1);
    compiler[n > 0 ? n : 0] = 0;
#endif
    memcpy(path, compiler, sizeof path);
    for (int up = 0; up < 4; ++up) {
        char *slash = strrchr(path, '/');
        if (!slash) break;
        *slash = 0;
        if ((size_t)(slash - path) + sizeof suffix > sizeof path) continue;
        strcpy(slash, suffix);
        if (!access(path, R_OK)) {
            *strrchr(path, '/') = 0;
            return;
        }
        *slash = 0;
    }
    path[0] = 0;
}

const char *zen_std_root(void) {
    const char *configured = getenv("ZEN_STD");
    if (configured && *configured) return configured;
    pthread_once(&once, discover);
    return *path ? path : NULL;
}

const char *zen_host_target(void) {
#if defined(__APPLE__)
    #define ZEN_HOST_OS "macos"
#elif defined(__linux__)
    #define ZEN_HOST_OS "linux"
#else
    #define ZEN_HOST_OS "posix"
#endif
#if defined(__aarch64__)
    return ZEN_HOST_OS "_arm64";
#elif defined(__x86_64__)
    return ZEN_HOST_OS "_x86_64";
#else
    return ZEN_HOST_OS "_unknown";
#endif
}
