#!/bin/sh
set -eu
test "$#" -eq 3

out=$(mktemp -d build/scoped-borrows.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

# Use only syntax shared by the bootstrap and the self-hosted compiler.
cat >"$out/base.z" <<'ZEN'
Owner = {
    data: Res<OwnedPtr<u8>>,
    view = (self: Ptr<Owner>) Slice<u8> { self.data.slice_unchecked(1) }
}
Size* = { count: usize }
AddTrait*<T> = { add_to: (s: Ptr<T>, out: MutPtr<Size>) usize }
Size.impl(AddTrait, { add_to* = (s: Ptr<Size>, out: MutPtr<Size>) usize { s.count + out.count } })
foreign: (s: Slice<u8>) usize
ffi.bind(foreign, c.symbol("host.h", "foreign"))
observe = (s: Slice<u8>) usize { s.len() }
forward = (s: Slice<u8>) Slice<u8> { s }
transfer = (s: Slice<u8>, p: Owner) Owner { p }
compare = (a: Slice<u8>, b: Slice<u8>) bool { a.len() == b.len() }
update = (s: MutPtr<Size>, b: Slice<u8>) usize { s.count + b.len() }
shared* = (x: Ptr<Owner>) Slice<u8> { forward(x.view()) }
read* = (x: Ptr<Owner>) usize { v = x.data.slice_unchecked(1); observe(v) }
direct* = (x: Owner) Owner { n = observe(x.view()); m = x.view().len(); b = x.view()[0]; x }
readonly* = (s: Size) bool { compare(record_bytes<Size>(s), record_bytes<Size>(s)) }
guarded* = (take: bool, x: Owner) Owner {
    take ? { moved = x; moved }
    x
}
ZEN

reject_suffix() {
    printf '%s\n' "$1" >>"$out/test.z"
    status=0
    "$compiler" --emit=c "$out/test.z" >"$out/output" 2>"$out/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$out/output" ] || ! grep -Eq "$2" "$out/error"; then
        printf 'Unexpected result from %s for %s (exit %s)\n' "$compiler" "$1" "$status" >&2
        cat "$out/error" >&2
        exit 1
    fi
}

reject() {
    cat "$out/base.z" >"$out/test.z"
    reject_suffix "$@"
}

# Prefix the offending expression separately to check its exact byte range.
reject_view() {
    cat "$out/base.z" >"$out/test.z"
    printf '%s' "$1" >>"$out/test.z"
    start=$(wc -c <"$out/test.z")
    reject_suffix "$2$3" "$((start))-$((start + ${#2})): .*($4)"
}

for compiler do
    "$compiler" --emit=c "$out/base.z" >"$out/output"
    test -s "$out/output"
    reject_view 'bad = (x: Owner) Owner { transfer(' 'x.view()' ', x) }' 'ownership was moved|overlaps'
    reject_view 'bad = (x: Owner) Owner { y = foreign(' 'x.view()' '); x }' 'scoped slice|borrowed byte view'
    reject_view 'bad = (x: Owner) Owner { y = forward(' 'x.view()' '); x }' 'scoped slice|borrowed byte view'
    reject_view 'bad = (x: Owner) Slice<u8> { forward(forward(' 'x.view()' ')) }' 'cannot return a slice|borrowed byte view'
    reject_view 'bad = (s: Size) Slice<u8> { forward(' 'record_bytes<Size>(s)' ') }' 'cannot return a slice|borrowed byte view'
    reject_view 'bad = (s: Size) usize { m ::= s; update(m, ' 'record_bytes<Size>(m)' ') }' 'overlaps'
    reject_view 'bad = (s: Size) usize { m ::= s; m.add_to(' 'm' ') }' 'overlaps'
    reject_view 'bad = (s: Size) u8 { m ::= s; ' 'record_bytes<Size>(m)' '[update(m, "a")] }' 'scoped slice|borrowed byte view'
    reject 'bad = (x: Owner) Slice<u8> { m = x; m.data.slice_unchecked(1) }' 'read-only receiver|borrowed byte view'
    reject 'bad = (take: bool, x: Owner) Owner {
        take ? { moved = x; x }
        x
    }' 'ownership was moved|after move|already moved'
    reject 'bad = (take: bool, x: Owner) Owner {
        take ? { moved = x; moved }
        moved
    }' 'unknown name'
    reject 'bad = (take: bool, x: Owner) Owner {
        take ? { moved = x; }
        x
    }' 'guard block must end with a return value'
done
