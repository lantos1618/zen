#!/bin/sh
set -eu
umask 077
zen=$1
case "$zen" in /*) ;; *) zen=$PWD/$zen ;; esac
work=$(mktemp -d "$PWD/build/build-program.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
export ZEN_BUILD_CACHE="$work/cache"
mkdir "$work/cache" "$work/project"
cp -R "${ZEN_STD:-$PWD/std}/." "$work/std"
export ZEN_STD="$work/std"
echo 'version* = "1"' > "$ZEN_STD/version.zh"
cd "$work/project"
cat > packages.z <<'ZEN'
{Packages, local} = @pkg.std.dependency
packages* = () Packages { [local("values", "one.z")] }
ZEN
cat > build.z <<'ZEN'
{Artifact, Build, Optimization} = @pkg.std.build
{version} = @pkg.std.version
{packages} = @pkg.local.packages

write: (fd: i32, bytes: Slice<u8>) usize = ffi(c.symbol("unistd.h", "write"))

app = (b: Build) Artifact {
    logged = write(2, "configured\n");
    b.executable("my-app", "main.z").use(packages()).output("version.txt", version)
}

build* = (b: Build) Artifact {
    unused = b.executable("unused", "/no/such/source.z");
    b.optimization ?
        | .Native => app(b).also(b.executable("extra", "extra.z"))
        | _ => app(b)
}

install* = (b: Build) Artifact { app(b).copy("custom") }

test* = (b: Build) Artifact {
    b.test("check", "check.z", "harness.c")
}
ZEN
echo 'number* = () u8 { 1 }' > one.z
echo 'number* = () u8 { 2 }' > two.z
echo 'main* = () u8 { 0 }' > extra.z
echo '{number} = @pkg.remote.values
main* = () u8 { number() - 1 }' > main.z
echo 'value* = () u8 { 42 }' > check.z
echo '#include <stdint.h>
extern uint8_t zen_value(void);
int main(void) { return zen_value() != 42; }' > harness.c

# A hit skips host compilation but must still execute the build step.
positive='[1-9][0-9]*'
cold="$positive built, 0 reused"
partial="$positive built, $positive reused"
host_build() {
    expected=$1
    shift
    out=$(ZEN_BUILD_STATS=1 "$zen" build "$@" 2>err) || { cat err >&2; exit 1; }
    grep -Eq "^host modules: $expected$" err && grep -qx configured err || {
        echo "build $*: expected $expected and a fresh configuration" >&2
        cat err >&2
        exit 1
    }
}
host_build "$cold" .
"$out/targets/my-app/my-app"
test "$(cat "$out/targets/my-app/version.txt")" = 1
test ! -e "$out/targets/extra" && test ! -e custom

# A new project root and edited target source leave the host inputs unchanged.
mkdir "$work/other"
cp build.z packages.z one.z "$work/other"
echo 'main* = () u8 { 7 }' > "$work/other/main.z"
host_build "0 built, $positive reused" "$work/other"
status=0
"$out/targets/my-app/my-app" || status=$?
test "$status" -eq 7
sed 's/my-app/other/' build.z > "$work/other/build.z"
host_build "$partial" "$work/other"
test "$(cat "$out/targets/other/version.txt")" = 1

# An imported interface can change a compiled constant without a source edit.
echo 'version* = "2"' > "$ZEN_STD/version.zh"
host_build "$partial" .
test "$(cat "$out/targets/my-app/version.txt")" = 2
host_build "$partial" . -O2
"$out/targets/extra/extra"
host_build "$partial" install
cmp "$out/targets/my-app/my-app" custom
"$zen" test .
# Editing an imported build helper must invalidate the host executable.
sed 's/one.z/two.z/' packages.z > changed
mv changed packages.z
host_build "$partial" .
status=0
"$out/targets/my-app/my-app" || status=$?
test "$status" -eq 1

reject() {
    if "$zen" build . "$@" >out 2>err; then echo 'invalid build succeeded' >&2; exit 1; fi
    test ! -s out && test -s err
}
reject --step missing
reject --step 'bad-name'
(export ZEN_HOST_CC=false; reject)
grep -q 'false: package command failed' err
# Group-writable caches must never supply executable code.
chmod g+w "$ZEN_BUILD_CACHE"
host_build "$cold" .
chmod g-w "$ZEN_BUILD_CACHE"
cat >build.z <<'ZEN'
{Build, Artifact} = @pkg.std.build
build* = (b: Build) Artifact { b.executable("a", "extra.z").object("ignored.o") }
ZEN
reject
grep -q 'unexpected or repeated target argument' err
cat >build.z <<'ZEN'
{Build, Artifact} = @pkg.std.build
build* = (b: Build) Artifact {
    first = b.library("first", "one.z");
    second = b.library("second", "two.z").depends_on(first);
    first.depends_on(second)
}
ZEN
reject
grep -q 'dependency cycle' err
echo 'Typed build steps, host cache, package lists and graph validation passed'
