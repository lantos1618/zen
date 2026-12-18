#ifndef ZEN_PACKAGE_SOURCES_H
#define ZEN_PACKAGE_SOURCES_H

#include "driver.h"

// A build target owns its module index and its compiled objects.
struct package_sources;
struct library_object {
    char *source, *object;
    char **includes;
    size_t count;
};
bool open_native_library(struct package_sources **current, char **args, size_t count);
struct library_object *next_library_object(struct package_sources *sources);
size_t package_includes(const struct package_sources *sources, char **out);
size_t package_libraries(const struct package_sources *sources, char **out);

bool open_sources(struct package_sources **current, const char *directory, const char *entry, const char *local, char **native);
void close_sources(struct package_sources *sources);
bool add_dependency(struct package_sources *sources, const char *original, const char *header, bool direct);
bool add_package(struct package_sources *sources, const char *name, const char *source);
bool require_standard(struct package_sources *sources, struct zen_slice_u8 name);
bool compile_package_module(struct package_sources *sources, struct compiler_options options);
bool next_package_object(struct package_sources *sources, char **input, char **object, bool *standard);
size_t package_objects(const struct package_sources *sources, char **out);

#endif
