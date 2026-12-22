#!/bin/sh
set -eu
zen=${1:?pass a Zen compiler}
export ZEN_STD="$PWD/std"
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-wgsl.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT

# Reverse field order and use a private, renamed math binding in the sibling.
cat >"$out/shader.z" <<'ZEN'
Pair* = { x*: f32, y*: f32 }
wave: (a: f32) f32 = ffi(c.symbol("math.h", "sinf"))
shade* = (p: Pair) Pair {
    i :: f32 = 0.0;
    while(i < 2.0, {
        i = i + 1.0;
        i < p.y ? Pair(y: i, x: wave(p.x))
    });
    Pair(x: i, y: p.y)
}
ZEN
cat >"$out/main.z" <<'ZEN'
{Pair, shade} = @pkg.local.shader
outside = (x: usize) usize { x + 1 }
source* = () Slice<u8> { @meta(shade).emit(Output.Wgsl) }
ZEN
"$zen" --emit=wgsl "$out/shader.z" -o "$out/shader.wgsl"
grep -Fq 'fn zen_shade(p0: zen_Pair) -> zen_Pair' "$out/shader.wgsl"
grep -Fq 'return zen_Pair(sin(p0.m0), v_i)' "$out/shader.wgsl"
grep -Fq 'while (v_i < 2.0f)' "$out/shader.wgsl"
embedded() {
    "$zen" --emit=c "$out/main.z" -o "$out/main.c"
    cat >>"$out/main.c" <<'C'
#include <stdio.h>
int main(void) {
    struct zen_slice_u8 text = zen_source();
    return fwrite(text.bytes, 1, text.len, stdout) != text.len;
}
C
    "${CC:-cc}" -std=c11 "$out/main.c" -lm -o "$out/read"
    "$out/read" >"$out/embedded"
}
embedded
cmp "$out/shader.wgsl" "$out/embedded"

# A native host can use libm while a web build targets the GPU directly.
# Both paths must generate the same shader from the private sibling helper.
{
    echo '{target} = @pkg.builtin'
    sed 's/ffi(c.symbol("math.h", "sinf"))/target.os ? | .Web => ffi(gpu.intrinsic("sin")) | _ => &/' "$out/shader.z"
} >"$out/portable.z"
for os in web linux; do
    "$zen" --target-os="$os" --emit=wgsl "$out/portable.z" -o "$out/$os.wgsl"
    cmp "$out/shader.wgsl" "$out/$os.wgsl"
done

# Check that the web selector really chose the intrinsic, then exercise a
# JS host that embeds the sibling's WGSL without importing any math symbols.
"$zen" --target-os=web --emit=ir "$out/portable.z" | grep -Fq '= gpu.intrinsic("sin")'
echo 'helper* = (x: f32) f32 { x + 2.0 }' >>"$out/portable.z"
sed 's/{Pair, shade} = @pkg.local.shader/{Pair, shade, helper} = @pkg.local.portable/' "$out/main.z" >"$out/gpu.z"
"$zen" --target-os=web --emit=js "$out/gpu.z" -o "$out/gpu.mjs"

# One import feeds native libm, a JS host and its embedded shader.
cat >"$out/wave.z" <<'ZEN'
{sin, atan2} = @pkg.std.math
wave* = (x: f32, y: f32) f32 { atan2(sin(y), x) }
ZEN
"$zen" --emit=c --header std/math.zh std/math.z -o "$out/math.c"
"$zen" --emit=c "$out/wave.z" -o "$out/wave.c"
cat >>"$out/wave.c" <<'C'
#include <math.h>
int main(void) { return !(fabsf(zen_wave(2, 1) - atan2f(sinf(1), 2)) <= 1e-6f); }
C
"${CC:-cc}" -std=c11 "$out/wave.c" "$out/math.c" -lm -o "$out/wave"
"$out/wave"
cat >"$out/host.z" <<'ZEN'
{wave} = @pkg.local.wave
sample* = (x: f32, y: f32) f32 { wave(x, y) }
source* = () Slice<u8> { @meta(wave).emit(Output.Wgsl) }
ZEN
"$zen" --target-os=web --emit=js "$out/host.z" -o "$out/host.mjs"
"$zen" --target-os=web --emit=wgsl "$out/wave.z" -o "$out/wave.wgsl"
grep -Fq 'return atan2(sin(p1), p0);' "$out/wave.wgsl"

# A local module with identical signatures must still use the supplied functions.
cp std/math.zh "$out/math.zh"
sed 's/@pkg.std.math/@pkg.local.math/' "$out/wave.z" >"$out/local.z"
"$zen" --interfaces "$out" --emit=js "$out/local.z" -o "$out/local.mjs"
if "$zen" --interfaces "$out" --emit=wgsl "$out/local.z" >"$out/output" 2>"$out/error"; then
    echo 'translated local math as standard intrinsics' >&2
    exit 1
