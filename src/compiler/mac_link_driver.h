#ifndef ZEN_COMPILER_MAC_LINK_DRIVER_H
#define ZEN_COMPILER_MAC_LINK_DRIVER_H

#include "driver.h"

struct mac_build {
    struct output_file output;
    char **objects;
    struct host_jobs *pending;
    size_t count;
    bool wait_for_objects, memory;
};

// Pack host and compiled objects in command-line order. The caller publishes
// the staged image only after the rest of the batch succeeds.
bool stage_mac(struct mac_build *build, const struct zen_result_8_Artifact_CompileError *modules, size_t count);

#endif
