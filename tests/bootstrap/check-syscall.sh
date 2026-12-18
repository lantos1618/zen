#!/bin/sh
set -eu
compiler=$1
case "$(uname -s)-$(uname -m)" in
    Linux-aarch64) target=linux_arm64 ;;
    Linux-x86_64) target=linux_x86_64 ;;
    *) echo "Direct Linux syscall check skipped on this host."; exit 0 ;;
esac
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-syscall.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
export ZEN_STD="${ZEN_STD:-$PWD/std}"
cp tests/bootstrap/syscall_client.z "$work"
echo 'calls = Executable(source: "syscall_client.z")' > "$work/build.z"
built=$("$compiler" build "$work/build.z" --target "$target" -o "$work")
binary=$built/targets/calls/calls
nm -u "$binary" > "$work/symbols"
if grep -Eq '[[:space:]](syscall|read|write|open|openat|close|mmap|munmap)(@|$)' "$work/symbols"; then
    echo "Unexpected libc I/O or syscall dependency" >&2
    exit 1
fi
"$binary" > "$work/actual"
printf 'direct write\n' | cmp - "$work/actual"
echo "$target direct read, write, openat, close, mmap and munmap passed."
