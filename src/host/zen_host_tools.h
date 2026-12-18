#ifndef ZEN_HOST_TOOLS_H
#define ZEN_HOST_TOOLS_H
#include <stdbool.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

struct c_package {
    char **cflags, **libs;
};

// Each successful query returns two NULL-terminated argument vectors.
bool discover_c_packages(struct c_package *out, char **names);
void release_c_package(struct c_package *pkg);
char *host_tool(const char *key, char *fallback);
FILE *capture_tool(char **args, FILE *input);

#ifdef __cplusplus
}
#endif
#endif
