#!/bin/sh
set -eu
compiler=${1:?pass a Zen compiler}
export ZEN_STD="${ZEN_STD:-$PWD/std}"
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-mailbox.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT

echo 'ownership = Executable(source: "main.z")' > "$work/build.z"
cat > "$work/main.z" <<'ZEN'
{Address, Mailbox, mailbox} = @pkg.std.mailbox
{FileDescriptor, OwnedDescriptor, adopt_descriptor_unchecked} = @pkg.std.os

duplicate: (fd: i32) i32 = ffi(c.symbol("unistd.h", "dup"))

live = (handle: i32) bool { FileDescriptor(handle: duplicate(handle)).close() }

unexpected = (file: OwnedDescriptor) bool {
    file.close();
    false
}

transfer = (to: Address, handle: i32) bool {
    to.send_descriptor(adopt_descriptor_unchecked(FileDescriptor(handle: handle))) ?
        | .Ok(_) => true
        | .Err(file) => unexpected(file)
}

words = (inbox: Mailbox) bool {
    to = inbox.address;
    to.send(-2) || !to.send(1) ? false
    inbox.receive_descriptor() ? .Some(file) => unexpected(file)
    !live(1) || !to.send_address(to) ? false
    inbox.receive_descriptor() ? .Some(file) => unexpected(file)
    !to.send(1) || inbox.receive_address().valid() ? false
    !to.send_address(to) || inbox.receive() != -1 ? false
    to.send(0) && inbox.receive() == 0 && to.send(0x7fffffff) && inbox.receive() == 0x7fffffff
}

wrong_receiver = (inbox: Mailbox) bool {
    first = duplicate(1);
    !transfer(inbox.address, first) || inbox.receive() != -1 || live(first) ? false
    second = duplicate(1);
    transfer(inbox.address, second) && !inbox.receive_address().valid() && !live(second)
}

// Closing the inbox must reclaim both queued descriptors, skip the plain
// word between them, and leave the already received descriptor alone.
teardown = (inbox: Mailbox, received: OwnedDescriptor) bool {
    first = duplicate(1);
    word = duplicate(1);
    second = duplicate(1);
    ok = received.view_unchecked().handle == 0 && transfer(inbox.address, first) &&
        inbox.address.send(word) && transfer(inbox.address, second);
    inbox.close();
    claimed = received.close();
    ok && claimed && !live(first) && !live(second) && FileDescriptor(handle: word).close()
}

main* = () u8 {
    inbox = mailbox();
    !inbox.valid() || !words(inbox) || !wrong_receiver(inbox) ? 1
    // stdin is /dev/null. Reuse its slot to exercise the descriptor-zero tag.
    !FileDescriptor(handle: 0).close() || !transfer(inbox.address, duplicate(1)) ? 2
    inbox.receive_descriptor() ? .Some(file) => finish(inbox, file)
    3
}

finish = (inbox: Mailbox, file: OwnedDescriptor) u8 {
    teardown(inbox, file) ? 0
    4
}
ZEN
built=$("$compiler" build "$work" -o "$work")
"$built/targets/ownership/ownership" </dev/null >/dev/null
