#ifndef ZEN_NATIVE_DRIVER_H
#define ZEN_NATIVE_DRIVER_H

#include "driver.h"

struct host_jobs;
bool finish_host_jobs(struct host_jobs *jobs);
bool native_program(struct zen_record_BuildOptions build, const char *cache, char *cc,
                    char **flags, size_t count, char **args);

#endif