fi
grep -Fq 'selected output does not support this function' "$out/error"
node --input-type=module - "$out" <<'JS'
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
const base = pathToFileURL(process.argv[2] + '/');
const gpu = await import(new URL('gpu.mjs', base));
assert.equal(gpu.helper(3), 5);
assert.equal(gpu.shade, undefined);
assert.deepEqual(Buffer.from(gpu.source()), readFileSync(new URL('shader.wgsl', base)));
const {sample, source} = await import(new URL('host.mjs', base));
assert.equal(sample(2, 1), Math.fround(Math.atan2(Math.fround(Math.sin(1)), 2)));
assert.deepEqual(Buffer.from(source()), readFileSync(new URL('wave.wgsl', base)));
const {instantiate} = await import(new URL('local.mjs', base));
assert.equal(instantiate({sin: x => x + 3, atan2: (y, x) => y * x}).wave(2, 1), 8);
JS

# Stage generation follows the function and uniform types, independent of any
# playground naming conventions. The fourth color field carries alpha.
cat >"$out/main.z" <<'ZEN'
Fullscreen = { group: usize, binding: usize }
Scene = { width: f32, height: f32, intensity: f32, alpha: f32 }
Color = { r: f32, g: f32, b: f32, a: f32 }
paint = (x: f32, y: f32, scene: Scene) Color {
    Color(r: x / scene.width, g: y / scene.height, b: scene.intensity, a: scene.alpha)
}
source* = () Slice<u8> {
    layout = Fullscreen(binding: 7, group: 2);
    @meta(paint).emit(Output.Wgsl, layout)
}
ZEN
embedded
grep -Fq '@group(2) @binding(7) var<uniform> uniforms: zen_Scene;' "$out/embedded"
grep -Fq '@vertex fn vertex(' "$out/embedded"
grep -Fq '@fragment fn fragment(' "$out/embedded"
grep -Fq 'let color = zen_paint(pixel.x, pixel.y, uniforms);' "$out/embedded"
grep -Fq 'return vec4f(color.m0, color.m1, color.m2, color.m3);' "$out/embedded"

reject() {
    if "$zen" --emit="${2:-wgsl}" "$out/bad.z" >"$out/output" 2>"$out/error"; then
        echo "Unexpected WGSL output for $1" >&2
        exit 1
    fi
    test ! -s "$out/output"
    grep -Fq "${3:-selected output does not support this function}" "$out/error"
}
sed 's/group: 2/group: 4/' "$out/main.z" >"$out/bad.z"
reject 'bind group out of range' c 'fullscreen requires group'
sed 's/binding: 7/binding: 1000/' "$out/main.z" >"$out/bad.z"
reject 'binding out of range' c 'fullscreen requires group'
sed 's/(x: f32, y: f32, scene: Scene)/(scene: Scene, x: f32, y: f32)/' "$out/main.z" >"$out/bad.z"
reject 'pixel coordinates in wrong slots' c 'expected (x: f32, y: f32'
sed 's/Scene = { /Scene = { extra: f32, /' "$out/main.z" >"$out/bad.z"
reject 'misaligned uniforms' c 'uniforms in groups of four'
sed 's/intensity: f32/intensity: bool/;s/b: scene.intensity/b: 1.0/' "$out/main.z" >"$out/bad.z"
reject 'boolean uniform' c 'flat f32 fields'
sed 's/Color = { /Color = { extra: f32, /;s/Color(r:/Color(extra: 0.0, r:/' "$out/main.z" >"$out/bad.z"
reject 'five color components' c 'Rgb or Rgba'
sed 's/layout = Fullscreen/layout ::= Fullscreen/' "$out/main.z" >"$out/bad.z"
reject 'runtime layout' c 'expected a constant Fullscreen'
sed 's/Fullscreen/Other/g' "$out/main.z" >"$out/bad.z"
reject 'unrelated options record' c 'expected a constant Fullscreen'
sed 's/Output.Wgsl/Output.Js/' "$out/main.z" >"$out/bad.z"
reject 'layout for another backend' c 'expected a constant Fullscreen'

# A host call needs both an approved symbol and the corresponding prototype.
sed 's/math.h/other.h/' "$out/shader.z" >"$out/bad.z"
reject 'unknown library'
sed 's/sinf/atan2f/' "$out/shader.z" >"$out/bad.z"
reject 'wrong arity'
for name in atan2 unknown; do
    sed "s/ffi(c.symbol(\"math.h\", \"sinf\"))/ffi(gpu.intrinsic(\"$name\"))/" "$out/shader.z" >"$out/bad.z"
    reject "invalid GPU intrinsic $name"
done
echo 'increment* = (x: usize) usize { x + 1 }' >"$out/bad.z"
reject 'checked integer arithmetic'
