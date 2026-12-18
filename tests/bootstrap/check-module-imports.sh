#!/bin/sh
set -eu

zen=$1
work=$(mktemp -d "${TMPDIR:-/tmp}/zen-imports.XXXXXX")
trap 'rm -rf -- "$work"' EXIT

cat > "$work/client.z" <<'ZEN'
{target, Module} = @pkg.builtin
{run} = provider()
main* = () usize { run(17) }

provider = () Module {
    target.os ?
      | .MacOS => @pkg.local.macos
      | .Windows => @pkg.local.windows
      | .Web => (target.os ? | .Web => @pkg.local.web | _ => missing())
      | .Linux => platform()
      | _ => @pkg.local.portable
}

platform = () Module { choose() }
choose = () Module { @pkg.local.linux }
ZEN

# Each compilation has exactly one interface available.
check_selected() {
    module=$1
    shift
    mkdir "$work/$module"
    echo 'run*: (x: usize) usize' > "$work/$module/$module.zh"
    ir="$work/$module/client.ir"
    "$zen" --emit=ir "$@" --interfaces "$work/$module" "$work/client.z" -o "$ir"
    grep -q 'extern fn .*run(' "$ir"
    if grep -Eq 'provider|platform|choose|missing' "$ir"; then
        echo "$module: compile-time function leaked into IR" >&2
        exit 1
    fi
}

for os in linux macos web windows; do
    check_selected "$os" "--target-os=$os"
done
check_selected portable

cat > "$work/cycle.z" <<'ZEN'
{Module} = @pkg.builtin
{run} = first()
main* = () usize { run(17) }
first = () Module { second() }
second = () Module { first() }
ZEN
cat > "$work/shadow.z" <<'ZEN'
{target} = @pkg.builtin
read* = (target: usize) usize { target.os ? | .Linux => 1 | _ => 2 }
ZEN

# Even an unselected nested Web arm must spell its module path explicitly.
# Use an existing name so a missing interface cannot cause the rejection.
sed 's/@pkg\.local\.web/linux/' "$work/client.z" > "$work/bare-nested.z"

reject_selector() {
    if "$zen" --emit=ir --target-os=linux --interfaces "$work/linux" "$work/$1.z" >"$work/rejected" 2>"$work/error"; then
        echo "$1.z: expected rejection" >&2
        exit 1
    fi
    test ! -s "$work/rejected"
    grep -Eq "$2" "$work/error" || { cat "$work/error" >&2; exit 1; }
}
reject_selector cycle 'cycle in compile-time module selection|invalid target.os match'
reject_selector shadow 'builtin import'
reject_selector bare-nested 'expected @pkg.local.name|invalid target.os match'

# Plain positional inputs carry direct sibling implementations into the same
# compilation. An explicit interface directory must still produce externs.
cat > "$work/math.z" <<'ZEN'
step = (x: usize) usize { x + 1 }
answer* = (x: usize) usize { step(x) }
unused* = () usize { 17 }
ZEN
cat > "$work/use.z" <<'ZEN'
{answer} = @pkg.local.math
run* = () usize { answer(41) }
ZEN
"$zen" --emit=c "$work/use.z" -o "$work/whole.c"
printf '\nint main(void) { return zen_run() != 42; }\n' >> "$work/whole.c"
"${CC:-cc}" -std=c11 "$work/whole.c" -o "$work/whole"
"$work/whole"
"$zen" --emit=ir "$work/use.z" > "$work/whole.ir"
grep -Eq '^fn .*answer\(' "$work/whole.ir"
mkdir "$work/api"
echo 'answer*: (x: usize) usize' > "$work/api/math.zh"
"$zen" --emit=ir "$work/use.z" --interfaces "$work/api" > "$work/external.ir"
grep -Eq '^extern fn .*answer\(' "$work/external.ir"

printf '{answer} = @pkg.local.math\nrun* = () usize { unused() }\n' > "$work/hidden.z"
printf '{run} = @pkg.local.use\nouter* = () usize { run() }\n' > "$work/nested.z"
printf '{run} = @pkg.local.self\nrun* = () usize { 0 }\n' > "$work/self.z"
for invalid in hidden nested self; do
    if "$zen" --emit=c "$work/$invalid.z" > "$work/rejected" 2> "$work/error"; then
        echo "unexpected sibling access through $invalid.z" >&2
        exit 1
    fi
    test ! -s "$work/rejected"
done
