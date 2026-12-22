#!/bin/sh
set -eu
compiler=$1
shift
case "$(uname -s)" in
    Darwin) os=MacOS; host=macos; other=linux ;;
    Linux) os=Linux; host=linux; other=macos ;;
    *) os=Posix; host=posix; other=linux ;;
esac
case "$(uname -m)" in
    arm64|aarch64) arch=arm64 ;;
    x86_64) arch=x86_64 ;;
    *) arch=unknown ;;
esac
work=$(mktemp -d build/stdlib-check.XXXXXX)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/src" "$work/include"
echo '#error "project include_dirs escaped into the standard library"' > "$work/include/sock.h"
cp tests/compiler/actor_client.z tests/compiler/sock_client.z tests/compiler/http_client.z \
    tests/compiler/json_client.z tests/compiler/process_client.z tests/compiler/allocator_client.z \
    tests/compiler/arena_client.z tests/compiler/stream_client.z tests/compiler/events_client.z "$work/src"

# A local file cannot shadow an installed standard module. Only real imports
# should contribute objects, even when two libraries use the same private one.
echo 'unrelated* = () u8 { 2 }' > "$work/src/sock.z"
cat > "$work/build.z" <<'ZEN'
net = Executable(source: "src/sock_client.z", local: "src", include_dirs: ["include"])
messages = Executable(source: "src/actor_client.z")
transfer = Executable(source: "src/stream_client.z")
readiness = Executable(source: "src/events_client.z")
http = Executable(source: "src/http_client.z")
json = Executable(source: "src/json_client.z")
process = Executable(source: "src/process_client.z")
allocators = Executable(source: "src/allocator_client.z")
arena = Executable(source: "src/arena_client.z")
app = Executable(source: "app.z", dependencies: [left, right])
left = StaticLibrary(source: "left.z")
right = StaticLibrary(source: "right.z")
ZEN
# Both dependency discovery and compilation must select the host branch.
# The executable also inherits the math library from both static libraries.
cat > "$work/left.z" <<ZEN
{target, Module} = @pkg.builtin
{cos} = @pkg.std.math
{is_valid_utf8} = provider()
provider = () Module {
    target.os ?
        | .$os => @pkg.std.bytes
        | _ => @pkg.std.unselected
}
left* = () bool { is_valid_utf8("Zen") && cos(0.0) == 1.0 }
ZEN
cat > "$work/right.z" <<'ZEN'
{is_valid_utf8} = @pkg.std.bytes
{sin} = @pkg.std.math
right* = () bool { is_valid_utf8("Zen") && sin(0.0) == 0.0 }
ZEN
cat > "$work/app.z" <<'ZEN'
{left} = @pkg.local.left
{right} = @pkg.local.right
main* = () u8 {
    left() && right() ? 0
    1
}
ZEN
built=$("$compiler" build "$work" --target "${host}_$arch" -o "$work" "$@")
for name in net messages http json process allocators arena app; do
    ZEN_STD_TEST=zen "$built/targets/$name/$name"
done
printf 'zen\n' > "$work/input"
"$built/targets/transfer/transfer" < "$work/input" > "$work/output"
cmp "$work/input" "$work/output"
# An empty pipe makes stdin report peer hangup to the reactor.
: | "$built/targets/readiness/readiness" > "$work/out"
for target in "${other}_$arch" unknown_target; do
    status=0
    "$compiler" build "$work" --target "$target" -o "$work/rejected" "$@" > "$work/out" 2> "$work/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$work/out" ] || [ -d "$work/rejected" ] ||
        ! grep -Eq 'unsupported package target|usage: zen' "$work/error"; then
        echo "expected rejection of --target $target before building" >&2
        cat "$work/error" >&2
        exit 1
    fi
done
sh tests/compiler/check-arena.sh "$compiler"
sh tests/compiler/check-os.sh "$compiler"
sh tests/compiler/check-ascii.sh "$compiler"
sh tests/compiler/check-primitive-impl.sh "$compiler"
sh tests/compiler/check-socket-events.sh "$compiler"
sh tests/compiler/check-handoff.sh "$compiler"
sh tests/compiler/check-mailbox-ownership.sh "$compiler"
case "${host}_$arch" in
    linux_arm64|linux_x86_64) sh tests/compiler/check-syscall.sh "$compiler" ;;
esac

# Missing standard modules cannot fall back to a local provider.
echo 'app = Executable(source: "app.z", local: "src")' > "$work/build.z"
echo 'value* = () u8 { 0 }' > "$work/src/only_local.z"
printf '{value} = @pkg.std.only_local\nmain* = () u8 { value() }\n' > "$work/app.z"
if "$compiler" build "$work/build.z" -o "$work" "$@" > "$work/out" 2> "$work/error"; then
    echo "unexpected standard import from the local root" >&2
    exit 1
fi
grep -q only_local "$work/error"

# A diagnostic in an installed header points to the selected source even if
# the project's interface directory has another header with the same name.
mkdir "$work/std"
echo 'value*: () bad_type' > "$work/std/thing.zh"
echo 'value*: () u8' > "$work/src/thing.zh"
printf '{value} = @pkg.std.thing\nmain* = () u8 { value() }\n' > "$work/app.z"
if ZEN_STD="$PWD/$work/std" "$compiler" --emit=c --interfaces "$work/src" "$work/app.z" > "$work/out" 2> "$work/error"; then
    echo "accepted invalid installed header" >&2
    exit 1
fi
grep -Fq "$work/std/thing.zh:11-19:" "$work/error"
echo "Standard sockets, actors, streams, events, HTTP, JSON, processes, allocators, arena, link dependencies and namespace isolation passed."
