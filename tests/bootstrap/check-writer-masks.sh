#!/bin/sh
set -eu

writer=${1:?pass the Zen writer executable}
source=${2:?pass the tag_flags source}
invalid=${3:?pass the out-of-range mask source}
equality=${4:?pass the byte equality source}
guard=${5:?pass the guarded byte equality source}
equivalent=${6:?pass the parenthesized tag_flags source}
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

"$writer" < "$source" > "$scratch/tag-flags.c"
"$writer" < "$equivalent" > "$scratch/equivalent.c"
cmp "$scratch/tag-flags.c" "$scratch/equivalent.c"

status=0
"$writer" < "$source" 2> "$scratch/diagnostic" >&- || status=$?
test "$status" -eq 1
grep -Fx '0-0: compile error 5' "$scratch/diagnostic" > /dev/null

mask=0
while [ "$mask" -lt 256 ]; do
    sed "s/0x1f/$mask/" "$source" > "$scratch/input.z"
    "$writer" < "$scratch/input.z" > "$scratch/actual.c"
    printf '#include <stdint.h>\n\nuint8_t zen_tag_flags(uint8_t r0) {\n    return (uint8_t)(r0 & %s);\n}\n' \
        "$mask" > "$scratch/expected.c"
    if ! cmp -s "$scratch/expected.c" "$scratch/actual.c"; then
        printf 'Unexpected C output for byte mask %s\n' "$mask" >&2
        exit 1
    fi
    mask=$((mask + 1))
done
reject() {
    if "$writer" < "$1" > "$scratch/rejected.c" 2> "$scratch/diagnostic"; then
        printf 'Zen Sema accepted %s\n' "$1" >&2
        exit 1
    fi
    test ! -s "$scratch/rejected.c"
    grep -Fx "$2" "$scratch/diagnostic" > /dev/null
}

reject "$invalid" '34-39: compile error 4'
sed 's/) bool {/) u8 {/' "$equality" > "$scratch/wrong-result.z"
reject "$scratch/wrong-result.z" '37-39: compile error 2'
sed 's/masked = byte /masked = masked /' "$guard" > "$scratch/self-reference.z"
reject "$scratch/self-reference.z" '68-74: compile error 3'
sed 's/masked = byte /masked = marked /' "$guard" > "$scratch/forward-reference.z"
reject "$scratch/forward-reference.z" '68-74: compile error 3'
printf '%s\n' 'Zen checked all 256 masks, equivalent syntax, rejected input, and a failed write.'
