#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

size_t zen_trace_nested_loops(size_t fd, size_t outer_limit, size_t inner_limit, size_t stop_at);
size_t zen_trace_empty_loop(size_t fd);
size_t zen_trace_variant_match(size_t fd, size_t tag);
size_t zen_trace_optional_match(size_t fd, bool present);
size_t zen_trace_boolean_match(size_t fd, size_t limit);
size_t zen_trace_fallible_loop(size_t fd, size_t limit, size_t fail_at);
size_t zen_trace_record_operands(size_t fd, bool enabled);
size_t zen_trace_indirect_record(size_t fd, size_t value);
size_t zen_trace_record_arguments(size_t fd, size_t value);
size_t zen_trace_inline_methods(size_t fd, size_t value);

enum probe {
    nested_loops, empty_loop, variant_match, optional_match, boolean_match, fallible_loop,
    record_operands, indirect_record, record_arguments, inline_methods
};

static const char *const probe_names[] = {
    [nested_loops] = "trace_nested_loops",
    [empty_loop] = "trace_empty_loop",
    [variant_match] = "trace_variant_match",
    [optional_match] = "trace_optional_match",
    [boolean_match] = "trace_boolean_match",
    [fallible_loop] = "trace_fallible_loop",
    [record_operands] = "trace_record_operands",
    [indirect_record] = "trace_indirect_record",
    [record_arguments] = "trace_record_arguments",
    [inline_methods] = "trace_inline_methods",
};

struct example {
    const char *name;
    enum probe probe;
    size_t first, second, third;
    size_t result;
    const char *trace;
};

static size_t execute(const struct example *example, int fd) {
    switch (example->probe) {
    case nested_loops:
        return zen_trace_nested_loops((size_t)fd, example->first, example->second, example->third);
    case empty_loop:
        return zen_trace_empty_loop((size_t)fd);
    case variant_match:
        return zen_trace_variant_match((size_t)fd, example->first);
    case optional_match:
        return zen_trace_optional_match((size_t)fd, example->first != 0);
    case boolean_match:
        return zen_trace_boolean_match((size_t)fd, example->first);
    case fallible_loop:
        return zen_trace_fallible_loop((size_t)fd, example->first, example->second);
    case record_operands:
        return zen_trace_record_operands((size_t)fd, example->first != 0);
    case indirect_record:
        return zen_trace_indirect_record((size_t)fd, example->first);
    case record_arguments:
        return zen_trace_record_arguments((size_t)fd, example->first);
    case inline_methods:
        return zen_trace_inline_methods((size_t)fd, example->first);
    }
    return SIZE_MAX;
}

static bool check(const struct example *example) {
    int pipe_fds[2];
    if (pipe(pipe_fds) != 0) {
        perror("pipe");
        return false;
    }
    const size_t result = execute(example, pipe_fds[1]);
    close(pipe_fds[1]);
    char trace[64];
    size_t length = 0;
    ssize_t count = 0;
    while (length < sizeof(trace)) {
        count = read(pipe_fds[0], trace + length, sizeof(trace) - length);
        if (count <= 0) break;
        length += (size_t)count;
    }
    close(pipe_fds[0]);
    if (count < 0) {
        perror("read");
        return false;
    }
    if (result == example->result && length == strlen(example->trace) &&
        memcmp(trace, example->trace, length) == 0) {
        printf("%s\t%s\t%zu\t%zu\t%zu\t%zu\t", probe_names[example->probe], example->name,
               example->first, example->second, example->third, result);
        for (size_t index = 0; index < length; ++index) printf("%02x", (unsigned char)trace[index]);
        putchar('\n');
        return true;
    }
    fprintf(stderr, "%s returned %zu and wrote \"%.*s\", expected %zu and \"%s\"\n",
            example->name, result, (int)length, trace, example->result, example->trace);
    return false;
}

int main(void) {
    const struct example examples[] = {
        {"outer condition false on entry", nested_loops, 0, 2, SIZE_MAX, 0, "OD"},
        {"inner condition false on entry", nested_loops, 2, 0, SIZE_MAX, 0, "OINOINOD"},
        {"backedges recheck both conditions", nested_loops, 2, 2, SIZE_MAX, 4, "OIBIBINOIBIBINOD"},
        {"inner guard returns from the function", nested_loops, 2, 2, 3, 3, "OIBIBINOIB"},
        {"empty loop body", empty_loop, 0, 0, 0, 7, "QD"},
        {"ignore variant payload", variant_match, 0, 0, 0, 3, "VA"},
        {"bind variant payload", variant_match, 2, 0, 0, 10, "VC"},
        {"wildcard before explicit tag", variant_match, 1, 0, 0, 99, "VW"},
        {"wildcard after explicit tag", variant_match, 3, 0, 0, 99, "VW"},
        {"wildcard covers final tag", variant_match, 4, 0, 0, 99, "VW"},
        {"missing optional", optional_match, 0, 0, 0, 7, "PND"},
        {"present optional", optional_match, 1, 0, 0, 24, "PSD"},
        {"false Boolean match", boolean_match, 1, 0, 0, 7, "QF"},
        {"true Boolean match", boolean_match, 2, 0, 0, 8, "QT"},
        {"fallible loop returns its success payload", fallible_loop, 2, SIZE_MAX, 0, 2, "TBTBTDS"},
        {"error before the first iteration", fallible_loop, 3, 0, 0, 10, "TE"},
        {"error on a backedge preserves its payload", fallible_loop, 3, 2, 0, 12, "TBTBTE"},
        {"error when the loop would otherwise exit", fallible_loop, 2, 2, 0, 12, "TBTBTE"},
        {"short circuit skips record and comparison operands", record_operands, 0, 0, 0, 0, "N"},
        {"record fields evaluate in source order before the right operand", record_operands, 1, 0, 0, 9, "SFRY"},
        {"indirect record on stack survives forwarding and return", indirect_record, 5, 0, 0, 7, "R"},
        {"stack record captures its value before a later argument mutates it", record_arguments, 5, 0, 0, 6556, "MR"},
        {"records scope inline methods independently of field order", inline_methods, 6, 0, 0, 13, "M"},
    };
    alarm(10);
    bool passed = true;
    for (size_t index = 0; index < sizeof(examples) / sizeof(examples[0]); ++index) {
        if (!check(&examples[index])) passed = false;
    }
    return passed ? 0 : 1;
}
