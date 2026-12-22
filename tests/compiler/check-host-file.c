#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

struct zen_res_usize {
    _Bool present;
    size_t value;
};

extern struct zen_res_usize zen_count_file_byte(size_t fd, uint8_t needle);
extern uint8_t zen_check_scoped_borrow(size_t fd);

int main(void) {
    FILE *fixture = tmpfile();
    if (!fixture) return 1;
    const int fd = fileno(fixture);
    if (fd < 0) {
        fclose(fixture);
        return 1;
    }

    const struct zen_res_usize empty = zen_count_file_byte((size_t)fd, 0xff);
    uint8_t bytes[35];
    memset(bytes, 0xff, sizeof(bytes));
    bytes[32] = 0;
    bytes[33] = 0x80;
    if (write(fd, bytes, sizeof(bytes)) != (ssize_t)sizeof(bytes) || lseek(fd, 0, SEEK_SET) != 0) {
        fclose(fixture);
        return 1;
    }
    const uint8_t borrowed = zen_check_scoped_borrow((size_t)fd);
    if (borrowed != 0xff || lseek(fd, 0, SEEK_SET) != 0) {
        fclose(fixture);
        fputs("Scoped borrow did not observe the file read.\n", stderr);
        return 1;
    }
    const struct zen_res_usize count = zen_count_file_byte((size_t)fd, 0xff);
    const struct zen_res_usize at_eof = zen_count_file_byte((size_t)fd, 0xff);
    if (fclose(fixture) != 0) return 1;

    if (!empty.present || empty.value != 0 || !count.present || count.value != 33 ||
        !at_eof.present || at_eof.value != 0 || zen_count_file_byte((size_t)fd, 0xff).present ||
        zen_count_file_byte(SIZE_MAX, 0xff).present) {
        fputs("Unexpected file read result.\n", stderr);
        return 1;
    }
    puts("Host file binding passed.");
    return 0;
}
