#!/bin/sh
set -eu

zen=$1
export ZEN_STD="${ZEN_STD:-$PWD/std}"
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

# A standalone source can use a sibling implementation and an installed
# standard interface in the same compilation.
cat > "$work/standard.z" <<'ZEN'
{answer} = @pkg.local.math
{equal} = @pkg.std.bytes
run* = () usize {
    equal("Zen", "Zen") ? answer(41)
    0
}
ZEN
"$zen" --emit=c "$work/standard.z" -o "$work/standard.c"
"$zen" --emit=c --interfaces "$ZEN_STD" "$ZEN_STD/bytes.z" -o "$work/bytes.c"
printf '#include <stddef.h>\nextern size_t zen_run(void);\nint main(void) { return zen_run() != 42; }\n' > "$work/main.c"
"${CC:-cc}" -std=c11 "$work/standard.c" "$work/bytes.c" "$work/main.c" -o "$work/standard"
"$work/standard"
"$zen" --emit=ir "$work/standard.z" > "$work/standard.ir"
grep -Eq '^fn .*answer\(' "$work/standard.ir"
grep -Eq '^extern fn .*equal\(' "$work/standard.ir"

# A sibling can select its own standard dependency. Only the selected header
# exists, and the sibling's imports must stay private to it.
cat > "$work/helper.z" <<'ZEN'
{target} = @pkg.builtin
{equal} = target.os ? | .Linux => @pkg.std.bytes | _ => @pkg.std.not_installed
selected* = (x: usize) usize {
    equal("Zen", "Zen") ? x + 1
    0
}
ZEN
cat > "$work/via-sibling.z" <<'ZEN'
{selected} = @pkg.local.helper
run* = () usize { selected(41) }
ZEN
"$zen" --target-os=linux --emit=c "$work/via-sibling.z" -o "$work/via-sibling.c"
"${CC:-cc}" -std=c11 "$work/via-sibling.c" "$work/bytes.c" "$work/main.c" -o "$work/via-sibling"
"$work/via-sibling"

reject_standalone() {
    if "$zen" --target-os=linux --emit=c "$work/$1.z" > "$work/rejected" 2> "$work/error"; then
        echo "unexpected sibling access through $1.z" >&2
        exit 1
    fi
    test ! -s "$work/rejected"
    grep -Eq "$2" "$work/error" || { cat "$work/error" >&2; exit 1; }
}
printf '{selected} = @pkg.local.helper\nrun* = () bool { equal("Zen", "Zen") }\n' > "$work/leaked.z"
reject_standalone leaked 'unknown function'

# A local bytes.z and a transitive standard bytes.zh cannot share a catalog
# entry, regardless of which one we encounter first.
echo 'extra* = () usize { 1 }' > "$work/bytes.z"
printf '{extra} = @pkg.local.bytes\n{selected} = @pkg.local.helper\nrun* = () usize { selected(extra()) }\n' > "$work/local-first.z"
printf '{selected} = @pkg.local.helper\n{extra} = @pkg.local.bytes\nrun* = () usize { selected(extra()) }\n' > "$work/std-first.z"
for order in local-first std-first; do
    reject_standalone "$order" 'different modules share one interface name|module already imported'
done
sed 's/\.helper/.invalid_helper/' "$work/via-sibling.z" > "$work/invalid-client.z"
sed 's/@pkg\.std\.bytes/@pkg.remote.bytes/' "$work/helper.z" > "$work/invalid_helper.z"
reject_standalone invalid-client 'only import @pkg.std'
sed 's/@pkg\.std\.bytes/bytes/' "$work/helper.z" > "$work/invalid_helper.z"
reject_standalone invalid-client 'expected @pkg.local.name|invalid target.os match'

cat > "$work/standard-console.z" <<'ZEN'
{println} = @pkg.std.stdout
main* = () bool { println("Zen") }
ZEN
"$zen" --emit=ir --target-os=web "$work/standard-console.z" > "$work/console.ir"
grep -Eq '^extern fn .*println\(' "$work/console.ir"

cat > "$work/standard-ascii.z" <<'ZEN'
{AsciiTrait} = @pkg.std.ascii
valid* = () bool { byte :: u8 = 0x35; byte.is_ascii_digit() }
ZEN
"$zen" --emit=ir "$work/standard-ascii.z" > "$work/ascii.ir"
grep -Eq '^extern fn .*is_ascii_digit\(' "$work/ascii.ir"

# A source file is not a substitute for the standard package's interface.
mkdir "$work/no-std-interface"
echo 'digit* = (byte: u8) bool { true }' > "$work/no-std-interface/ascii.z"
if ZEN_STD="$work/no-std-interface" "$zen" --emit=ir "$work/standard-ascii.z" >"$work/rejected" 2>"$work/error"; then
    echo 'standard import without .zh unexpectedly compiled' >&2
    exit 1
fi
test ! -s "$work/rejected"
grep -Eq 'could not open interface|not a declared package dependency' "$work/error"

# Standard interfaces can import other standard interfaces in standalone mode.
cat > "$work/standard-nested.z" <<'ZEN'
{json_reader} = @pkg.std.json
valid* = () bool {
    json_reader("[]", 0, 2) ? .Some(_) => true
    false
}
ZEN
"$zen" --emit=ir "$work/standard-nested.z" > "$work/nested-std.ir"
grep -Eq '^extern fn .*json_reader\(' "$work/nested-std.ir"
mkdir "$work/api"
echo 'answer*: (x: usize) usize' > "$work/api/math.zh"
"$zen" --emit=ir "$work/use.z" --interfaces "$work/api" > "$work/external.ir"
grep -Eq '^extern fn .*answer\(' "$work/external.ir"

printf '{answer} = @pkg.local.math\nrun* = () usize { unused() }\n' > "$work/hidden.z"
printf '{run} = @pkg.local.use\nouter* = () usize { run() }\n' > "$work/nested.z"
printf '{run} = @pkg.local.self\nrun* = () usize { 0 }\n' > "$work/self.z"
reject_standalone hidden 'unknown function'
reject_standalone nested 'only import @pkg.std'
reject_standalone self 'itself'
