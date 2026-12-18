#ifndef ZEN_IMPORT_C_H
#define ZEN_IMPORT_C_H

#include "driver.h"

// Inputs and outputs are private to the current package build.
bool import_c_bindings(char *binding_header, const char *source, const char *header, const char *generated,
                       char **symbols, size_t count, char **includes, struct zen_record_BuildOptions build);
int import_c_command(int argc, char **argv);

#endif
