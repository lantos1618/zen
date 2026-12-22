#define _POSIX_C_SOURCE 200809L

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

struct zen_res_bool {
    _Bool present;
    _Bool value;
};

extern struct zen_res_bool zen_parse_file(size_t fd);

static _Bool check_text(const char *text, size_t length, _Bool present, _Bool value) {
    FILE *fixture = tmpfile();
    if (!fixture) return 0;
    const int fd = fileno(fixture);
    if (fd < 0 || write(fd, text, length) != (ssize_t)length || lseek(fd, 0, SEEK_SET) != 0) {
        fclose(fixture);
        return 0;
    }
    const struct zen_res_bool result = zen_parse_file((size_t)fd);
    return fclose(fixture) == 0 && result.present == present && (!present || result.value == value);
}

int main(int argc, char **argv) {
    if (argc != 2) return 1;
    const int fd = open(argv[1], O_RDONLY);
    if (fd < 0) return 1;
    const struct zen_res_bool valid = zen_parse_file((size_t)fd);
    if (close(fd) != 0) return 1;

    const char malformed[] = "tag_flags* = (tag: u8) u8 {";
    char padded[65];
    memset(padded, ' ', sizeof(padded));
    if (!valid.present || !valid.value ||
        !check_text(malformed, sizeof(malformed) - 1, 1, 0) ||
        !check_text(padded, sizeof(padded) - 1, 1, 1) ||
        !check_text(padded, sizeof(padded), 0, 0) ||
        zen_parse_file(SIZE_MAX).present) {
        fputs("Unexpected file parse result.\n", stderr);
        return 1;
    }
    printf("Zen read and parsed %s.\n", argv[1]);
    return 0;
}
