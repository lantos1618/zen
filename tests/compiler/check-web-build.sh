#!/bin/sh
set -eu
zen=${1:?pass a Zen compiler}
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-web.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export ZEN_STD=${ZEN_STD:-"$PWD/std"}
export ZEN_BUILD_CACHE="$work/host"
mkdir "$work/lib" "$ZEN_BUILD_CACHE"
cat > "$work/build.z" <<'ZEN'
{Build, Artifact, Os} = @pkg.std.build
{Packages, local} = @pkg.std.dependency
{render} = @pkg.local.index

web = (os: Os) bool { os ? | .Web => true | _ => false }

build* = (b: Build) Artifact {
    app = b.executable("app", "main.z").output("index.html", render()).output("empty.txt", "");
    tools = b.executable("tools", "other.z").local("lib").use([local("factor", "value.z")]);
    native = b.executable("native", "missing.z").output("unused.txt", "ignored");
    web(b.host.os) || !web(b.target.os) ? native
    app.also(tools)
}
ZEN
cat > "$work/index.z" <<'ZEN'
render* = () Slice<u8> { "<main id=\"view\">Zen</main>\n" }
ZEN
cat > "$work/main.z" <<'ZEN'
{target} = @pkg.builtin
{message} = target.os ? | .Web => @pkg.local.web | _ => @pkg.local.unavailable
console: { log: (line: Slice<u8>) void } = ffi(js.import("console"))
main* = () void { console.log(message()) }
ZEN
echo 'message* = () Slice<u8> { "Zen on the web" }' > "$work/web.z"
cat > "$work/other.z" <<'ZEN'
{six} = @pkg.local.helper
{seven} = @pkg.remote.factor
main* = () usize { six() * seven() }
ZEN
echo 'six* = () usize { 6 }' > "$work/lib/helper.z"
echo 'seven* = () usize { 7 }' > "$work/value.z"

# Only the build script can use the host compiler. CC must never see the target sources.
built=$(CC=false "$zen" build "$work" --target web_wasm32 -O2 -o "$work/with spaces")
test ! -e "$built/obj"
test ! -e "$built/targets/native"
printf '%s\n' '<main id="view">Zen</main>' | cmp - "$built/targets/app/index.html"
test -f "$built/targets/app/empty.txt"
test ! -s "$built/targets/app/empty.txt"
test ! -e "$built/targets/tools/index.html"
for target in app tools; do
    for artifact in wat wasm js; do test -s "$built/targets/$target/main.$artifact"; done
done
echo '{"type":"module"}' > "$built/package.json"
node --input-type=module - "$built/targets" <<'JS'
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';
const run = async (name, env) => {
    const base = pathToFileURL(process.argv[2] + '/' + name + '/');
    const { default: main } = await import(new URL('main.js', base));
    return main(env, {}, readFileSync(new URL('main.wasm', base)));
};
const lines = [];
await run('app', { console: { log(line) { lines.push(line); } } });
assert.deepEqual(lines, ['Zen on the web']);
assert.equal(await run('tools', {}), 42n);
JS

reject() {
    if "$zen" build "$work" --target web_wasm32 -o "$work/rejected" "$@" >"$work/output" 2>"$work/error"; then
        echo "unexpected web package success" >&2
        exit 1
    fi
    test ! -s "$work/output"
    test -s "$work/error"
}
reject -- -pthread
(export WAT2WASM=false; reject)
test -z "$(ls -A "$work/rejected")"
for invalid in 'other* = () usize { 7 }' 'main* = (x: usize) usize { x }'; do
    echo "$invalid" > "$work/main.z"
    reject
    grep -q 'exported main' "$work/error"
done
echo 'app = NativeExecutable(source: "main.z")' > "$work/build.z"
reject
grep -q web_wasm32 "$work/error"

# Output names are direct children. An output must never replace another
# output or a file that the compiler emitted for the same target.
echo 'main* = () void {}' > "$work/main.z"
for name in '' '../outside' '/absolute' 'sub/file' main.js main.wasm main.wat index.html; do
    cat > "$work/build.z" <<ZEN
{Build, Artifact} = @pkg.std.build
build* = (b: Build) Artifact {
    b.executable("app", "main.z").output("index.html", "original").output("$name", "bad")
}
ZEN
    reject
done
test -z "$(ls -A "$work/rejected")"

# A playground build must resolve host imports only in a trusted directory,
# even if an editable module with that name was previously compiled and cached.
cat > "$work/build.z" <<'ZEN'
{Build, Artifact} = @pkg.std.build
{source} = @pkg.local.extra
build* = (b: Build) Artifact { b.executable("app", source) }
ZEN
echo 'source* = "main.z"' > "$work/extra.z"
echo 'main* = () usize { 42 }' > "$work/main.z"
project=$("$zen" build "$work" --target web_wasm32 -o "$work/local")
test -s "$project/targets/app/main.wasm"
(export ZEN_PLAY_BUILD=1; reject)
grep -q "package binding 'extra'" "$work/error"

