#!/bin/sh
set -eu

out=$(mktemp -d build/starter.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

# The bootstrap supplies a linked executable. Zen emits the two modules separately.
case "${2:-package}" in
    package) program=$1 ;;
    c) ext=c ;;
    mac-arm64) ext=s ;;
    mac-object) ext=o ;;
    *) echo "unknown starter target: $2" >&2; exit 1 ;;
esac

if [ "${2:-package}" != package ]; then
    cp zen-starter/src/main.zh "$out/starter.zh"
    "$1" --batch --emit="$2" --interfaces "$out" -- \
        zen-starter/src/main.z "$out/starter.$ext" zen-starter/src/cli.z "$out/cli.$ext"
    cat > "$out/main.c" <<'EOF'
#include <stdint.h>
extern uint8_t zen_main(void);
int main(void) { return zen_main(); }
EOF
    program=$out/triage
    "${CC:-cc}" -std=c11 -Isrc/host "$out/main.c" "$out/starter.$ext" "$out/cli.$ext" \
        build/obj/zen-host-file.o -o "$program"
fi

"$program" > "$out/actual"
printf '%s\n' 'Queue for support' | cmp - "$out/actual"
