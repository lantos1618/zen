#!/bin/sh
set -eu

seed=${1:?pass the C++ bootstrap followed by both Zen compilers}
fixtures=$(dirname "$0")/modules
out=$(mktemp -d build/header-check.XXXXXX)
trap 'rm -rf -- "$out"' EXIT
mkdir "$out/generated"
cp "$fixtures/spans.z" "$out/spans.z"

reject() {
    destination=$1
    role=$2
    mode=$3
    shift 3
    status=0
    "$compiler" "$mode" "$out/spans.z" "$@" -o "$destination" >"$out/stdout" 2>"$out/stderr" || status=$?
    test "$status" = 1
    test ! -s "$out/stdout"
    grep -Fq "output would overwrite the $role" "$out/stderr"
    grep -Fq "$destination" "$out/stderr"
    cmp "$fixtures/spans.expected.zh" "$out/spans.zh"
    cmp "$fixtures/spans.expected.zh" "$destination"
}

# Only the bootstrap exports .zh. Its first output becomes the next run's input.
compiler=$seed
"$seed" --emit=zh "$out/spans.z" -o "$out/spans.zh"
reject "$out/spans.zh" 'automatically discovered header' --emit=zh
ln "$out/spans.zh" "$out/alias.zh"
for compiler do
    reject "$out/alias.zh" 'automatically discovered header' --emit=c
    reject "$out/alias.zh" 'explicit header' --emit=c --header "$out/spans.zh"
done
for pass in 1 2; do
    "$seed" --emit=zh "$out/spans.z" -o "$out/generated/spans.zh"
    cmp "$fixtures/spans.expected.zh" "$out/generated/spans.zh"
done
