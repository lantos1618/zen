#!/bin/sh
set -eu

out=$(mktemp -d build/package-check.XXXXXX)
trap 'rm -rf -- "$out"' EXIT
compiler=$1
shift

"$compiler" test tests/bootstrap/Package.z -o "$out" "$@"
"${NM:-nm}" -u "$out"/zen-package.*/obj/check_spans.o | grep -Eq '(^|[[:space:]])_?zen_make_span$'
starter=$("$compiler" build zen-starter/Package.z -o "$out" "$@")
sh tests/bootstrap/check-starter.sh "$starter/targets/triage/triage"
"${NM:-nm}" -u "$starter/obj/triage.o" | grep -Eq '(^|[[:space:]])_?zen_triage_ticket$'

# The build supplies "answer". A sibling with that name must not shadow it.
cat > "$out/build.z" <<'ZEN'
app = Executable(source: "app.z", dependencies: [answer])
answer = StaticLibrary(source: "library.z", native_sources: ["answer impl.cpp"], include_dirs: ["."])
ZEN
echo 'value* = () u8 { 1 }' > "$out/answer.z"
cat > "$out/library.z" <<'ZEN'
get: () u8
ffi.bind(get, c.symbol("answer.h", "answer_value"))
value* = () u8 { get() }
ZEN
echo 'uint8_t answer_value(void);' > "$out/answer.h"
cat > "$out/answer impl.cpp" <<'CPP'
#include <string>
extern "C" unsigned char answer_value(void) { return std::string("Zen").size() == 3 ? 0 : 1; }
CPP
must_fail() {
    status=0
    "$compiler" "$@" > "$out/stdout" 2> "$out/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$out/stdout" ] || [ ! -s "$out/error" ]; then
        echo "expected rejection from $compiler $* (exit $status)" >&2
        cat "$out/error" >&2
        exit 1
    fi
}

# Neither a declared dependency nor a sibling makes a bare import valid.
printf '{value} = answer\nmain* = () u8 { value() }\n' > "$out/app.z"
must_fail build "$out/build.z" -o "$out" "$@"
printf '{value} = @pkg.local.answer\nmain* = () u8 { value() }\n' > "$out/app.z"
built=$("$compiler" build "$out/build.z" -o "$out/with spaces" "$@")
"$built/targets/app/app"

reject() {
    printf '%s\n' "$1" > "$out/bad.z"
    must_fail build "$out/bad.z" -o "$out/rejected"
    test ! -d "$out/rejected" || test -z "$(ls -A "$out/rejected")"
    grep -Fq "$2" "$out/error" || { cat "$out/error" >&2; exit 1; }
}

# Removing the dependency must not enable sibling lookup.
reject 'app = Executable(source: "app.z")' 'answer'
reject 'a = StaticLibrary(source: "app.z", source: "app.z")' 'repeated target argument'
reject 'a = StaticLibrary(source: "/app.z")' 'relative path'
reject 'a = Executable(source: "app.z", dependencies: [b])' 'unknown package dependency'
reject 'a = StaticLibrary(source: "app.z", dependencies: [a])' 'package dependency cycle'
reject 'a = StaticLibrary(source: "app.z")
b = Executable(source: "app.z", dependencies: [a, a])' 'duplicate package dependency'
reject 'a = StaticLibrary(source: "app.z", native_sources: ["answer impl.cpp", "./answer impl.cpp"])' 'duplicate native source'

