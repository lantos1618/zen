#!/bin/sh
set -eu

out=$(mktemp -d build/starter.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

# The package build supplies a linked executable. Test each backend separately too.
case "${2:-package}" in
    package) program=$1 ;;
    c) ext=c ;;
    mac-arm64) ext=s ;;
    mac-object) ext=o ;;
    *) echo "unknown starter target: $2" >&2; exit 1 ;;
esac

if [ "${2:-package}" != package ]; then
    cp zen-starter/src/main.zh "$out/starter.zh"
    compiler=$1
    target=$2
    set -- zen-starter/src/main.z "$out/starter.$ext" zen-starter/src/cli.z "$out/cli.$ext"
    for module in stdout stdout_native os os_posix mem atomic_words; do
        set -- "$@" "std/$module.z" "$out/$module.$ext"
    done
    "$compiler" --batch --emit="$target" --interfaces "$out" -- "$@"
    program=$out/triage
    "${CC:-cc}" -std=c11 -Istd/native -x c - -x none "$out"/*."$ext" std/native/atomic_words.c -o "$program" <<'EOF'
#include <stdint.h>
extern uint8_t zen_main(void);
int main(void) { return zen_main(); }
EOF
fi

"$program" > "$out/actual"
printf '%s\n' 'Queue for support' | cmp - "$out/actual"
