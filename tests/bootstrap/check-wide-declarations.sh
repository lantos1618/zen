#!/bin/sh
set -eu
ulimit -c 0
zen=${1:?pass a Zen compiler}
out=$(mktemp -d build/wide.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

# Native sibling walks must use bounded stack space, even without tail calls.
check_functions() {
    "$zen" --emit=ir "$out/$1.z" > "$out/ir"
    test "$(grep -c '^fn ' "$out/ir")" -eq "$2"
}
awk 'BEGIN { for (i = 0; i < 4000; i++) printf "f%d = () usize { 1 }\n", i }' > "$out/functions.z"
check_functions functions 4000
awk 'BEGIN { for (i = 0; i < 2000; i++) printf "X%d = { n: usize }\n", i }' > "$out/records.z"
"$zen" --emit=ir "$out/records.z" > /dev/null
awk 'BEGIN {
    print "S = { n: usize"
    for (i = 0; i < 2400; i++) printf ", f%d = (s: S) usize { 1 }\n", i
    print "}"
}' > "$out/methods.z"
check_functions methods 2400

# Matching an authored header must also use bounded stack space.
cp "$out/functions.z" "$out/paired.z"
awk 'BEGIN { for (i = 0; i < 4000; i++) printf "f%d*: () usize\n", i }' > "$out/paired.zh"
(ulimit -s 1024 && check_functions paired 4000)

# Each import is a sibling, even when it needs its own catalog entry.
awk -v out="$out" 'BEGIN {
    for (i = 0; i < 400; i++) {
        file = out "/item" i ".zh"
        printf "Item%d* = { n*: usize }\n", i > file
        close(file)
        printf "{Item%d} = @pkg.local.item%d\n", i, i
    }
    print "last = (x: Item399) usize { x.n }"
}' > "$out/client.z"
(ulimit -s 1024 && "$zen" --emit=ir "$out/client.z" --interfaces "$out" > /dev/null)

# Use the final field and method so a truncated walk cannot pass.
awk 'BEGIN {
    print "X* = { first*: usize"
    for (i = 0; i < 4500; i++) printf ", f%d*: usize\n", i
    print "}"
}' > "$out/fields.zh"
printf '{X} = @pkg.local.fields\nf = (x: X) usize { x.f4499 }\n' > "$out/client.z"
"$zen" --emit=ir "$out/client.z" --interfaces "$out" > /dev/null
awk 'BEGIN {
    print "X* = { n*: usize }\nX.impl({"
    for (i = 0; i < 4500; i++) printf "%sf%d*: (x: X) usize\n", i ? ", " : "", i
    print "})"
}' > "$out/api.zh"
printf '{X} = @pkg.local.api\nf = (x: X) usize { x.f4499() }\n' > "$out/client.z"
"$zen" --emit=ir "$out/client.z" --interfaces "$out" > /dev/null

# Specializing a record scans the rest of its defining interface.
awk 'BEGIN {
    print "Box*<T> = { item*: T }"
    for (i = 0; i < 4500; i++) printf "f%d*: () usize\n", i
}' > "$out/boxes.zh"
awk 'BEGIN {
    print "{Box} = @pkg.local.boxes\nA = { n: usize }\nWide = { first: Box<A>"
    for (i = 0; i < 4200; i++) printf ", f%d: Box<A>\n", i
    print "}\nf = (b: Wide) usize { b.f4199.item.n }"
}' > "$out/client.z"
"$zen" --emit=ir "$out/client.z" --interfaces "$out" > /dev/null

# A flat record fits exactly one WAT arena page. Its last slot ends at 64 KiB.
for words in 8192 8193; do
    awk -v words="$words" 'BEGIN {
        printf "Wide* = { f0*: usize"
        for (i = 1; i < words; i++) printf ", f%d*: usize", i
        printf " }\nread* = (w: Wide) usize { w.f%d }\n", words - 1
    }' > "$out/words.z"
    status=0
    "$zen" --emit=wat "$out/words.z" > "$out/words.wat" 2> "$out/error" || status=$?
    if [ "$words" = 8192 ]; then
        test "$status" = 0
        grep -Fq 'i64.load offset=65528 ' "$out/words.wat"
    else
        test "$status" = 1
        test ! -s "$out/words.wat"
        grep -Fq 'unsupported syntax' "$out/error"
    fi
done

# fAa and fBB have the same symbol hash. Bind both by spelling, keeping
# reversed constructor arguments in source order and declaration slots intact.
awk 'BEGIN {
    printf "Wide* = { fAa*: usize"
    for (i = 1; i < 1023; i++) printf ", f%d*: usize", i
    printf ", fBB*: usize }\nmake* = (x: usize) Wide { Wide(fBB: x"
    for (i = 1022; i > 0; i--) printf ", f%d: x", i
    print ", fAa: x) }\nread* = (w: Wide) usize { w.fBB + w.fAa }"
}' > "$out/wide.z"
"$zen" --emit=ir "$out/wide.z" > "$out/ir"
grep -q 'field .* slot 1023 ' "$out/ir"
grep -q 'field .* slot 0 ' "$out/ir"
sed 's/fBB\*/fAa*/' "$out/wide.z" > "$out/duplicate.z"
if "$zen" --emit=ir "$out/duplicate.z" > /dev/null 2>"$out/error"; then exit 1; fi
grep -Fq 'duplicate record field' "$out/error"
sed 's/fBB: x/fAa: x/' "$out/wide.z" > "$out/duplicate.z"
if "$zen" --emit=ir "$out/duplicate.z" > /dev/null 2>"$out/error"; then exit 1; fi
grep -Fq 'expected one named value for every record field' "$out/error"
