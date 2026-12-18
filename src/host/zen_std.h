#ifndef ZEN_STD_H
#define ZEN_STD_H
#ifdef __cplusplus
extern "C" {
#endif

// Shared by bootstrap and native compilers. NULL when there is no installation.
const char *zen_std_root(void);
// Canonical OS and architecture used by the native toolchain.
const char *zen_host_target(void);

#ifdef __cplusplus
}
#endif
#endif