mkdir "$work/trusted"
(export ZEN_PLAY_BUILD="$work/trusted"; reject)
cp "$work/extra.z" "$work/trusted/"
echo 'source* = "missing.z"' > "$work/extra.z"
project=$(ZEN_PLAY_BUILD="$work/trusted" "$zen" build "$work" --target web_wasm32 -o "$work/local")
test -s "$project/targets/app/main.wasm"

# A standard .zh declaration is a Zen import. The web loader passes its byte
# slice to the linked Zen module, which chooses the console adapter on Web.
cat > "$work/build.z" <<'ZEN'
{Build, Artifact} = @pkg.std.build
build* = (b: Build) Artifact { b.executable("hello", "main.z") }
ZEN
cat > "$work/main.z" <<'ZEN'
{println} = @pkg.std.stdout
main* = () void { println("Hello, 世界!"); }
ZEN
"$zen" --emit=wat --target-os=linux "$work/main.z" -o "$work/raw.wat"
grep -Fq '(import "env" "println"' "$work/raw.wat"
built=$("$zen" build "$work" --target web_wasm32 -o "$work/web")
echo '{"type":"module"}' > "$built/package.json"
for module in stdout stdout_web; do
    "$zen" --emit=js --target-os=web "$ZEN_STD/$module.z" -o "$built/$module.js"
done
node --input-type=module - "$built" <<'JS'
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';
const base = pathToFileURL(process.argv[2] + '/');
const { default: main } = await import(new URL('targets/hello/main.js', base));
const wasm = readFileSync(new URL('targets/hello/main.wasm', base));
const { instantiate: link } = await import(new URL('stdout.js', base));
const { instantiate: provider } = await import(new URL('stdout_web.js', base));
const lines = [], host = { console: { log(line) { lines.push(line); } } };
const imports = link(host, provider(host));
await assert.rejects(main(host, Object.create(imports), wasm), /Missing Zen binding println/);
assert.equal(await main(host, imports, wasm), undefined);
assert.deepEqual(lines, ['Hello, 世界!']);
JS

# Select each product independently. WAT feeds the assembler privately
# unless requested. A JS binding depends on its Wasm module.
selection() {
    cat > "$work/build.z" <<ZEN
{Build, Artifact, Output, Language, File, Files} = @pkg.std.build
build* = (b: Build) Artifact {
    app = b.executable("selection", "main.z");
    other = b.executable("unused", "missing.z");
    wasm = app.emit(Output.Wasm());
    app.files([$1])
}
ZEN
}
echo 'main* = () usize { 42 }' > "$work/main.z"
selection 'app.emit(Output.Wat())'
text=$(WAT2WASM=false "$zen" build "$work" --target web_wasm32 -o "$work/text")
test "$(ls -A "$text/targets/selection")" = main.wat
! grep -Eq '^;; (zen|app|num) ' "$text/targets/selection/main.wat"
selection wasm
binary=$("$zen" build "$work" --target web_wasm32 -o "$work/binary")
test "$(ls -A "$binary/targets/selection")" = main.wasm
selection 'wasm.bindings(Language.JavaScript())'
pair=$("$zen" build "$work" --target web_wasm32 -o "$work/pair")
cmp "$binary/targets/selection/main.wasm" "$pair/targets/selection/main.wasm"
test -s "$pair/targets/selection/main.js"
test ! -e "$pair/targets/selection/main.wat"

printf '\000\377\016' > "$work/pixels.bin"
selection 'wasm, app.emit(Output.Wat()), wasm.bindings(Language.JavaScript()), b.text("page.html", "ok"), b.file("pixels.bin")'
all=$("$zen" build "$work" --target web_wasm32 -o "$work/all")
for file in main.js main.wasm; do cmp "$pair/targets/selection/$file" "$all/targets/selection/$file"; done
cmp "$text/targets/selection/main.wat" "$all/targets/selection/main.wat"
cmp "$work/pixels.bin" "$all/targets/selection/pixels.bin"
test "$(cat "$all/targets/selection/page.html")" = ok

