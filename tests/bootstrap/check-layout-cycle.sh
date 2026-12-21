#!/bin/sh
set -eu

zen=${1:?pass a Zen compiler}
out=$(mktemp -d build/layout-cycle.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

reject_cycle() {
    status=0
    "$zen" > "$out/output" 2> "$out/error" || status=$?
    test "$status" = 1
    test ! -s "$out/output"
    grep -Fqx "$1: record has a recursive by-value layout" "$out/error"
}

# The wrapper depends on the cycle but is not a member of it.
box='Box = { child: Left }'
left='Left = { right: Right }'
right='Right = { left: Left }'
printf '%s\n' "$box" "$left" "$right" | reject_cycle 22-26
printf '%s\n' "$right" "$left" "$box" | reject_cycle 0-5
reject_cycle 0-4 < "$(dirname "$0")/reject_recursive_layout.z"

# A chain can lead to a self-reference or a valid leaf.
awk 'BEGIN { for (i = 0; i < 64; i++) printf "R%d = { next: R%d }\n", i, i+1 }' > "$out/chain"
offset=$(wc -c < "$out/chain")
{ cat "$out/chain"; echo 'R64 = { next: R64 }'; } | reject_cycle "$((offset))-$((offset+3))"
echo 'R64 = { value: usize }' >> "$out/chain"
"$zen" < "$out/chain" > "$out/forward.c"
awk '{ line[NR]=$0 } END { for (i = NR; i > 0; i--) print line[i] }' "$out/chain" | "$zen" > "$out/reverse.c"
test "$(grep -c '^struct zen_record_R' "$out/forward.c")" = 65
cmp "$out/forward.c" "$out/reverse.c"
