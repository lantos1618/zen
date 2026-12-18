#ifndef ZEN_COMPILER_BATCH_DRIVER_H
#define ZEN_COMPILER_BATCH_DRIVER_H

#include "driver.h"

struct mac_build;
enum { MAX_WORKERS = 64 };
enum registry_path { REGISTRY_IMPORTS_PATH, REGISTRY_OUTPUTS_PATH, REGISTRY_SOURCE_PATH, REGISTRY_PATH_COUNT };
enum batch_width { SOURCE_ONLY = 1, SOURCE_AND_DESTINATION, SOURCE_OUTPUT_AND_HEADER };

enum batch_width batch_input_width(const struct mac_build *build);

int run_batch(struct compiler_options options, char **paths, size_t modules, size_t workers,
              char **registry, struct mac_build *build, bool paired);
int compile_cached(struct compiler_options options);
int compile_batch(struct compiler_options options, char **paths, size_t modules, size_t workers,
                  char **registry, struct mac_build *build);

#endif
