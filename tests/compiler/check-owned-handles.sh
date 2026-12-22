#!/bin/sh
set -eu
test "$#" -gt 0
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-owned.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/api"

# Markers affect ownership and header syntax while retaining the scalar ABI.
cat > "$work/owned.z" <<'ZEN'
Ticket* = { serial: Owned<i32> }
issue* = (value: i32) Ticket { Ticket(serial: value) }
inspect* = (x: Ptr<Ticket>) i32 { x.serial }
redeem* = (x: Ticket) i32 { x.serial }
temporary* = () i32 { issue(7).serial }
Pair = { a: Owned<u16>, b: Owned<u16> }
both* = () u16 {
    p = Pair(a: 3, b: 4);
    p.a + p.b
}
Plain = { value: usize }
unchanged* = () usize {
    p = Plain(value: 6);
    record_at<Plain>(record_bytes<Plain>(p), 0).value + p.value
}
ZEN
for type in i8 i16 i32 i64 u8 u16 u32 u64 usize; do
    printf 'Handle_%s* = { raw: Owned<%s> }\n' "$type" "$type" >> "$work/owned.z"
done
cat > "$work/client.z" <<'ZEN'
{Ticket, issue, inspect, redeem} = @pkg.local.owned
client* = () i32 {
    token = issue(17);
    first = inspect(token);
    second = inspect(token);
    first + second + redeem(token)
}
ZEN
cat > "$work/check.c" <<'C'
#include "owned.c"
_Static_assert(sizeof(struct zen_record_Ticket) == sizeof(int32_t), "owned integer layout");
extern int32_t zen_client(void);
int main(void) {
    return zen_client() != 51 || zen_temporary() != 7 || zen_both() != 7 || zen_unchanged() != 12;
}
C

reject() {
    printf '%s\n' "$1" > "$work/reject.z"
    code=0
    "$compiler" --emit=c --interfaces "$work/api" "$work/reject.z" > "$work/bad.c" 2> "$work/error" || code=$?
    if [ "$code" != 1 ] || [ -s "$work/bad.c" ] || ! grep -Eq "$2" "$work/error"; then
        printf 'Unexpected result from %s for %s\n' "$compiler" "$1" >&2
        cat "$work/error" >&2
        exit 1
    fi
}

for compiler in "$@"; do
    "$compiler" --emit=zh "$work/owned.z" > "$work/api/owned.zh"
    grep -Fq 'serial: Owned<i32>' "$work/api/owned.zh"
    "$compiler" --emit=c "$work/owned.z" > "$work/owned.c"
    "$compiler" --emit=c --interfaces "$work/api" "$work/client.z" > "$work/client.c"
    "${CC:-cc}" -std=c11 "$work/check.c" "$work/client.c" -o "$work/check"
    "$work/check"

    for field in 'id*: Owned<i32>' 'id:: Owned<i32>' 'id: Owned' 'id: Owned<bool>' 'id: Owned<f32>' \
                 'id: Owned<f64>' 'id: Owned<void>' 'id: Owned<Plain>' 'id: Owned<Res<u8>>' \
                 'id: Owned<0>' 'id: Owned<i32, u8>' 'id: Res<Owned<u8>>'; do
        reject "Plain = { n: usize }
Bad = { $field }
check* = () void {}" 'record field type|owning field must be private|private immutable integer field'
    done
    reject 'take* = (x: Owned<usize>) usize { x }' 'supported scalar|unsupported parameter type'
    reject 'make* = () Owned<usize> { 0 }' 'supported scalar'

    imports='{Ticket, issue, inspect, redeem} = @pkg.local.owned'
    reject "$imports
peek* = (x: Ptr<Ticket>) i32 { x.serial }" 'field is private|unknown record field'
    reject "$imports
fake* = () Ticket { Ticket(serial: 4) }" 'field is private|named value for every record field'
    reject "$imports
again* = (x: Ticket) i32 { redeem(x); inspect(x) }" 'ownership was moved'
    reject "$imports
twice* = (x: Ticket) i32 { redeem(x); redeem(x) }" 'ownership was moved'
    reject "$imports
drop* = () void { issue(1); }" 'owned (value|storage) must be'

    # Test in the defining module so field privacy cannot mask an ownership bug.
    owner='Card = { num: Owned<usize> }'
    reject "$owner
Envelope = { card*: Card }
check* = () void {}" 'owning field must be private'
    reject "$owner
twice* = (x: Card) usize { x.num + x.num }" 'ownership was moved'
    reject "$owner
duplicate* = (x: Card) Card { x.num; x }" 'ownership was moved'
    reject "$owner
make = (n: usize) Res<Card> { Res.Some(Card(num: n)) }
drop* = () void { make(4); }" 'owned (value|storage) must be'
    reject "$owner
Envelope = { card: Card }
steal* = (box: Ptr<Envelope>) Card { box.card }" 'borrowed record|move the whole owning record'
    reject 'Pair = { left: Owned<i32>, right: Owned<i32> }
leak* = (p: Pair) i32 { p.left }' 'owned (value|storage) must be'
    reject "$owner
view* = (x: Card) usize { record_bytes<Card>(x).len() }" 'byte-copyable|expected this record type'
    reject "$owner
forge* = (raw: Slice<u8>) Card { record_at<Card>(raw, 0) }" 'byte-copyable|expected this record type'
    reject "$owner
Envelope = { card: Card }
fake* = (raw: Slice<u8>) Envelope { record_at<Envelope>(raw, 0) }" 'byte-copyable|expected this record type'
done
