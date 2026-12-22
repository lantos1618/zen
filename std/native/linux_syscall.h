#ifndef ZEN_STD_LINUX_SYSCALL_H
#define ZEN_STD_LINUX_SYSCALL_H

#include <stddef.h>
#include <stdint.h>

#if !defined(__linux__) || !(defined(__aarch64__) || defined(__x86_64__)) || defined(__ILP32__)
#error "std.syscall requires 64-bit Linux arm64 or x86-64"
#endif

size_t zen_linux_read(int32_t fd, size_t address, size_t length);
size_t zen_linux_write(int32_t fd, const uint8_t *bytes, size_t size, size_t start, size_t length);
int32_t zen_linux_openat(int32_t directory, const uint8_t *path, size_t length, int32_t flags, int32_t mode);
int32_t zen_linux_close(int32_t fd);
size_t zen_linux_mmap(size_t hint, size_t length, int32_t protection, int32_t flags, int32_t fd, size_t offset);
int32_t zen_linux_munmap(size_t address, size_t length);

#endif
