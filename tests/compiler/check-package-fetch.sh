#!/bin/sh
set -eu

compiler=$1
shift
out=$(mktemp -d "$PWD/build/package-fetch.XXXXXX")
trap 'rm -rf -- "$out"' EXIT

# Pin a working version and move the branch to a different implementation.
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE GIT_OBJECT_DIRECTORY
repo=$out/upstream
git init -q --template= "$repo"
mkdir "$repo/src"
echo 'value* = () u8 { 0 }' > "$repo/src/lib.z"
git -C "$repo" add src/lib.z
git -C "$repo" -c user.name=Zen -c user.email=zen@example.invalid commit -qm release
pin=$(git -C "$repo" rev-parse HEAD)
echo 'value* = () u8 { 1 }' > "$repo/src/lib.z"
git -C "$repo" -c user.name=Zen -c user.email=zen@example.invalid commit -qam later

echo 'app = Executable(source: "main.z", packages: packages.fetch())' > "$out/build.z"
echo 'other = Executable(source: "main.z", packages: packages.fetch())' >> "$out/build.z"
printf '{value} = @pkg.remote.lib\nmain* = () u8 { value() }\n' > "$out/main.z"
package() {
    printf 'lib = Git(url: "file://%s", commit: "%s", source: "%s")\n' "$repo" "$1" "$2" > "$out/packages.z"
}
package "$pin" src/lib.z
built=$("$compiler" build "$out/build.z" -o "$out" "$@")
"$built/targets/app/app"
"$built/targets/other/other"

# A successful fetch for one target cannot grant a different target access.
echo 'isolated = Executable(source: "main.z")' >> "$out/build.z"
if "$compiler" build "$out/build.z" -o "$out" "$@" > "$out/stdout" 2> "$out/stderr"; then
    echo "unexpected access to another target's remote dependency" >&2
    exit 1
fi
echo 'app = Executable(source: "main.z", packages: packages.fetch())' > "$out/build.z"

reject() {
    package "$1" "$2"
    shift 2
    if "$compiler" build "$out/build.z" -o "$out" "$@" > "$out/stdout" 2> "$out/stderr"; then
        echo "expected rejection of invalid Git package" >&2
        exit 1
    fi
}
reject HEAD src/lib.z "$@"
reject "$pin" ../src/lib.z "$@"
