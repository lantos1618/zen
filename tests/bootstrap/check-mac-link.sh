#!/bin/sh
set -eu
ulimit -c 0
zen=${1:?pass a Zen compiler}
out=$(mktemp -d build/link-mac.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

sh tests/bootstrap/check-wide-declarations.sh "$zen"
sh tests/bootstrap/check-mac-debug.sh "$zen"

# Cross the Clang boundary both ways so identical mistakes in Zen callers
# and callees cannot hide incorrect Darwin stack argument offsets.
abi=tests/bootstrap/modules/mac_abi
for mode in mac-arm64 mac-object; do
    case $mode in mac-arm64) suffix=s ;; mac-object) suffix=o ;; esac
    "$zen" --emit="$mode" --interfaces "$abi" "$abi/stack.z" > "$out/stack.$suffix"
    "${CC:-cc}" -O2 "$abi/host.c" "$out/stack.$suffix" -o "$out/stack-$suffix"
    "$out/stack-$suffix"
done

# The first call interns a forward reference between two literal symbols.
# Preserve insertion order within each group and relocate to the final indices.
cat > "$out/symbols.z" <<'ZEN'
main* = () usize {
    x = read("A\nB");
    y = read([0, 127, 255]);
    (x + y == 137) ? 0
    1
}
read = (s: Slice<u8>) usize { s[1].as_usize() }
width* = (s: Slice<u8>) usize { s.len() }
ZEN
"$zen" --emit=mac-object "$out/symbols.z" > "$out/symbols.o"
nm -p "$out/symbols.o" | awk '{ print $(NF-1), $NF }' | sed 's/lconst[0-9]*$/lconst/' > "$out/order"
diff -u - "$out/order" <<'SYMBOLS'
s lconst
t _zen_read
s lconst
T _zen_main
T _zen_width
U _abort
SYMBOLS
"$zen" --link-mac -o "$out/symbols" "$out/symbols.o"
"$out/symbols"

# Doubling an eight-byte record 61 times exceeds the address space.
# Only functions that materialize that layout should fail to emit.
awk 'BEGIN {
    print "X0 = { x: usize }"
    for (i = 1; i <= 61; i++)
        printf "X%d = { a: X%d, b: X%d }\n", i, i - 1, i - 1
    print "main = () usize { 1 }"
}' > "$out/unused.z"
cp "$out/unused.z" "$out/used.z"
echo 'identity* = (value: X61) X61 { value }' >> "$out/used.z"
for mode in mac-arm64 mac-object; do
    "$zen" --emit="$mode" < "$out/unused.z" > "$out/artifact"
    test -s "$out/artifact"
    status=0
    "$zen" --emit="$mode" < "$out/used.z" > /dev/null 2>"$out/error" || status=$?
    test "$status" = 1
    grep -Fq 'unsupported syntax' "$out/error"
done

# Compare the embedded signature and its load commands against a system
# signature on the same image. Always verify Zen's original before executing.
check_signature() {
    codesign --verify --strict "$1"
    cp "$1" "$out/system-signed"
    codesign --remove-signature "$out/system-signed"
    codesign -s - -i zen "$out/system-signed"
    cmp "$1" "$out/system-signed"
}

# The header uses the first 4 KiB of a 16 KiB signing page. End the text
# just below, on and just above the page boundary, including a partial page.
page=16384
for delta in -4 0 4; do
    "${CC:-cc}" -arch arm64 -x assembler -c -o "$out/page.o" - <<ASM
.text
.globl _main
_main:
    mov w0, #0
    ret
    .space $((page - 4096 - 8 + delta))
ASM
    "$zen" --link-mac -o "$out/page" "$out/page.o"
    check_signature "$out/page"
    "$out/page"
done
cp "$out/page" "$out/changed"
printf '\001' | dd of="$out/changed" bs=1 seek="$page" conv=notrunc 2>/dev/null
if codesign --verify --strict "$out/changed" 2>"$out/error"; then
    echo 'a changed byte on the second page passed signature verification' >&2
    exit 1
