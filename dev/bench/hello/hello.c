#include "zen_host_file.h"

int main(void) {
    static const uint8_t message[] = "Hello, world!\n";
    return zen_host_write_slice(1, message, sizeof message - 1) ? 0 : 1;
}
