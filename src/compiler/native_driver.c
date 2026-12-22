#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>

struct zen_record_NativeStat {
    bool ok, regular, directory;
    size_t device, inode, size, seconds, nseconds;
    uint32_t owner;
    bool writable;
    int32_t mode;
    size_t changed_seconds, changed_nseconds;
};

// Normalize platform-specific stat layouts at the host boundary.
struct zen_record_NativeStat zen_native_stat(int32_t fd, size_t path) {
    struct stat info;
    int result = fd >= 0 ? fstat(fd, &info) : fd == -2 ? lstat((const char *)path, &info) : stat((const char *)path, &info);
    if (result) return (struct zen_record_NativeStat){0};
#ifdef __APPLE__
    const struct timespec modified = info.st_mtimespec;
    const struct timespec changed = info.st_ctimespec;
#else
    const struct timespec modified = info.st_mtim;
    const struct timespec changed = info.st_ctim;
#endif
    return (struct zen_record_NativeStat){
        true, S_ISREG(info.st_mode), S_ISDIR(info.st_mode), (size_t)info.st_dev, info.st_ino,
        (size_t)info.st_size, (size_t)modified.tv_sec, (size_t)modified.tv_nsec, info.st_uid,
        (info.st_mode & (S_IWGRP | S_IWOTH)) != 0, info.st_mode,
        (size_t)changed.tv_sec, (size_t)changed.tv_nsec
    };
}