fi

# Exercise a direct Zen entry point, a second module and a native FFI call.
cp zen-starter/src/main.zh "$out/starter.zh"
"$zen" --batch --emit=mac-object --interfaces "$out" -- \
    zen-starter/src/main.z "$out/starter.o" zen-starter/src/cli.z "$out/cli.o"
"$zen" --link-mac -o "$out/triage" "$out/cli.o" "$out/starter.o" build/obj/zen-host-file.o
codesign --verify "$out/triage"
sh tests/bootstrap/check-starter.sh "$out/triage"

# The combined build links host objects first, then modules in argument order.
# The caller precedes the module whose staged interface it needs.
combined="$out/combined"
mkdir "$combined"
"$zen" --link-mac -o "$out/reference" build/obj/zen-host-file.o "$out/cli.o" "$out/starter.o"
"$zen" --build-mac --jobs=2 --interfaces "$combined" -o "$combined/triage" \
    --objects build/obj/zen-host-file.o -- \
    zen-starter/src/cli.z - zen-starter/src/main.z "$combined/starter.zh"
cmp "$out/reference" "$combined/triage"
cmp zen-starter/src/main.zh "$combined/starter.zh"
codesign --verify --strict "$combined/triage"
sh tests/bootstrap/check-starter.sh "$combined/triage"
printf 1 | "$zen" --build-mac --interfaces "$combined" -o "$combined/ready" \
    --wait-for-objects --objects build/obj/zen-host-file.o -- \
    zen-starter/src/cli.z - zen-starter/src/main.z -
cmp "$out/reference" "$combined/ready"

# Also build without host objects, projecting the header from source.
spans=tests/bootstrap/modules/spans.z
printf '{Span, make_span} = @pkg.local.spans\nmain* = () usize { make_span(0, 1).begin }\n' > "$out/entry.z"
"$zen" --build-mac --interfaces "$combined" -o "$combined/entry" -- \
    "$out/entry.z" - "$spans" "$combined/spans.zh"
cmp tests/bootstrap/modules/spans.expected.zh "$combined/spans.zh"
check_signature "$combined/entry"
"$combined/entry"
test -z "$(find "$combined" \( -name '*.o' -o -name '.zen-output.*' \) -print)"

# No partial executable, header or temporary may survive a failed build.
pending="$out/pending"
mkdir "$pending"
reject_build() {
    expected=$1
    shift
    status=0
    "$zen" --build-mac --jobs=2 --interfaces "$pending" "$@" 2>"$out/error" || status=$?
    test "$status" = 1
    grep -Fq "$expected" "$out/error"
    test -z "$(ls -A "$pending")"
}
printf 'bad = () usize { missing }\n' > "$out/bad.z"
reject_build 'unknown' -o "$pending/program" -- "$spans" "$pending/spans.zh" "$out/bad.z" -
reject_build 'duplicate symbol _zen_main' -o "$pending/program" -- \
    "$out/entry.z" - "$spans" "$pending/spans.zh" "$out/entry.z" -
reject_build 'cannot read object' -o "$pending/program" --objects "$out/missing.o" -- \
    "$out/entry.z" - "$spans" "$pending/spans.zh"
# A failed parallel host build may have left usable but stale files.
reject_build 'host objects not ready' -o "$pending/program" --wait-for-objects --objects "$out/cli.o" -- \
    "$out/entry.z" - "$spans" "$pending/spans.zh" </dev/null
printf 0 | reject_build 'host objects not ready' -o "$pending/program" --wait-for-objects --objects "$out/cli.o" -- \
    "$out/entry.z" - "$spans" "$pending/spans.zh"
reject_build 'usage:' -o "$pending/program" --wait-for-objects -- "$spans" -
reject_build 'usage:' -o "$pending/program" --objects -- "$spans" -
reject_build 'could not publish' -o "$pending/./spans.zh" -- "$out/entry.z" - "$spans" "$pending/spans.zh"
reject_build 'already exists' -o "$combined/triage" -- "$out/entry.z" - "$spans" "$pending/spans.zh"
cmp "$out/reference" "$combined/triage"
reject_build 'usage:' -o "$pending/program" --emit=c -- "$out/entry.z" - "$spans" "$pending/spans.zh"