# One root exposes public names across nested files. Only reachable files compile.
mkdir -p "$out/src/game/rules" "$out/vendor" "$out/api"
echo 'app = Executable(source: "src/main.z", local: "src", packages: packages.fetch())' > "$out/build.z"
echo 'lib = StaticLibrary(source: "vendor/bonus.z")' > "$out/packages.z"
echo 'bonus* = () u8 { 21 }' > "$out/vendor/bonus.z"
echo 'invalid =' > "$out/src/unused.z"
echo 'base* = () u8 { 20 }' > "$out/src/leaf.z"
printf '{base} = @pkg.local.leaf\nscore* = () u8 { base() }\n' > "$out/src/math.z"
printf '{score} = @pkg.local.math\npoints* = () u8 { score() }\n' > "$out/src/game/results.z"
echo 'Adjustment* = { amount*: u8 }' > "$out/src/game/rules/types.z"
printf '{Adjustment} = @pkg.local\nextra* = () Adjustment { Adjustment(amount: 1) }\n' > "$out/src/game/rules/adjust.z"
cp tests/bootstrap/modules/project_main.z "$out/src/main.z"
# A local module with the same name must not shadow the selected remote.
echo 'bonus* = () u8 { 0 }' > "$out/src/lib.z"
built=$("$compiler" build "$out/build.z" -o "$out" "$@")
"$built/targets/app/app"
mv "$out/src/lib.z" "$out/unselected.z"

# A selected name must have one public provider.
echo 'extra* = () u8 { 2 }' > "$out/src/duplicate.z"
must_fail build "$out/build.z" -o "$out" "$@"
echo 'extra = () u8 { 2 }' > "$out/src/duplicate.z"
built=$("$compiler" build "$out/build.z" -o "$out" "$@")
"$built/targets/app/app"

# Only a named local module can be resolved outside a package build.
echo 'base*: () u8' > "$out/api/leaf.zh"
"$compiler" --emit=c "$out/src/math.z" > "$out/sibling.c"
"$compiler" --emit=c "$out/src/math.z" --interfaces "$out/api" > "$out/interface.c"
for module in leaf @pkg.local @pkg.remote @pkg.remote.leaf '@dep()'; do
    printf '{base} = %s\nscore* = () u8 { base() }\n' "$module" > "$out/src/reject.z"
    must_fail --emit=c "$out/src/reject.z"
    must_fail --emit=c "$out/src/reject.z" --interfaces "$out/api"
done

# A packages.z file alone grants no access to external modules.
echo 'app = Executable(source: "src/main.z", local: "src")' > "$out/local.z"
must_fail build "$out/local.z" -o "$out" "$@"
printf '{bonus} = @pkg.local.lib\nscore* = () u8 { bonus() }\n' > "$out/src/math.z"
must_fail build "$out/build.z" -o "$out" "$@"
for module in '@pkg.remote.leaf' '@pkg.local.missing' '@dep(leaf)' leaf; do
    printf '{base} = %s\nscore* = () u8 { base() }\n' "$module" > "$out/src/math.z"
    must_fail build "$out/build.z" -o "$out" "$@"
done
printf '{points} = @pkg.local\nscore* = () u8 { points() }\n' > "$out/src/math.z"
must_fail build "$out/build.z" -o "$out" "$@"

# Both public interfaces expose the same record from a shared C++ dependency.
cat > "$out/build.z" <<'ZEN'
app = Executable(source: "app.z", dependencies: [left, right])
left = StaticLibrary(source: "left.z", dependencies: [base])
right = StaticLibrary(source: "right.z", dependencies: [base])
base = StaticLibrary(source: "library.z", native_sources: ["answer impl.cpp"], include_dirs: ["."])
ZEN
cat >> "$out/library.z" <<'ZEN'
Token* = { n*: u8 }
make_token* = () Token { Token(n: value()) }
ZEN
printf '{Token, make_token} = @pkg.local.base\nleft* = () Token { make_token() }\n' > "$out/left.z"
printf '{Token} = @pkg.local.base\nright* = (tok: Token) u8 { tok.n }\n' > "$out/right.z"
printf '{left} = @pkg.local.left\n{right} = @pkg.local.right\nmain* = () u8 { right(left()) }\n' > "$out/app.z"
built=$("$compiler" build "$out/build.z" -o "$out" "$@")
"$built/targets/app/app"

# Linking base transitively does not grant app a direct import.
printf '{make_token} = @pkg.local.base\nmain* = () u8 { make_token().n }\n' > "$out/app.z"
must_fail build "$out/build.z" -o "$out" "$@"
