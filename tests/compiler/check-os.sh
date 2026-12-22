#!/bin/sh
set -eu
compiler=$1
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-os.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export ZEN_STD="${ZEN_STD:-$PWD/std}"
native="$ZEN_STD/native"
for source in "$ZEN_STD"/mem.z "$ZEN_STD"/atomic_words.z "$ZEN_STD"/os.z "$ZEN_STD"/ascii.z "$ZEN_STD"/sock.z \
              "$ZEN_STD"/writer.z "$ZEN_STD"/stream.z tests/compiler/os_client.z tests/compiler/writer_client.z; do
    "$compiler" --emit=c --target-os=macos --interfaces "$work" "$source" > "$work/$(basename "$source" .z).c"
done
"$compiler" --emit=c --interfaces "$work" "$ZEN_STD/os_posix.z" > "$work/provider"
"${CC:-cc}" -std=c11 -O2 -Dread=test_read -Dwrite=test_write -x c -c "$work/provider" -o "$work/io.o"
"${CC:-cc}" -std=c11 -O2 -I"$native" "$work"/*.c "$work/io.o" "$native/atomic_words.c" "$native/sock.c" tests/compiler/check-os.c -o "$work/check"
"$work/check"
# A range needs a count and a buffer needs a writable address. Reject a
# mismatched binding before it can shift argument registers at the call site.
for binding in \
    'wrong: (fd: i32, bytes: Slice<u8>, start: usize) usize = ffi(.ByteRange, c.symbol("unistd.h", "write"))' \
    'wrong: (fd: i32, bytes: Slice<u8>, length: usize) usize = ffi(.Buffer, c.symbol("unistd.h", "read"))' \
    'wrong: (fd: i32) i32 = ffi(.Load, c.symbol("errno.h", "__error"))' \
    'wrong: () usize = ffi(.Value, c.symbol("errno.h", "errno"))'; do
    echo "$binding" > "$work/reject.z"
    if "$compiler" --emit=c "$work/reject.z" > "$work/out" 2> "$work/error"; then
        echo "accepted $binding" >&2
        exit 1
    fi
    grep -q 'unsupported native function signature' "$work/error"
done
cat > "$work/drop.z" <<'ZEN'
{Allocation} = @pkg.std.mem
{FileDescriptor} = @pkg.std.os
{copy, CopyStep} = @pkg.std.stream
{Writer} = @pkg.std.writer
broken* = (input: FileDescriptor, output: Writer, storage: Allocation) bool {
    input.copy(output, storage);
    true
}
ZEN
if "$compiler" --emit=c --interfaces "$work" "$work/drop.z" > "$work/out" 2> "$work/error"; then
    echo "accepted a copy that drops its allocation" >&2
    exit 1
fi
grep -Eq 'owned (storage|value) must be' "$work/error"
echo "Descriptor I/O, writer progress and socket copy retries passed across EINTR, EOF and EAGAIN."
