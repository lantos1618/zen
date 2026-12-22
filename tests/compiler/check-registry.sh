#!/bin/sh
set -eu

compiler=$1
shift
out=$(mktemp -d build/registry.XXXXXX)
trap 'rm -rf -- "$out"' EXIT
interfaces=$out/interfaces
mkdir "$interfaces"
cp build/compiler-interfaces/*.zh "$interfaces/"

generate() {
    "$compiler" --emit=c "$1" --interfaces "$interfaces" > "$out/generate.c"
    "${CC:-cc}" -std=c11 -Isrc/host "$out/generate.c" src/registry/entry.c src/host/zen_host_file.c -o "$out/generate"
    "$out/generate" types > "$interfaces/outputs.zh"
    cat "$2" > "$interfaces/registry.z"
    "$out/generate" dispatch >> "$interfaces/registry.z"

    # Native discovery must use the current imports and its own staged outputs.
    staged=$(mktemp -d "$out/staged.XXXXXX")
    cp "$interfaces"/*.zh "$staged/"
    mv "$staged/outputs.zh" "$staged/reference.zh"
    "$compiler" --batch-with-headers --jobs=3 --registry "$2" "$staged/outputs.zh" "$staged/registry.z" \
        --emit=c --interfaces "$staged" -- "$staged/registry.z" "$staged/registry.c" -
    cmp "$staged/reference.zh" "$staged/outputs.zh"
    cmp "$interfaces/registry.z" "$staged/registry.z"
    "$compiler" --emit=c "$interfaces/registry.z" --interfaces "$interfaces" > "$staged/expected.c"
    cmp "$staged/expected.c" "$staged/registry.c"
}

# The self-hosted generator must reproduce both seed artifacts byte for byte.
generate build/generate.z src/registry/imports.z
cmp build/compiler-interfaces/outputs.zh "$interfaces/outputs.zh"
cmp build/compiler-interfaces/registry.z "$interfaces/registry.z"

# Neither unchecked dispatch nor a failed batch may publish a partial registry.
echo 'bad = () usize { missing }' > "$out/bad.z"
reject_registry() {
    if "$compiler" --batch-with-headers --registry "$imports" "$out/outputs.zh" "$out/registry.z" \
        --emit=c --interfaces "$interfaces" -- "$@" 2> "$out/error"; then
        exit 1
    fi
    for file in outputs.zh registry.z registry.c bad.c; do test ! -e "$out/$file"; done
    test -z "$(find "$out" -name '.zen-output.*' -print)"
}
imports=src/registry/imports.z
reject_registry "$out/bad.z" "$out/bad.c" -
grep -q 'include the generated registry' "$out/error"
cp "$interfaces/registry.zh" "$out/"
reject_registry "$out/registry.z" "$out/registry.c" - "$out/bad.z" "$out/bad.c" -
grep -q 'unknown' "$out/error"
imports=$out/invalid-registry.z
echo 'ok = () usize { 0 }' > "$imports"
reject_registry "$out/registry.z" "$out/registry.c" -
grep -Fxq "$imports:0-19: backend registry accepts only import declarations" "$out/error"

# Add a standalone implementation through one import, without a hand-written header.
cp dev/examples/body_list.z "$out/"
./build/zen --emit=zh "$out/body_list.z" --interfaces "$interfaces" > "$interfaces/body_list.zh"
# Put the new target first to catch any reliance on C having tag zero.
echo '{BodyList, new_BodyList} = @pkg.local.body_list' > "$out/imports.z"
cat src/registry/imports.z >> "$out/imports.z"
printf '// No trailing newline' >> "$out/imports.z"
echo '{Stale} = @pkg.local.missing_module' > "$out/imports.zh"
cat "$out/imports.z" src/registry/generate.z > "$out/generate.z"
generate "$out/generate.z" "$out/imports.z"

for module in "$out/body_list.z" "$interfaces/registry.z" src/compiler/main.z src/compiler/compiler.z; do
    "$compiler" --emit=c "$module" --interfaces "$interfaces" > "$out/module.c"
    "${CC:-cc}" -std=c11 -c "$out/module.c" -o "$out/${module##*/}.o"
done
"${CC:-cc}" "$out"/*.o "$@" -o "$out/zen"
"$out/zen" --list-backends | grep -qx 'BodyList body-list'
# Inserting a new target must preserve binary output through both file and stdout paths.
"$compiler" --emit=mac-object tests/compiler/zen_usize_arithmetic.z -o "$out/reference.o"
"$out/zen" --emit=mac-object tests/compiler/zen_usize_arithmetic.z > "$out/extended.o"
cmp "$out/reference.o" "$out/extended.o"
cat > "$out/example.z" <<'EOF'
add = (x: usize) usize { x + 1 }
twice = (x: usize) usize { add(add(x)) }
artifact* = () Slice<u8> { @meta(twice).emit(Output.BodyList) }
EOF
"$out/zen" --emit=body-list "$out/example.z" > "$out/actual"
printf 'add 3\ntwice 3\nartifact 1\n' > "$out/expected"
cmp "$out/expected" "$out/actual"
"$out/zen" "$out/example.z" > "$out/example.c"
cat >> "$out/example.c" <<'EOF'
#include <stdio.h>
int main(void) {
    struct zen_slice_u8 bytes = zen_artifact();
    return fwrite(bytes.bytes, 1, bytes.len, stdout) != bytes.len;
}
EOF
"${CC:-cc}" -std=c11 "$out/example.c" -o "$out/example"
"$out/example" > "$out/actual"
printf 'twice 3\nadd 3\n' > "$out/expected"
cmp "$out/expected" "$out/actual"
echo '@meta(twice).emit(Output.BodyList)'
cat "$out/actual"
