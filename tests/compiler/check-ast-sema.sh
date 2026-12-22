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

# A list in a typed position builds its record in source order. The
# generated interface alone must make the implicit method calls available.
cat > "$out/digits.z" <<'ZEN'
Digit* = { n*: usize }
Digits* = {
    value*: usize,
    empty* = () Digits { Digits(value: 0) },
    append* = (self: Digits, item: Digit) Digits { Digits(value: self.value * 10 + item.n) }
}
value* = (digits: Digits) usize { digits.value }
ZEN
"$compiler" --emit=c "$out/digits.z" > "$out/digits.c"
"$compiler" --emit=zh "$out/digits.z" -o "$out/digits.zh"
cat > "$out/list.z" <<'ZEN'
{Digit, Digits, value} = @pkg.local.digits
next = (cursor: MutPtr<Digit>) Digit { cursor.replace(Digit(n: cursor.n + 1)) }
digits* = () Digits {
    cursor ::= Digit(n: 1);
    [next(cursor), next(cursor), next(cursor)]
}
run* = () bool {
    bytes = [4, 2];
    digits().value == 123 && value([Digit(n: 4), Digit(n: 2)]) == 42 &&
        value([]) == Digits.empty().value && bytes[1] == 2
}
ZEN
"$compiler" --emit=c "$out/list.z" --interfaces "$out" > "$out/list.c"
echo 'int main(void) { return !zen_run(); }' >> "$out/list.c"
"${CC:-cc}" -std=c11 "$out/list.c" "$out/digits.c" -o "$out/list"
"$out/list"

# Two imported records declare finish. The caller selects neither Extra nor the
# second finish, but resolving the candidate's result still needs its layout.
cat > "$out/methods.zh" <<'ZEN'
Extra* = { n*: usize }
First* = { n*: usize }
Second* = { n*: usize }
First.impl({ finish*: (self: First) usize })
Second.impl({ finish*: (self: Second) Res<Extra> })
ZEN
cat > "$out/method_client.z" <<'ZEN'
{First, Second} = @pkg.local.methods
run* = (item: First) usize { item.finish() }
ZEN
"$compiler" --emit=ir --interfaces "$out" "$out/method_client.z" > "$out/ir"

# Aa and BB have the same hash. Each method can only be specialized for
# instances of its own record family, even when both families are imported.
# The flip result also requires BB<A> and BB<C>, neither named by the client.
cat > "$out/families.zh" <<'ZEN'
Aa*<T> = { left*: T }
BB*<T> = { right*: T }
left* = <T>(pair: Ptr<Aa<T>>) T { pair.left }
right* = <T>(pair: Ptr<BB<T>>) T { pair.right }
flip* = <T>(pair: Ptr<Aa<T>>) BB<T> { BB<T>(right: pair.left) }
ZEN
cat > "$out/collisions.z" <<'ZEN'
{Aa, BB, left, right, flip} = @pkg.local.families
A* = { n*: usize }
B* = { n*: usize }
one* = (box: Aa<A>) usize { box.left().n }
two* = (box: BB<B>) usize { box.right().n }
C* = { n*: usize }
first* = (box: Aa<A>) usize { box.flip().right.n }
later* = (box: Aa<C>) usize { box.flip().right.n }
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
reject_source() {
    printf '%s\n' "$1" > "$out/reject.z"
    reject "reject.z:$2"
}
reject_source '{Digit*} = @pkg.local.digits' '1-7: imports cannot re-export a name'
reject_source 'bad* = () usize {}' '16-18: function body needs a tail expression'
reject_source 'bad* = (x:: usize) usize { x }' '8-17: expected an explicitly typed immutable parameter'
reject_source 'bad* = (x: Foo) u8 { 1 }' '11-14: unknown or unsupported parameter type'
reject_source 'bad* = (x: u8, x: u8) u8 { x }' '15-16: duplicate parameter name'
reject_source 'bad* = () usize { x: Test = 1; x }' '21-25: local type annotation requires a scalar or void'
reject_source 'bad* = <T>(x: T) T { x }' '0-24: generic functions are not supported in this context'
reject_source 'Color<T> = | Blue | Green' '0-25: expected a plain tagged variant declaration'
reject_source 'bad* = (x: u8) u8 { x.foo() }' '22-25: unknown method'
reject_source 'foo = (x: bool) u8 { 1 } bad* = (x: u8) u8 { x.foo() }' '47-50: function does not accept this receiver'
reject_source 'foo = () u8 { 1 } bad* = () u8 { foo<u8>() }' '33-42: type arguments do not match this call'
reject_source 'bad* = () u8 { f = () u8 { 1 } f }' '31-32: nested functions must be called directly'
reject_source 'bad* = () Res<usize> { Res.What() }' '27-31: expected Res.Some, Res.None, Res.Ok or Res.Err'
reject_source 'bad* = (x: Res<usize>) usize { x ? .Other(y) => y
 0 }' '35-44: expected .Some(binding) in an optional guard'
reject_source 'bad* = (x: bool) usize { x ? .Some(y) => y
 0 }' '25-26: expected a Res<T> type'
reject_source 'bad* = (x: u8) u8 { x >> 1 }' '22-24: unsupported operator'
reject_source 'bad* = (x: u8) u8 { ~x }' '20-21: unsupported operator'
reject_source 'bad* = (x: i32) i32 { x << 1 }' '22-23: expected an unsigned integer expression'
reject_source 'bad* = (x: usize) u16 { x.as_u16() }' '24-25: cannot widen this value to the requested unsigned type'
reject_source 'bad* = (x: bool) bool { x + x }' '24-25: expected a numeric expression'
reject_source 'bad* = (x: Slice<u8>) usize { x + 1 }' '30-31: expected a scalar expression'

cat > "$out/reject.z" <<'ZEN'
{Digit, Digits} = @pkg.local.digits
bad* = () Digits { [Digit(n: 0), 2] }
ZEN
reject 'reject.z:69-70: expected this record type'
echo 'List = { n: usize, empty = () usize { 0 } }' > "$out/reject.z"
reject 'reject.z:19-24: method receiver must match the impl target'
cat > "$out/reject.z" <<'ZEN'
List = { n: usize, empty = () List { List(n: 0) }, append = (x: List, n: usize) usize { x.n + n } }
bad = () List { [1] }
ZEN
reject 'reject.z:116-119: collection literal requires visible empty() and append(self, item) methods returning the collection'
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
reject 'reject.z:311-315: duplicate method on this type'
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
reject 'api.zh:39-40: duplicate parameter name'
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
