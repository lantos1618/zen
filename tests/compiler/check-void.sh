#!/bin/sh
set -eu
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-void.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT
mkdir "$out/interfaces"

# Each effect appends one digit. A skipped, repeated or reordered call changes the result.
cat >"$out/actions.z" <<'ZEN'
Trace* = { n*: usize }
Error* = { code*: usize }
push* = (t: MutPtr<Trace>, digit: usize) void {
    t.replace(Trace(n: t.n * 10 + digit));
}
maybe* = (t: MutPtr<Trace>, enabled: bool) Res<void> {
    !enabled ? Res.None()
    sent = Res.Some(push(t, 1));
    sent
}
finish* = (t: MutPtr<Trace>, fail: bool) Res<void, Error> {
    fail ? Res.Err(Error(code: 7))
    Res.Ok(push(t, 2))
}
ZEN
cat >"$out/client.z" <<'ZEN'
{Trace, Error, push, maybe, finish} = @pkg.local.actions
empty = () void {}
deferred* = (n: usize) usize {
    token: void;
    value :: usize;
    n == 0 ? { token = empty(); value = 9; value }
    token = empty();
    step: usize = 1;
    value = n;
    value = value + step;
    value
}
start = (t: MutPtr<Trace>, n: usize) void {
    n == 0 ? void
    n == 1 ? { push(t, 3); }
    marker: void = n == 2 ? | true => void | false => push(t, 4);
    marker;
    push(t, 5);
}
forward = (t: MutPtr<Trace>, n: usize) Res<void, Error> {
    finish(t, n == 2).try();
    push(t, 6);
    Res.Ok(void)
}
end = (t: MutPtr<Trace>, n: usize) usize {
    forward(t, n) ? | .Ok(_) => t.n | .Err(e) => t.n * 10 + e.code
}
probe* = (n: usize) usize {
    empty();
    t ::= Trace(n: 0);
    start(t, n);
    maybe(t, n != 0) ? | .Some(done) => end(t, n) | .None => t.n
}
ZEN
cat >"$out/check.c" <<'C'
#include <stddef.h>
extern size_t zen_probe(size_t);
extern size_t zen_deferred(size_t);
int main(void) {
    return zen_deferred(0) != 9 || zen_deferred(2) != 3 ||
           zen_probe(0) != 0 || zen_probe(1) != 3126 ||
           zen_probe(2) != 517 || zen_probe(3) != 45126;
}
C

reject() {
    printf '%s\n' "$1" >"$out/bad.z"
    status=0
    "$compiler" --emit=c "$out/bad.z" >"$out/bad.c" 2>"$out/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$out/bad.c" ] || ! grep -Eq "$2" "$out/error"; then
        echo "Unexpected result from $compiler for $1" >&2
        cat "$out/error" >&2
        exit 1
    fi
}

index=0
for compiler do
    index=$((index + 1))
    "$compiler" --emit=zh "$out/actions.z" >"$out/interfaces/actions.zh"
    "$compiler" --emit=c "$out/actions.z" >"$out/actions$index.c"
    "$compiler" --emit=c "$out/client.z" --interfaces "$out/interfaces" >"$out/client$index.c"
    reject 'void* = () usize { 7 }' 'syntax'
    reject 'bad = () () {}' 'syntax'
    reject 'bad = () void { () }' 'syntax'
    reject 'bad = () Res<()> { Res.None() }' 'syntax'
    reject 'BadTrait<T> = { step: (self: T, v: void) void }
f = () void {}' 'trait method signature|supported scalar'
    reject 'bad = () usize {}' 'tail expression'
    reject 'bad = () usize { void }' 'return expression|expected usize'
    reject 'bad = () void { token: void = 42; }' 'expected void'
    reject 'bad = () usize { x: usize = true; x }' 'same type|expected usize'
    reject 'bad = () void { token: void; token = token; }' 'before initialization'
    reject 'bad = () void { token: void; token = void; token = void; }' 'immutable'
    reject 'bad = (skip: bool) void {
        token: void;
        skip ? { token = void; }
        token
    }' 'before initialization'
    reject 'bad = () usize { n :: usize; while(false, { n = 1; }); n }' 'before initialization'
    reject 'A = { n: usize }
B = { n: usize }
run = () Res<void, A> { Res.Ok(void) }
bad = () Res<void, B> { run().try(); Res.Ok(void) }' 'same error type'
    reject 'A = { n: usize }
run = () Res<A, A> { Res.Ok(A(n: 1)) }
bad = () Res<void, A> { run().try(); Res.Ok(void) }' 'expected void'
done

# Rotate providers so bootstrap and self-hosted compilers must agree on the C ABI.
provider=$index
for client in "$out"/client*.c; do
    "${CC:-cc}" -std=c11 "$out/actions$provider.c" "$client" "$out/check.c" -o "$out/check"
    "$out/check"
    provider=$((provider % index + 1))
done
