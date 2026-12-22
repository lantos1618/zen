#ifndef ZEN_HOST_POSIX_H
#define ZEN_HOST_POSIX_H

// C backend only. Native code calls each libc symbol directly. Map pointer
// and off_t parameters to the same machine words the native ABI uses.
#include <dirent.h>
#include <fcntl.h>
#include <spawn.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

// Strict C11 builds may have included libc headers before a POSIX feature
// selector could take effect.
#if defined(__linux__) && !defined(_GNU_SOURCE)
extern char *strndup(const char *, size_t), *mkdtemp(char *), *realpath(const char *, char *);
extern ssize_t getdelim(char **, size_t *, int, FILE *), readlink(const char *, char *, size_t);
extern ssize_t pread(int, void *, size_t, off_t);
extern int fileno(FILE *), mkstemp(char *), ftruncate(int, off_t), fchmod(int, mode_t);
extern int openat(int, const char *, int, ...), unlinkat(int, const char *, int);
extern DIR *fdopendir(int);
#endif

_Static_assert(sizeof(size_t) == sizeof(void *) && sizeof(size_t) == sizeof(off_t), "POSIX word size");
_Static_assert(sizeof(posix_spawn_file_actions_t) <= 128, "spawn action storage");
_Static_assert(sizeof(struct utsname) <= 2048, "uname storage");
#ifdef __APPLE__
_Static_assert(offsetof(struct utsname, machine) == 1024, "Darwin uname layout");
_Static_assert(offsetof(struct dirent, d_name) == 21, "Darwin dirent layout");
#else
_Static_assert(offsetof(struct utsname, machine) == 260, "Linux uname layout");
_Static_assert(offsetof(struct dirent, d_name) == 19, "Linux dirent layout");
#endif

// Keep libc's actual prototypes at every call site. The C backend checks
// the word-sized signature of each binding before emitting its call.
#define ZEN_ABI(result, symbol, params, args) \
    static inline result zen_abi_##symbol params { return (result)symbol args; }
#define ZEN_SPAWN(symbol) \
    ZEN_ABI(int32_t, symbol, (size_t a, size_t b, size_t c, size_t d, size_t e, size_t f), \
            ((pid_t *)a, (const char *)b, (void *)c, (void *)d, (char *const *)e, (char *const *)f))

ZEN_ABI(size_t, memcpy, (size_t a, size_t b, size_t c), ((void *)a, (const void *)b, c))
ZEN_ABI(size_t, memset, (size_t a, int32_t b, size_t c), ((void *)a, b, c))
ZEN_ABI(size_t, getenv, (size_t a), ((const char *)a))
ZEN_ABI(size_t, strerror, (int32_t a), (a))
ZEN_ABI(size_t, strndup, (size_t a, size_t b), ((const char *)a, b))
ZEN_ABI(size_t, tmpfile, (void), ())
ZEN_ABI(int32_t, fclose, (size_t a), ((FILE *)a))
ZEN_ABI(size_t, fopen, (size_t a, size_t b), ((const char *)a, (const char *)b))
ZEN_ABI(int32_t, fseek, (size_t a, size_t b, int32_t c), ((FILE *)a, (off_t)b, c))
ZEN_ABI(int32_t, feof, (size_t a), ((FILE *)a))
ZEN_ABI(int32_t, ferror, (size_t a), ((FILE *)a))
ZEN_ABI(int32_t, fileno, (size_t a), ((FILE *)a))
static inline void zen_abi_perror(size_t a) { perror((const char *)a); }
ZEN_ABI(size_t, getdelim, (size_t a, size_t b, int32_t c, size_t d), ((void *)a, (void *)b, c, (FILE *)d))
ZEN_ABI(int32_t, access, (size_t a, int32_t b), ((const char *)a, b))
ZEN_ABI(size_t, mkdtemp, (size_t a), ((char *)a))
ZEN_ABI(int32_t, mkstemp, (size_t a), ((char *)a))
ZEN_ABI(int32_t, mkdir, (size_t a, uint32_t b), ((const char *)a, (mode_t)b))
ZEN_ABI(int32_t, link, (size_t a, size_t b), ((const char *)a, (const char *)b))
ZEN_ABI(int32_t, unlink, (size_t a), ((const char *)a))
ZEN_ABI(int32_t, rename, (size_t a, size_t b), ((const char *)a, (const char *)b))
ZEN_ABI(int32_t, rmdir, (size_t a), ((const char *)a))
ZEN_ABI(size_t, realpath, (size_t a, size_t b), ((const char *)a, (char *)b))
ZEN_ABI(size_t, readlink, (size_t a, size_t b, size_t c), ((const char *)a, (char *)b, c))
ZEN_ABI(size_t, opendir, (size_t a), ((const char *)a))
ZEN_ABI(int32_t, closedir, (size_t a), ((DIR *)a))
ZEN_ABI(size_t, readdir, (size_t a), ((DIR *)a))
ZEN_ABI(int32_t, open, (size_t a, int32_t b), ((const char *)a, b))
ZEN_ABI(int32_t, openat, (int32_t a, size_t b, int32_t c), (a, (const char *)b, c))
ZEN_ABI(int32_t, unlinkat, (int32_t a, size_t b, int32_t c), (a, (const char *)b, c))
ZEN_ABI(size_t, fdopendir, (int32_t a), (a))
ZEN_ABI(size_t, lseek, (int32_t a, size_t b, int32_t c), (a, (off_t)b, c))
ZEN_ABI(size_t, pread, (int32_t a, size_t b, size_t c, size_t d), (a, (void *)b, c, (off_t)d))
ZEN_ABI(int32_t, ftruncate, (int32_t a, size_t b), (a, (off_t)b))
ZEN_ABI(int32_t, fchmod, (int32_t a, uint32_t b), (a, (mode_t)b))
ZEN_ABI(int32_t, uname, (size_t a), ((struct utsname *)a))
ZEN_ABI(int32_t, waitpid, (int32_t a, size_t b, int32_t c), (a, (pid_t *)b, c))
ZEN_ABI(int32_t, posix_spawn_file_actions_init, (size_t a), ((void *)a))
ZEN_ABI(int32_t, posix_spawn_file_actions_destroy, (size_t a), ((void *)a))
ZEN_ABI(int32_t, posix_spawn_file_actions_adddup2, (size_t a, int32_t b, int32_t c), ((void *)a, b, c))
ZEN_SPAWN(posix_spawnp)
ZEN_SPAWN(posix_spawn)
#ifdef __APPLE__
ZEN_ABI(int32_t, _NSGetExecutablePath, (size_t a, size_t b), ((char *)a, (uint32_t *)b))
ZEN_ABI(int32_t, renamex_np, (size_t a, size_t b, uint32_t c), ((const char *)a, (const char *)b, c))
#else
// Unused bindings are still type checked before dead-code elimination.
extern int32_t zen_abi__NSGetExecutablePath(size_t, size_t);
extern int32_t zen_abi_renamex_np(size_t, size_t, uint32_t);
#endif

