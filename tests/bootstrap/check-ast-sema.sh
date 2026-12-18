#!/bin/sh
set -eu

compiler=${1:?pass a Zen compiler}
out=$(mktemp -d build/ast-sema.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

# Both modules import the same trait. The two receiver types have identical
# layouts but distinct implementations, even inside the imported template.
cat > "$out/measure.zh" <<'ZEN'
MeasureTrait*<A> = { read: (input: Ptr<A>) usize }
ZEN
cat > "$out/container.zh" <<'ZEN'
{MeasureTrait} = @pkg.local.measure
Envelope*<T: MeasureTrait> = { value*: T }
wrap* = <T: MeasureTrait>(item: T) Envelope<T> { Envelope<T>(value: item) }
read* = <T: MeasureTrait>(env: Ptr<Envelope<T>>) usize { env.value.read() }
ZEN
cat > "$out/client.z" <<'ZEN'
{MeasureTrait} = @pkg.local.measure
{Envelope, wrap, read} = @pkg.local.container
Count* = { n*: usize }
Scale* = { n*: usize }
Count.impl(MeasureTrait, { read* = (input: Ptr<Count>) usize { input.n } })
Scale.impl(MeasureTrait, { read* = (input: Ptr<Scale>) usize { input.n * 2 } })
one = (box: Envelope<Count>) usize { box.read() }
two = (box: Envelope<Scale>) usize { read<Scale>(box) }
probe* = () usize {
    one(wrap<Count>(Count(n: 2))) + two(wrap<Scale>(Scale(n: 20)))
}

// aa and bB hash alike. The nested aa precedes the module's aa in the table.
inner = (v: usize) usize {
    aa = (n: usize) usize { n + 3 }
    bB(aa(v))
}
bB = (v: usize) usize { v * 2 }
aa = (v: usize) usize { v + 1 }
collision* = () usize { inner(17) + aa(1) }
ZEN
"$compiler" --emit=c "$out/client.z" --interfaces "$out" > "$out/check.c"
echo 'int main(void) { return zen_probe() != 42 || zen_collision() != 42; }' >> "$out/check.c"
"${CC:-cc}" -std=c11 "$out/check.c" -o "$out/check"
"$out/check"

# Aa and BB have the same hash. Each method can only be specialized for
# instances of its own record family, even when both families are imported.
cat > "$out/families.zh" <<'ZEN'
Aa*<T> = { left*: T }
BB*<T> = { right*: T }
left* = <T>(pair: Ptr<Aa<T>>) T { pair.left }
right* = <T>(pair: Ptr<BB<T>>) T { pair.right }
ZEN
cat > "$out/collisions.z" <<'ZEN'
{Aa, BB, left, right} = @pkg.local.families
A* = { n*: usize }
B* = { n*: usize }
one* = (box: Aa<A>) usize { box.left().n }
two* = (box: BB<B>) usize { box.right().n }
ZEN
"$compiler" --emit=ir "$out/collisions.z" --interfaces "$out" > "$out/ir"

# A two-case enum has no payload fields. Its layout must not read the
# next variant's payload slots or run past the end of the field table.
cat > "$out/switch.z" <<'ZEN'
Switch* = | Disabled | Enabled
copy* = (value: Switch) Switch { record_at<Switch>(record_bytes<Switch>(value), 0) }
ZEN
"$compiler" --emit=ir "$out/switch.z" > "$out/ir"
echo 'Maybe* = | None | Some: usize' >> "$out/switch.z"
"$compiler" --emit=ir "$out/switch.z" > "$out/ir"

# AST indices differ from parser offsets. Diagnostics must still point to
# the original source span, including errors in a specialised template.
reject() {
    status=0
    "$compiler" --emit=ir "$out/reject.z" --interfaces "$out" > "$out/ir" 2> "$out/error" || status=$?
    if [ "$status" != 1 ] || [ -s "$out/ir" ] || ! grep -Fxq "$out/$1" "$out/error"; then
        echo "Expected $1, got exit $status" >&2
        cat "$out/error" >&2
        exit 1
    fi
}
cat > "$out/reject.z" <<'ZEN'
Maybe* = | None | Some: usize
copy* = (value: Maybe) Maybe { record_at<Maybe>(record_bytes<Maybe>(value), 0) }
ZEN
reject 'reject.z:71-76: expected this record type'
printf '%s = () usize { 1 }\n' aa bB aa > "$out/reject.z"
reject 'reject.z:40-42: duplicate function'
sed '1p' "$out/client.z" > "$out/reject.z"
reject 'reject.z:36-71: module was already imported'
sed '2s/wrap/wrap, wrap/' "$out/client.z" > "$out/reject.z"
reject 'reject.z:47-51: duplicate imported name'
sed '/^Scale.impl/d' "$out/client.z" > "$out/reject.z"
reject 'reject.z:105-110: type argument does not implement the required trait'
sed '/^Scale.impl/p' "$out/client.z" > "$out/reject.z"
reject 'reject.z:311-315: duplicate method on this record'
cp "$out/client.z" "$out/reject.z"
sed 's/env.value/env.invalid/' "$out/container.zh" > "$out/broken.zh"
mv "$out/broken.zh" "$out/container.zh"
reject 'container.zh:216-223: unknown record field'

# A repeated call reaches one concrete receiver and its private helper.
# Left<Other> has no MeasureTrait impl. Right has an unrelated private method
# with the same spelling. Neither should enter the output or block --emit=zh.
cat > "$out/left.zh" <<'ZEN'
{MeasureTrait} = @pkg.local.measure
Left*<T> = { item*: T }
read_boxed = <T: MeasureTrait>(box: Ptr<Left<T>>) usize { box.item.read() }
pass* = <T>(box: Ptr<Left<T>>) usize { box.read_boxed() }
ZEN
cat > "$out/right.zh" <<'ZEN'
Right*<T> = { item*: T }
read_boxed = <T>(box: Ptr<Right<T>>) usize { unrequested }
via* = <T>(box: Ptr<Right<T>>) usize { box.read_boxed() }
ZEN
cat > "$out/selected.z" <<'ZEN'
{MeasureTrait} = @pkg.local.measure
{Left} = @pkg.local.left
{Right} = @pkg.local.right
Atom* = { code*: usize }
Other = { code: usize }
Atom.impl(MeasureTrait, { read* = (item: Ptr<Atom>) usize { item.code } })
go = (l: Left<Atom>, unused: Left<Other>, r: Right<Atom>) usize { l.pass() + l.pass() }
ZEN
"$compiler" --emit=zh "$out/selected.z" --interfaces "$out" > "$out/header"
"$compiler" --emit=backend-ir "$out/selected.z" --interfaces "$out" > "$out/selected.ir"
test "$(grep -c '^fn .*\[specialization ' "$out/selected.ir")" = 2
test "$(grep -c '^link .* zeninst_' "$out/selected.ir")" = 2
grep -q '^link .*_left_read_boxed$' "$out/selected.ir"
"$compiler" --emit=c "$out/selected.z" --interfaces "$out" > "$out/selected.c"
test "$(grep -c '^static inline .*zeninst_.* {$' "$out/selected.c")" = 2
"${CC:-cc}" -std=c11 -Werror -c "$out/selected.c" -o "$out/selected.o"

sed 's/l.pass() + l.pass()/unused.pass()/' "$out/selected.z" > "$out/reject.z"
reject 'reject.z:113-118: type argument does not implement the required trait'
sed 's/l.pass() + l.pass()/r.via()/' "$out/selected.z" > "$out/reject.z"
reject 'right.zh:70-81: unknown name'

# Keep each span anchored in its declaring file, even after another module
# has been prepended to the catalog. Failed selections still name the caller.
echo 'Other* = { x*: u8 }' > "$out/types.zh"
api() {
    printf '{Other} = @pkg.local.types\n%s\n' "$1" > "$out/api.zh"
    printf '{Other} = @pkg.local.types\n%s\n' "$2" > "$out/reject.z"
}
api 'f*: (x: Missing) usize' '{f} = @pkg.local.api'
reject 'api.zh:35-42: unsupported module header signature'
api 'f*: (x: u8, x: u8) usize' '{f} = @pkg.local.api'
reject 'api.zh:39-40: local name is already bound'
api 'X* = { n*: usize }
X.impl({ method*: (x: X) Missing })' '{X} = @pkg.local.api
go* = (x: X) usize { x.method() }'
reject 'api.zh:71-78: unsupported module header signature'
api 'Box*<T: Missing> = { t*: T }' '{Box} = @pkg.local.api
go* = (x: Box<Other>) usize { 1 }'
reject 'api.zh:35-42: impl names an unknown trait'
api 'MeasureTrait*<T> = { read: (x: T) usize }
Box*<T: MeasureTrait> = { t*: T }' '{Box} = @pkg.local.api
go* = (x: Box<Other>) usize { 1 }'
reject 'types.zh:0-5: type argument does not implement the required trait'
api 'Box*<T> = { t*: T }
helper: () Missing
get* = <T>(x: Ptr<Box<T>>) usize { helper() }' '{Box} = @pkg.local.api
go* = (x: Box<Other>) usize { x.get() }'
reject 'api.zh:58-65: unsupported module header signature'
if "$compiler" --batch-with-headers --jobs=2 --emit=ir --interfaces "$out" -- \
    "$out/collisions.z" "$out/first.ir" - "$out/reject.z" "$out/bad.ir" - 2> "$out/error"; then
    exit 1
fi
grep -Fxq "$out/api.zh:58-65: unsupported module header signature" "$out/error"
test ! -e "$out/first.ir" && test ! -e "$out/bad.ir"

# Direct siblings carry implementations. Invalid types belong to their
# source declarations even if only a private helper has the invalid type.
echo 'first* = () usize { 1 }' > "$out/first.z"
printf 'call* = () usize { helper() }\nhelper = () Missing { 1 }\n' > "$out/sibling.z"
printf '{first} = @pkg.local.first\n{call} = @pkg.local.sibling\ngo* = () usize { call() }\n' > "$out/direct.z"
if "$compiler" --emit=ir "$out/direct.z" > "$out/ir" 2> "$out/error"; then exit 1; fi
test ! -s "$out/ir"
grep -Fxq "$out/sibling.z:42-49: expected a supported scalar or record type" "$out/error"
