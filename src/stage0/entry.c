// System linkers expect the C process ABI. Zen's Mach-O linker enters zen_main directly.
#include "../compiler/main.h"

int main(int argc, char **argv) {
    return zen_main((size_t)argc, (uintptr_t)argv);
}
