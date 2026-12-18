#!/bin/sh
set -eu
compiler=$1
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-os.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export ZEN_STD="${ZEN_STD:-$PWD/std}"
native="$ZEN_STD/native"
for source in "$ZEN_STD"/mem.z "$ZEN_STD"/atomic_words.z "$ZEN_STD"/os_posix.z "$ZEN_STD"/os.z "$ZEN_STD"/sock.z tests/bootstrap/os_client.z; do
    "$compiler" --emit=c --target-os=macos --interfaces "$work" "$source" > "$work/$(basename "$source" .z).c"
done
"${CC:-cc}" -std=c11 -O2 -Dread=test_read -Dwrite=test_write -c "$native/os_posix.c" -o "$work/io.o"
"${CC:-cc}" -std=c11 -O2 -I"$native" "$work"/*.c "$work/io.o" "$native/atomic_words.c" "$native/sock.c" tests/bootstrap/check-os.c -o "$work/check"
"$work/check"
echo "Descriptor I/O preserved allocation ownership across short writes, EINTR, EOF and EAGAIN."
