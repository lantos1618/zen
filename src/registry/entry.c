#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static const char types_mode[] = "types";
static const char dispatch_mode[] = "dispatch";

extern bool zen_generate(bool header);

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    const bool header = !strcmp(argv[1], types_mode);
    if (!header && strcmp(argv[1], dispatch_mode)) return 2;
    return zen_generate(header) && !fflush(stdout) ? 0 : 1;
}
