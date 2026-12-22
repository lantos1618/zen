#!/bin/sh
set -eu

# Everything, including the Git remotes and the compiler configuration cache,
# lives under the test directory. No network access is needed.
zen=$1
shift
tmp=$(mktemp -d "$PWD/build/package-resolver.XXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
export ZEN_STD=${ZEN_STD:-"$PWD/std"}
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1 ZEN_BUILD_CACHE="$tmp/host"
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY
leaf=$tmp/leaf
mid=$tmp/mid
app=$tmp/app
mkdir "$app" "$tmp/host"
for repo in "$leaf" "$mid"; do
    git init -q --template= "$repo"
    git -C "$repo" config user.name Zen
    git -C "$repo" config user.email zen@example.invalid
done

release() {
    git -C "$1" add "$2"
    git -C "$1" commit -qm "$3"
    git -C "$1" tag -a -m "$3" "v$3"
}
project() {
    cat > "$1/build.z" <<ZEN
{Build, Artifact} = @pkg.std.build
{Packages, git} = @pkg.std.dependency

build* = (b: Build) Artifact {
    b.executable("app", "main.z").use([$2])
}
ZEN
}
run() {
    out=$("$zen" build "$@")
    "$out/targets/app/app"
}
reject() {
    if "$zen" build "$app" "$@" >"$tmp/out" 2>"$tmp/err"; then
        echo "expected package resolution to fail" >&2
        exit 1
    fi
}

# Prefer the highest matching stable tag below the next major version.
echo 'leaf* = () u8 { 1 }' > "$leaf/pub.z"
release "$leaf" pub.z 1.2.0
echo 'leaf* = () u8 { 0 }' > "$leaf/pub.z"
release "$leaf" pub.z 1.10.0
pin=$(git -C "$leaf" rev-parse HEAD)
echo 'leaf* = () u8 { 2 }' > "$leaf/pub.z"
release "$leaf" pub.z 2.0.0
leafdep="git(\"leaf\", \"file://$leaf\", \"1.2.0\", \"pub.z\")"
project "$mid" "$leafdep"
printf '{leaf} = @pkg.remote.leaf\nmain* = () u8 { leaf() }\n' > "$mid/main.z"
run "$mid" "$@"
grep -q "$pin" "$mid/packages.lock"
printf '{leaf} = @pkg.remote.leaf\nanswer* = () u8 { leaf() }\n' > "$mid/pub.z"
git -C "$mid" add packages.lock
release "$mid" pub.z 1.0.0

# Only the direct requirements in mid's lockfile are inherited. Its build.z
# is never evaluated by app, and the transitive leaf is private to mid.
middep="git(\"mid\", \"file://$mid\", \"1.0.0\", \"pub.z\")"
project "$app" "$middep"
printf '{answer} = @pkg.remote.mid\nmain* = () u8 { answer() }\n' > "$app/main.z"
run "$app" "$@"
grep -q "transitive.*$pin" "$app/packages.lock"
cp "$app/main.z" "$tmp/original"
cp "$mid/main.z" "$app/main.z"
reject "$@"
cp "$tmp/original" "$app/main.z"

# A normal build is offline once cached. An explicit update can select a
# different transitive revision within the dependency's original constraints.
mv "$leaf" "$tmp/offline"
run "$app" "$@"
mv "$tmp/offline" "$leaf"
echo 'leaf* = () u8 { 0 } // newer' > "$leaf/pub.z"
release "$leaf" pub.z 1.11.0
run "$app" "$@"
grep -q "$pin" "$app/packages.lock"
run "$app" --update "$@"
grep -q "$(git -C "$leaf" rev-parse HEAD)" "$app/packages.lock"

# A shared leaf cannot use two major versions. Backtrack from mid 1.1 to
# 1.0, then require the incompatible version and check lock preservation.
project "$mid" "git(\"leaf\", \"file://$leaf\", \"2.0.0\", \"pub.z\")"
"$zen" build "$mid" "$@" > "$tmp/out"
release "$mid" packages.lock 1.1.0
project "$app" "$middep, $leafdep"
run "$app" --update "$@"
grep -q "direct.*1.0.0" "$app/packages.lock"
cp "$app/packages.lock" "$tmp/pins"
project "$app" "git(\"mid\", \"file://$mid\", \"1.1.0\", \"pub.z\"), $leafdep"
reject "$@"
grep -q 'incompatible package requirements' "$tmp/err"
cmp "$tmp/pins" "$app/packages.lock"

project "$app" "git(\"leaf\", \"file://$leaf\", \"$pin\", \"pub.z\")"
cp "$mid/main.z" "$app/main.z"
run "$app" "$@"
grep -q "$pin" "$app/packages.lock"

# Multiple active targets agree on one version and publish the strongest
# compatible minimum once. An identical third request creates no extra edge.
cat > "$app/build.z" <<ZEN
{Build, Artifact} = @pkg.std.build
{Packages, git} = @pkg.std.dependency

build* = (b: Build) Artifact {
    app = b.executable("app", "main.z").use([
        git("leaf", "file://$leaf", "1.7.0", "pub.z"),
        $leafdep
    ]);
    other = b.executable("other", "main.z").use([$leafdep]);
    app.also(other)
}
ZEN
run "$app" "$@"
"$out/targets/other/other"
test "$(wc -l < "$app/packages.lock")" -eq 1
grep -q 'leaf.*1[.]7[.]0.*direct' "$app/packages.lock"
# An independent target cannot import another target's dependency, even if
# the exact same source and package name are visible to its own dependency.
cat > "$app/build.z" <<ZEN
{Build, Artifact} = @pkg.std.build
{Packages, git} = @pkg.std.dependency

build* = (b: Build) Artifact {
    app = b.executable("app", "main.z").use([$leafdep]);
    other = b.executable("other", "main.z").use([$middep]);
    app.also(other)
}
ZEN
reject "$@"
grep -q 'missing or ambiguous package binding' "$tmp/err"

# A malformed or redirected lock must fail closed and remain unchanged.
project "$app" "$leafdep"
printf 'broken\n' > "$app/packages.lock"
reject "$@"
grep -q 'packages.lock' "$tmp/err"
mv "$app/packages.lock" "$tmp/broken"
test "$(cat "$tmp/broken")" = broken
cp "$tmp/pins" "$tmp/redirect"
ln -s "$tmp/redirect" "$app/packages.lock"
reject "$@"
grep -q 'packages.lock' "$tmp/err"
test -L "$app/packages.lock"
cmp "$tmp/pins" "$tmp/redirect"

echo 'Package resolution checks passed'