# Memory builds discover authored and generated interfaces by module basename.
# Keep the fallback directory separate so it supplies only the header-only type.
src="$out/memory"
mkdir -p "$src/api" "$src/lib"
cp zen-starter/src/cli.z zen-starter/src/cli.zh "$src/"
cp zen-starter/src/main.z "$src/lib/starter.z"
cp zen-starter/src/main.zh "$src/lib/starter.zh"
cp tests/bootstrap/modules/discovery/token.zh "$src/api/"
cp "$spans" "$src/lib/"
printf '{Span, make_span} = @pkg.local.spans\n{Token} = @pkg.local.token\nmain* = () usize { make_span(Token(code: 0).code, 1).begin }\n' > "$src/entry.z"
printf '{B} = @pkg.local.second\nA* = { other*: B }\nmain* = () usize { 0 }\n' > "$src/first.z"
printf '{A} = @pkg.local.first\nB* = { other*: A }\n' > "$src/second.z"
cp -R "$src" "$out/original"
memory_build() {
    "$zen" --build-mac --jobs=2 --memory --interfaces "$src/api" -o "$pending/program" "$@"
}
reject_memory() {
    status=0
    memory_build -- "$@" 2>"$out/error" || status=$?
    test "$status" = 1
    test -s "$out/error"
}
memory_build --objects build/obj/zen-host-file.o -- "$src/cli.z" "$src/lib/starter.z"
cmp "$out/reference" "$pending/program"
sh tests/bootstrap/check-starter.sh "$pending/program"
reject_memory "$src/entry.z" "$src/lib/spans.z"
cmp "$out/reference" "$pending/program"
mv "$pending/program" "$out/memory-starter"
memory_build -- "$src/entry.z" "$src/lib/spans.z"
"$pending/program"
mv "$pending/program" "$out/memory-entry"
test -z "$(ls -A "$pending")"
diff -r "$out/original" "$src"

reject_memory "$src/entry.z"
reject_memory "$src/first.z" "$src/second.z"
reject_memory "$src/entry.z" "$src/lib/spans.z" "$spans"
grep -Fq 'duplicate module' "$out/error"
test -z "$(ls -A "$pending")"
diff -r "$out/original" "$src"

# A link failure must leave the previous executable and all inputs intact.
cp "$out/triage" "$out/saved"
reject() {
    expected=$1
    shift
    status=0
    "$zen" --link-mac -o "$out/triage" "$@" 2>"$out/error" || status=$?
    test "$status" = 1
    grep -Fq "$expected" "$out/error"
    cmp "$out/saved" "$out/triage"
}
reject 'undefined symbol _zen_' "$out/cli.o"
reject 'duplicate symbol _zen_main' "$out/cli.o" "$out/cli.o"
reject 'could not link' "$out/starter.o"
reject 'could not link' "$out/saved"
head -c 64 "$out/cli.o" > "$out/short.o"
reject 'could not link' "$out/short.o"
ln "$out/triage" "$out/alias"
reject 'output aliases input' "$out/alias"

# A reference to imported storage is a dyld binding, not a branch to a stub.
"${CC:-cc}" -O2 -x c -c -o "$out/storage.o" - <<'C'
#include <stdio.h>
static FILE **volatile stream = &stdout;
int main(void) { return *stream == stdout ? 0 : 1; }
C
"$zen" --link-mac -o "$out/storage" "$out/storage.o"
"$out/storage"

# Reject special section types that would require additional loader commands.
"${CC:-cc}" -O2 -x c -c -o "$out/constructor.o" - <<'C'
static volatile int value = 1;
__attribute__((constructor)) static void init(void) { value = 2; }
int main(void) { return value == 2 ? 0 : 1; }
C
reject 'could not link' "$out/constructor.o"
