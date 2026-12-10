#define _GNU_SOURCE
#include "byte-writer.c"

#undef NDEBUG
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const uint8_t payload[] = {0x29, 0, 0xff};

static void check_memory(void) {
    struct zen_record_ByteWriter writer = zen_buffer_writer(zen_system_allocator());
    const struct zen_slice_u8 prefix = {payload, 2};
    const struct zen_slice_u8 suffix = {payload + 2, 1};
    assert(!zen_writer_write(&writer, prefix).present);
    assert(!zen_writer_write(&writer, suffix).present);
    const struct zen_slice_u8 bytes = {writer.field_buffer.field_block.field_address, writer.field_buffer.field_len};
    assert(bytes.len == sizeof(payload) && memcmp(bytes.bytes, payload, bytes.len) == 0);
    zen_writer_release(writer);
}

static void check_file(void) {
    FILE *file = tmpfile();
    assert(file);
    struct zen_record_ByteWriter writer = zen_file_writer((size_t)fileno(file));
    assert(!zen_writer_write(&writer, (struct zen_slice_u8){payload, sizeof(payload)}).present);
    zen_writer_release(writer);
    rewind(file);
    uint8_t buffer[sizeof(payload)];
    assert(fread(buffer, 1, sizeof(buffer), file) == sizeof(buffer));
    assert(memcmp(buffer, payload, sizeof(buffer)) == 0);
    assert(fclose(file) == 0);
}

static void check_partial_write(void) {
    int ends[2];
    assert(pipe2(ends, O_NONBLOCK) == 0);
    const int capacity = fcntl(ends[1], F_GETPIPE_SZ);
    assert(capacity > 0);

    struct zen_record_ByteWriter writer = zen_file_writer((size_t)ends[1]);
    const size_t offered = (size_t)capacity + 1;
    uint8_t *buffer = malloc(offered);
    assert(buffer);
    memset(buffer, 0xab, offered);
    buffer[offered - 1] = 0xcd;
    const struct zen_res_record_WriteError result =
        zen_writer_write(&writer, (struct zen_slice_u8){buffer, offered});
    assert(result.present);
    assert(result.value.field_code == zen_write_would_block());
    const size_t accepted = result.value.field_accepted;
    assert(accepted == (size_t)capacity);

    for (size_t consumed = 0; consumed < accepted;) {
        const ssize_t count = read(ends[0], buffer + consumed, accepted - consumed);
        assert(count > 0);
        consumed += (size_t)count;
    }
    assert(!zen_writer_write(&writer, (struct zen_slice_u8){buffer + accepted, offered - accepted}).present);
    uint8_t last;
    assert(read(ends[0], &last, 1) == 1 && last == 0xcd);

    free(buffer);
    zen_writer_release(writer);
    assert(close(ends[0]) == 0);
    assert(close(ends[1]) == 0);
}

static void check_failed_write(void) {
    struct zen_record_ByteWriter writer = zen_file_writer(SIZE_MAX);
    const struct zen_res_record_WriteError result =
        zen_writer_write(&writer, (struct zen_slice_u8){payload, sizeof(payload)});
    assert(result.present);
    assert(result.value.field_code == zen_write_file_failed() && result.value.field_accepted == 0);
    zen_writer_release(writer);
}

int main(void) {
    check_memory();
    check_file();
    check_partial_write();
    check_failed_write();
    puts("Byte writer passed memory, file, partial retry, and write failure checks.");
    return 0;
}
