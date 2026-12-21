#!/bin/sh
set -eu

: "${1:?pass a Zen-built compiler}"
source=$(dirname "$0")/zen_control_flow.z
scratch=$(mktemp -d build/output-limits.XXXXXX)
trap 'rm -rf -- "$scratch"' EXIT
printf 'previous output\n' > "$scratch/original"

for compiler do
    for mode in c ir; do
        "$compiler" --emit="$mode" "$source" > "$scratch/expected"
        # One block is 512 or 1024 bytes, depending on the shell.
        test "$(wc -c < "$scratch/expected")" -gt 1024
        output=$scratch/result.$mode
        for disposition in - ''; do
            cp "$scratch/original" "$output"
            status=0
            (
                trap "$disposition" XFSZ
                ulimit -f 1
                exec "$compiler" --emit="$mode" "$source" -o "$output"
            ) > "$scratch/stdout" 2> "$scratch/error" || status=$?
            test "$status" = 1
            test ! -s "$scratch/stdout"
            grep -Fq "zen-compiler: could not write output $output: " "$scratch/error"
            cmp "$scratch/original" "$output"
            test -z "$(find "$scratch" -name '.zen-output.*' -print)"
            "$compiler" --emit="$mode" "$source" -o "$output"
            cmp "$scratch/expected" "$output"
        done
        status=0
        (ulimit -f 1; exec "$compiler" --emit="$mode" "$source") \
            > "$scratch/stdout" 2> "$scratch/error" || status=$?
        test "$status" = 1
        grep -Fq 'zen-compiler: could not write output stdout: ' "$scratch/error"
    done
done
