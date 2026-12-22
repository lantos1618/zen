#!/bin/sh
set -eu

project=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
cd "$project"
cp -R Makefile src std "$scratch"
cd "$scratch"

build() {
    if ! make -j2 "$@" > build.log 2>&1; then
        tail -40 build.log >&2
        exit 1
    fi
}

printf 'Preparing reference compiler · %s · make -j2\n' "$(uname -sm)"
cc --version | head -1
build build/zen-relinked
mv build reference
make -s zen-self-files > inventory
{ read -r sources; read -r host; } < inventory
target_os=linux
if [ "$(uname -s)" = Darwin ]; then target_os=macos; fi

# Split the same modules over two workers. Each worker shares parsed interfaces
# within its batch. Make compiles std/mem.z separately with its fixture rule.
emit_batch() {
    worker=$1
    set --
    for source in $sources; do
        [ "$source" = std/mem.z ] && continue
        worker=$((1 - worker))
        [ "$worker" = 0 ] || continue
        name=${source##*/}
        set -- "$@" "$source" "build/zen-${name%.z}-self.c"
    done
    ./build/zen-compiler --batch --target-os="$target_os" --emit=c --interfaces build/compiler-interfaces -- "$@" 2> "worker-$worker.log" ||
        { cat "worker-$worker.log" >&2; return 1; }
}

# Keep the previous generation and the bootstrap interface tool as inputs.
generation() {
    mode=$1
    batch=${2:-}
    mkdir -p build/obj
    cp -p reference/zen build/zen
    cp previous build/zen-compiler
    if [ "$mode" = cached ]; then
        cp -Rp reference/compiler-interfaces reference/generate reference/generate.z reference/generate.c build/
        for object in $host; do cp -p "reference/${object#build/}" "$object"; done
    fi
    set -- -o build/zen -o build/zen-compiler
    start=$(date +%s%N)
    if [ "$batch" = batch ]; then
        build "$@" zen-self-inputs
        emit_batch 0 &
        first=$!
        emit_batch 1
        wait "$first"
    fi
    build "$@" build/zen-relinked
    ms=$(( ($(date +%s%N) - start) / 1000000 ))
    for file in reference/zen-*-self.c reference/zen-std-mem.c; do
        cmp "$file" "build/${file#reference/}"
    done
    cmp previous build/zen-relinked
    mv build/zen-relinked previous
    rm -rf build
    printf '%s\n' "$ms"
}

series() {
    printf 'C (%s%s) ' "$1" "${2:+, $2}"
    for run in 1 2 3; do
        generation "$@"
    done > times
    printf '%s ms · median %s ms\n' "$(paste -sd ' ' times)" "$(sort -n times | sed -n 2p)"
}

cp reference/zen-relinked previous
series full
series cached
if [ "${BATCH:-0}" = 1 ]; then
    series full batch
    series cached batch
fi
