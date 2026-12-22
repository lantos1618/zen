#!/bin/sh
set -eu
compiler=${1:?pass a Zen compiler}
export ZEN_STD="${ZEN_STD:-$PWD/std}"
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-handoff.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

# check-stdlib runs the successful actor handoff, retry, and stream copy.
# Compile the invalid paths against the same installed mailbox API.
reject() {
    cat > "$work/reject.z" <<ZEN
{Address, Mailbox} = @pkg.std.mailbox
{OwnedDescriptor, FileDescriptor} = @pkg.std.os
test* = $1
ZEN
    code=0
    "$compiler" --emit=c --interfaces "$work" "$work/reject.z" > "$work/out" 2> "$work/error" || code=$?
    if [ "$code" != 1 ] || [ -s "$work/out" ] || ! grep -Eq "$2" "$work/error"; then
        printf 'Unexpected handoff result from %s for %s\n' "$compiler" "$1" >&2
        cat "$work/error" >&2
        exit 1
    fi
}

moved='ownership was moved'
lost='owned (value|storage) must be'
wrong_type='argument type does not match|expected this record type'

reject '(file: OwnedDescriptor) bool { file.close(); file.close() }' "$moved"
reject '(file: OwnedDescriptor) FileDescriptor { file.close(); file.view_unchecked() }' "$moved"
reject '(to: Address, file: OwnedDescriptor) bool {
    to.send_descriptor(file) ?
        | .Ok(_) => file.close()
        | .Err(returned) => returned.close()
}' "$moved"
reject '(to: Address, file: OwnedDescriptor) Res<void, OwnedDescriptor> {
    to.send_descriptor(file) ?
        | .Ok(_) => to.send_descriptor(file)
        | .Err(returned) => Res.Err(returned)
}' "$moved"

reject '(to: Address, file: OwnedDescriptor) void { to.send_descriptor(file); }' "$lost"
reject '(to: Address, file: OwnedDescriptor) bool {
    to.send_descriptor(file) ? | .Ok(_) => true | .Err(_) => false
}' "$lost"
reject '(inbox: Mailbox) void { inbox.receive_descriptor(); }' "$lost"
reject '(inbox: Mailbox) bool {
    inbox.receive_descriptor() ? .Some(_) => true
    false
}' "$lost"

for type in FileDescriptor 'Ptr<OwnedDescriptor>'; do
    reject "(to: Address, file: $type) Res<void, OwnedDescriptor> { to.send_descriptor(file) }" "$wrong_type"
done
