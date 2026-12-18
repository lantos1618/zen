#!/bin/sh
set -eu
compiler=$1
shift
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-arena.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export ZEN_STD="${ZEN_STD:-$PWD/std}"
tests=tests/bootstrap
for source in "$ZEN_STD/mem.z" "$ZEN_STD/atomic_words.z" "$ZEN_STD/arena.z" "$tests/arena_threads.z"; do
    "$compiler" --emit=c --interfaces "$work" "$source" > "$work/$(basename "$source" .z).c"
done
"${CC:-cc}" -std=c11 -O2 -pthread -I"$work" -I"$ZEN_STD/native" \
    "$work/mem.c" "$work/atomic_words.c" "$ZEN_STD/native/atomic_words.c" \
    "$work/arena.c" "$tests/check-arena.c" "$@" -o "$work/check"
"$work/check"
