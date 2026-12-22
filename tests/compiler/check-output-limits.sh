#!/bin/sh
set -eu
zen=${1:?pass a self-hosted Zen compiler}
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT

# One public declaration fits in a block. Its C implementation does not.
echo 'five* = () usize { 5 }' > "$out/a.z"
awk 'BEGIN { for (i = 0; i < 40; i++) printf "helper%d = () usize { %d }\n", i, i }' >> "$out/a.z"
echo lastgood > "$out/previous"
cp "$out/previous" "$out/a.c"

limited() {
    blocks=$1
    destination=$2
    shift 2
    status=0
    # Limit only the compiler. Capture stderr through a pipe so it can still report errors.
    error=$(ulimit -c 0 && ulimit -f "$blocks" && exec "$zen" "$@" 2>&1) || status=$?
    if [ "$status" != 1 ] || ! printf '%s\n' "$error" | grep -Fq "could not write output $destination"; then
        echo "Expected a write failure for $destination, got exit $status and '$error'" >&2
        exit 1
    fi
    cmp "$out/previous" "$out/a.c"
    test ! -e "$out/new.c"
    test ! -e "$out/out.zh"
    test -z "$(find "$out" -name '.zen-output.*' -print)"
}

limited 1 "$out/a.c" --emit=c "$out/a.z" -o "$out/a.c"
(trap '' XFSZ && limited 1 "$out/a.c" --emit=c "$out/a.z" -o "$out/a.c")
for mode in c ir; do
    status=0
    (ulimit -c 0 && ulimit -f 1 && exec "$zen" --emit="$mode" "$out/a.z") \
        >"$out/stdout" 2>"$out/error" || status=$?
    test "$status" = 1
    grep -Fq 'could not write output stdout: ' "$out/error"
done
set -- --batch-with-headers --jobs=2 --emit=c --interfaces "$out" -- "$out/a.z" "$out/new.c" "$out/out.zh"
limited 0 "$out/out.zh" "$@"
limited 1 "$out/new.c" "$@"

"$zen" --emit=c "$out/a.z" -o "$out/a.c"
"$zen" "$@"
cmp "$out/a.c" "$out/new.c"
printf 'five*: () usize\n' | cmp - "$out/out.zh"
