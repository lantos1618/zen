#ifndef ZEN_PLAYGROUND_LAUNCHER_H
#define ZEN_PLAYGROUND_LAUNCHER_H
#include <stdbool.h>
#include <stddef.h>

bool playground_prepare(size_t limit);
void playground_report(size_t port, bool started);
#endif