#undef ZEN_SPAWN
#undef ZEN_ABI

#undef memcpy
#undef memset
#define memcpy zen_abi_memcpy
#define memset zen_abi_memset
#define getenv zen_abi_getenv
#define strerror zen_abi_strerror
#define strndup zen_abi_strndup
#define tmpfile zen_abi_tmpfile
#define fclose zen_abi_fclose
#define fopen zen_abi_fopen
#define fseek zen_abi_fseek
#define feof zen_abi_feof
#define ferror zen_abi_ferror
#define fileno zen_abi_fileno
#define perror zen_abi_perror
#define getdelim zen_abi_getdelim
#define access zen_abi_access
#define mkdtemp zen_abi_mkdtemp
#define mkstemp zen_abi_mkstemp
#define mkdir zen_abi_mkdir
#define link zen_abi_link
#define unlink zen_abi_unlink
#define rename zen_abi_rename
#define rmdir zen_abi_rmdir
#define realpath zen_abi_realpath
#define readlink zen_abi_readlink
#define opendir zen_abi_opendir
#define closedir zen_abi_closedir
#define readdir zen_abi_readdir
#define open zen_abi_open
#define openat zen_abi_openat
#define unlinkat zen_abi_unlinkat
#define fdopendir zen_abi_fdopendir
#define lseek zen_abi_lseek
#define pread zen_abi_pread
#define ftruncate zen_abi_ftruncate
#define fchmod zen_abi_fchmod
#define uname zen_abi_uname
#define waitpid zen_abi_waitpid
#define posix_spawn_file_actions_init zen_abi_posix_spawn_file_actions_init
#define posix_spawn_file_actions_destroy zen_abi_posix_spawn_file_actions_destroy
#define posix_spawn_file_actions_adddup2 zen_abi_posix_spawn_file_actions_adddup2
#define posix_spawnp zen_abi_posix_spawnp
#define posix_spawn zen_abi_posix_spawn
#define _NSGetExecutablePath zen_abi__NSGetExecutablePath
#define renamex_np zen_abi_renamex_np

// Generated C also uses memcpy directly to unpack records.
#define zen_abi_memcpy(d, s, n) zen_abi_memcpy((size_t)(d), (size_t)(s), (n))
#define zen_abi_memset(d, v, n) zen_abi_memset((size_t)(d), (v), (n))

#endif
