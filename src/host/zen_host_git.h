#ifndef ZEN_HOST_GIT_H
#define ZEN_HOST_GIT_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Materialize one pinned source blob at a fresh path inside a private build directory. */
bool zen_fetch_package(const char *destination, const char *url, const char *commit, const char *source);

#ifdef __cplusplus
}
#endif

#endif