# File inputs resolve next to the trusted build helpers, never in a draft.
printf 'trusted' > "$work/trusted/pixels.bin"
edited=$(ZEN_PLAY_BUILD="$work/trusted" "$zen" build "$work" --target web_wasm32 -o "$work/edited")
cmp "$work/trusted/pixels.bin" "$edited/targets/selection/pixels.bin"
ln -s "$work/pixels.bin" "$work/link.bin"
for invalid in '' 'wasm, wasm' 'app.emit(Output.Native())' 'other.emit(Output.Wasm())' \
    'b.file("missing.txt"), wasm' 'b.file("link.bin"), wasm' 'b.file("../outside"), wasm' \
    'app.emit(Output.Wat()).bindings(Language.JavaScript())' 'wasm, b.text("main.wasm", "bad")' \
    'wasm, b.text("pixels.bin", "collision"), b.file("pixels.bin")'; do
    selection "$invalid"
    reject
done
test -z "$(ls -A "$work/rejected")"

# Inspection is private to the editor. Each view must match the corresponding
# standalone emission, including its target selection and optimization level.
compare_views() (
    views=$1 level=$2
    shift 2
    for mode in "$@"; do
        os=web
        if [ "$mode" = mac-arm64 ]; then os=macos; fi
        "$zen" "$level" --emit="$mode" --target-os="$os" "$work/main.z" > "$work/expected"
        cmp "$work/expected" "$views/$mode"
        test ! -e "$views/$mode.error"
    done
)
selection 'wasm.bindings(Language.JavaScript())'

# Only the imported module depends on the OS. The ARM64 view must still see
# the macOS branch even though the executable selects Web.
cat > "$work/main.z" <<'ZEN'
{number} = @pkg.local.value
main* = () usize { number() }
ZEN
cat > "$work/value.z" <<'ZEN'
{target} = @pkg.builtin
number* = () usize { target.os ? | .MacOS => 73 | .Web => 31 + 2 | _ => 8 }
ZEN
for level in -O0 -O2; do
    views="$work/inspect $level"
    built=$("$zen" build "$work" --target web_wasm32 "$level" --inspect "$views" -o "$work/build$level")
    compare_views "$views" "$level" js ir backend-ir c wat mac-arm64 zh
    test "$(ls -A "$built/targets/selection")" = "$(printf 'main.js\nmain.wasm')"
done
grep -q 'checked_add' "$work/inspect -O0/ir"
grep -q ' = 33$' "$work/inspect -O2/ir"
grep -q '#73' "$work/inspect -O2/mac-arm64"

# A missing OS-specific provider affects only the corresponding target.
cat > "$work/main.z" <<'ZEN'
{target} = @pkg.builtin
{number} = target.os ? | .Web => @pkg.local.value | _ => @pkg.local.missing
main* = () usize { number() }
ZEN
views="$work/missing-mac"
built=$("$zen" build "$work" --target web_wasm32 --inspect "$views" -o "$work/missing-mac-build")
test -s "$built/targets/selection/main.wasm"
grep -Eq '^main.z:[0-9]+-[0-9]+: .*missing.z' "$views/mac-arm64.error"
sed 's/\.Web =>/.MacOS =>/' "$work/main.z" > "$work/reverse"
mv "$work/reverse" "$work/main.z"
reject --inspect "$work/missing-web"
compare_views "$work/missing-web" -O1 mac-arm64

# A missing entry only prevents running the preview. All library views,
# including WAT, remain available while editing the module.
echo 'message* = () Slice<u8> { "Library" }' > "$work/main.z"
reject --inspect "$work/library"
grep -q 'exported main' "$work/error"
compare_views "$work/library" -O1 js ir backend-ir c wat mac-arm64 zh

# An unsupported host binding is a per-backend diagnostic.
cat > "$work/main.z" <<'ZEN'
console: { log: (line: Slice<u8>) void } = ffi(js.import("console"))
main* = () void { console.log("Hello") }
ZEN
views="$work/adapter"
built=$("$zen" build "$work" --target web_wasm32 --inspect "$views" -o "$work/interop")
test -s "$built/targets/selection/main.wasm"
for mode in c mac-arm64; do
    test ! -e "$views/$mode"
    grep -Fq 'main.z:0-7: unsupported ffi adapter' "$views/$mode.error"
done
compare_views "$views" -O1 js ir backend-ir wat zh

# Reusing a directory would mix files from different revisions.
echo 'main* = () usize { 99 }' > "$work/main.z"
reject --inspect "$views"
grep -Fq 'unsupported ffi adapter' "$views/c.error"
test ! -e "$views/c"

# Capping the WAT view must leave the assembler's complete input intact.
views="$work/limited"
built=$(ZEN_INSPECT_LIMIT=100 "$zen" build "$work" --target web_wasm32 --inspect "$views" -o "$work/capped")
test -s "$built/targets/selection/main.wasm"
test -s "$views/zh"
test ! -e "$views/wat"
grep -Fq 'exceeds the file size limit' "$views/wat.error"
