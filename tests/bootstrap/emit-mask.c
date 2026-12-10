#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

struct zen_slice_u8 {
    const uint8_t *bytes;
    size_t len;
};

struct zen_record_CompileDiagnostic {
    uint8_t code;
    size_t begin;
    size_t end;
};

extern struct zen_record_CompileDiagnostic zen_compile_u8_binary(size_t fd, struct zen_slice_u8 source);

int main(void) {
    uint8_t bytes[256];
    const size_t length = fread(bytes, 1, sizeof(bytes), stdin);
    if (ferror(stdin) || length == sizeof(bytes)) return 1;
    const struct zen_slice_u8 source = {bytes, length};
    const struct zen_record_CompileDiagnostic result = zen_compile_u8_binary(STDOUT_FILENO, source);
    if (result.code == 0) return 0;
    fprintf(stderr, "%zu-%zu: compile error %u\n", result.begin, result.end, (unsigned)result.code);
    return 1;
}
