#!/bin/sh
set -eu
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-socket-events.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
export ZEN_STD="${ZEN_STD:-$PWD/std}"
native="$ZEN_STD/native"
for compiler in "$@"; do
    for source in "$ZEN_STD"/mem.z "$ZEN_STD"/atomic_words.z "$ZEN_STD"/os_posix.z "$ZEN_STD"/os.z "$ZEN_STD"/ascii.z "$ZEN_STD"/sock.z \
                  tests/compiler/socket_events_client.z; do
        "$compiler" --emit=c --interfaces "$out" "$source" > "$out/$(basename "$source" .z).c"
    done
    "${CC:-cc}" -std=c11 -O2 -I"$native" "$out"/*.c "$native/atomic_words.c" \
        "$native/sock.c" tests/compiler/check-socket-events.c -o "$out/check"
    (cd "$out" && ./check)
done
