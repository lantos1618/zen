#ifndef __APPLE__
#define _POSIX_C_SOURCE 200809L
#endif

#include "mac_link_driver.h"
#include "native_driver.h"
#include "zen_host_file.h"

#include <sys/stat.h>
#include <unistd.h>

static const char read_binary[] = "rb";

static const char error_objects_pending[] = "zen-compiler: host objects not ready\n";
static const char error_read_object[] = "cannot read object or output aliases input: %s\n";
static const char error_link_image[] = "could not link ARM64 Mach-O executable\n";
static const char error_buffer_object[] = "zen-compiler: could not buffer compiled object\n";

#ifdef ZEN_PROFILE_BUILD
static const char phase_objects[] = "objects";
static const char phase_link_signed[] = "link_signed";
#endif

// The host opens files and publishes the completed image. Zen handles the
// object format, symbol resolution, relocation and executable layout.

static bool append_size(struct zen_record_SourceBuffer *pack, size_t length) {
    if (!length || length > UINT32_MAX) return false;
    uint8_t prefix[4];
    write_le(prefix, sizeof prefix, (uint32_t)length);
    return zen_source_buffer_extend(pack, (struct zen_slice_u8){prefix, sizeof prefix});
}

static bool append_object(struct zen_record_SourceBuffer *pack, const char *path, struct file_identity destination) {
    FILE *input = fopen(path, read_binary);
    if (!input) return false;
    struct stat info;
    bool ok = !fstat(fileno(input), &info) && S_ISREG(info.st_mode) && info.st_size > 0 &&
        (uint64_t)info.st_size <= UINT32_MAX &&
        !same_file(destination, (struct file_identity){info.st_dev, info.st_ino, true, NULL});
    if (ok) {
        const uint32_t size = (uint32_t)info.st_size;
        const size_t before = pack->field_bytes.field_len;
        ok = append_size(pack, size)
            && read_source(input, pack) && pack->field_bytes.field_len == before + sizeof size + size;
    }
    fclose(input);
    return ok;
}

// Make builds the host in parallel. Only its success token authorizes opening
// these paths, which could still contain objects from a previous invocation.
static bool collect_objects(const struct mac_build *build, struct zen_record_SourceBuffer *pack) {
    if (build->pending && !finish_host_jobs(build->pending)) return false;
    if (build->wait_for_objects) {
        enum { OBJECTS_READY = '1' };
        uint8_t ready;
        const size_t received = zen_host_read_chunk(STDIN_FILENO, &ready, sizeof ready);
        if (received != ZEN_READ_BIAS + sizeof ready || ready != OBJECTS_READY) {
            fputs(error_objects_pending, stderr);
            return false;
        }
    }
    for (size_t i = 0; i < build->count; ++i) {
        if (!append_object(pack, build->objects[i], build->output.identity)) {
            fprintf(stderr, error_read_object, build->objects[i]);
            return false;
        }
    }
    return true;
}

static bool stage_image(struct mac_build *build, struct zen_slice_u8 objects) {
    struct output_file *output = &build->output;
    build_phase(phase_objects);
    const int fd = open_output(output);
    if (fd < 0) return false;
    enum { PROGRAM_MODE = 0755 };
    bool ok = zen_link_mac((size_t)fd, objects) && !fchmod(fd, PROGRAM_MODE);
    if (!ok) fputs(error_link_image, stderr);
    build_phase(phase_link_signed);
    return close_output(output, fd) && ok;
}

// Objects follow command-line order, independent of worker completion order.
bool stage_mac(struct mac_build *build, const struct zen_result_8_Artifact_CompileError *modules, size_t count) {
    const struct zen_res_record_SourceBuffer storage = zen_source_buffer(zen_system_allocator(), 0);
    if (!storage.present) return false;
    struct zen_record_SourceBuffer pack = storage.value;
    bool ok = collect_objects(build, &pack);
    for (size_t i = 0; ok && i < count; ++i) {
        const struct zen_slice_u8 bytes = vector_bytes(&modules[i].value.ok.field_bytes);
        ok = append_size(&pack, bytes.len) && zen_source_buffer_extend(&pack, bytes);
        if (!ok) fputs(error_buffer_object, stderr);
    }
    if (ok) ok = stage_image(build, vector_bytes(&pack.field_bytes));
    zen_source_buffer_release(pack);
    return ok;
}
