#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

extern size_t zen_import_span_begin(size_t begin, size_t end);

int main(void) {
    const size_t begin = UINT64_C(0x100000000);
    if (zen_import_span_begin(begin, begin + 3) != begin) return 1;
    puts("Caller linked against the separately compiled Span library.");
    return 0;
}
