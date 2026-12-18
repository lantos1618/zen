// Keep the native file loader, parser, interface discovery, and catalog builder.
// Replace only the final compilation call with the six exact byte slices it receives.
#include "../../src/compiler/driver.h"
#include "zen_host_file.h"

#include <stdlib.h>

struct zen_res_record_CompileError capture_inputs(
    struct zen_record_SystemAllocator mem, size_t fd, struct zen_variant_CompileOutput output,
    struct zen_record_BuildOptions build, bool extract_header, struct zen_slice_u8 path,
    struct zen_slice_u8 source, struct zen_slice_u8 cst, struct zen_slice_u8 interface_source,
    struct zen_slice_u8 interface_cst, struct zen_slice_u8 header_source, struct zen_slice_u8 header_cst) {
    (void)mem;
    (void)output;
    (void)build;
    (void)extract_header;
    (void)path;
    const struct zen_slice_u8 input[] = {source, cst, interface_source, interface_cst, header_source, header_cst};
    for (size_t i = 0; i < 6; ++i) {
        uint8_t length[4];
        if (input[i].len > UINT32_MAX) exit(1);
        write_le(length, sizeof length, input[i].len);
        if (!zen_host_write_slice(fd, length, sizeof length) ||
            !zen_host_write_slice(fd, input[i].bytes, input[i].len)) exit(1);
    }
    return (struct zen_res_record_CompileError){0};
}
