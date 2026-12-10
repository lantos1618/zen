#!/bin/sh
set -eu

seed=${1:?pass the C++ bootstrap}
zen=${2:?pass the Zen compiler}
relinked=${3:?pass the relinked Zen compiler}
fixtures=$(dirname "$0")/modules/discovery
scratch=$(mktemp -d build/interface-check.XXXXXX)
trap 'rm -rf -- "$scratch"' EXIT

cp "$fixtures/box.zh" "$fixtures/cycle_a.zh" "$fixtures/cycle_b.zh" "$scratch/"
ln -s cycle_a.zh "$scratch/alias_a.zh"
ln -s "$(cd "$fixtures" && pwd)/token.zh" "$scratch/token-alias.zh"
mkdir "$scratch/invalid"
cp "$fixtures/box.zh" "$scratch/invalid/box.zh"
cp "$fixtures/invalid_token.zh" "$scratch/invalid/token.zh"
mkdir "$scratch/malformed"
cp "$fixtures/box.zh" "$scratch/malformed/box.zh"
cp "$fixtures/malformed_token.zh" "$scratch/malformed/token.zh"

reject() {
    candidate=$1
    input=$2
    diagnostic=$3
    shift 3
    status=0
    "$candidate" --emit=c "$fixtures/$input" "$@" > "$scratch/output" 2> "$scratch/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$scratch/output" ] || ! grep -Fq -- "$diagnostic" "$scratch/error"; then
        printf 'Unexpected interface resolution for %s with %s (exit %s)\n' "$input" "$candidate" "$status" >&2
        cat "$scratch/error" >&2
        exit 1
    fi
}

for compiler in "$seed" "$zen" "$relinked"; do
    "$compiler" --emit=c "$fixtures/client.z" --interfaces "$fixtures/" > "$scratch/client.c"
    "$compiler" --emit=c "$fixtures/client.z" --interfaces "$fixtures/" -o "$scratch/client-file.c" > "$scratch/stdout"
    cmp "$scratch/client.c" "$scratch/client-file.c"
    test ! -s "$scratch/stdout"
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror "$scratch/client.c" "$fixtures/check.c" -o "$scratch/check"
    "$scratch/check"
    reject "$compiler" client.z "$scratch/token.zh" --interfaces "$scratch"
    reject "$compiler" qualified.z 'bootstrap imports require a sibling module name' --interfaces "$scratch"
    reject "$compiler" cycle.z "$scratch/cycle_b.zh:11-18: cyclic interface import" --interfaces "$scratch"
    reject "$compiler" client.z "$scratch/invalid/token.zh:18-25:" --interfaces "$scratch/invalid"
    reject "$compiler" client.z "$scratch/malformed/token.zh:26-27: invalid Zen syntax" --interfaces "$scratch/malformed"
    reject "$compiler" client.z "$scratch/invalid/token.zh:18-25:" \
        --interfaces "$scratch/invalid" -o "$scratch/client-file.c"
    cmp "$scratch/client.c" "$scratch/client-file.c"
    reject "$compiler" client.z 'output would overwrite the source' \
        --interfaces "$fixtures/" -o "$scratch/token-alias.zh"
    test -L "$scratch/token-alias.zh"

    [ "$compiler" != "$seed" ] || continue
    reject "$compiler" use_box.z "$fixtures/boxed.zh:64-76: unknown name" --interfaces "$fixtures"
    "$compiler" --header "$fixtures/client.zh" --interfaces "$fixtures" \
        < "$fixtures/client.z" > "$scratch/explicit.c"
    cmp "$scratch/client.c" "$scratch/explicit.c"
done
