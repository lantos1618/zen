#!/bin/sh
set -eu

out=$(mktemp -d build/trait-reflection.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

cat > "$out/work.zh" <<'EOF'
WorkTrait*<Worker> = { run: (item: Worker) usize }
Bare* = { n*: usize }
apply* = <T: WorkTrait>(target: T) usize { target.run() }
EOF
cat > "$out/items.zh" <<'EOF'
{WorkTrait} = @pkg.local.work
Zebra* = { n*: usize }
Amber* = { n: usize }
Hidden* = { n: usize }
Amber.impl(WorkTrait, { run*: (self: Amber) usize })
Zebra.impl(WorkTrait, { run*: (self: Zebra) usize })
Hidden.impl(WorkTrait, { run*: (self: Hidden) usize })
EOF
cat > "$out/other.zh" <<'EOF'
WorkTrait*<T> = { run: (worker: T) usize }
Another* = { n: usize }
Another.impl(WorkTrait, { run*: (self: Another) usize })
EOF
cat > "$out/wrong.zh" <<'EOF'
{WorkTrait} = @pkg.local.work
Bad* = { n: usize }
Bad.impl(WorkTrait, { run*: (self: Bad) bool })
EOF
cat > "$out/self.zh" <<'EOF'
{WorkTrait, Bare} = @pkg.local.work
Own* = { n: usize }
Own.impl(WorkTrait, { run*: (self: Own) usize })
LocalTrait*<Record> = { size: (value: Record) usize }
Bare.impl(LocalTrait, { size*: (self: Bare) usize })
EmptyTrait*<T> = { size: (value: T) usize }
work_names*: () Slice<u8>
local_names*: () Slice<u8>
empty_names*: () Slice<u8>
both*: () usize
EOF
cat > "$out/self.z" <<'EOF'
{apply} = @pkg.local.work
{Amber, Zebra} = @pkg.local.items
{Another} = @pkg.local.other
Own.impl(WorkTrait, { run = (self: Own) usize { self.n } })
Bare.impl(LocalTrait, { size = (self: Bare) usize { 5 } })
work_names = () Slice<u8> { @meta(WorkTrait).implementations() }
local_names = () Slice<u8> { @meta(LocalTrait).implementations() }
empty_names = () Slice<u8> { @meta(EmptyTrait).implementations() }
both = () usize {
    one = apply<Own>(Own(n: 1));
    two = apply<Zebra>(Zebra(n: 2));
    one + two + apply<Own>(Own(n: 3))
}
EOF
cat > "$out/check.c" <<'EOF'
#include <string.h>
#include "generated.c"

size_t zen_zebra_run(struct zen_record_Zebra z) { return 10 * z.field_n; }

static int same(struct zen_slice_u8 list, const char *expected) {
    return list.len == strlen(expected) && !memcmp(list.bytes, expected, list.len);
}

int main(void) {
    return !(zen_both() == 24 && same(zen_work_names(), "Zebra\nAmber\nOwn\n") &&
             same(zen_local_names(), "Bare\n") && zen_empty_names().len == 0);
}
EOF

cat > "$out/standalone.z" <<'EOF'
{WorkTrait, apply, Bare} = @pkg.local.work
Bare.impl({ read = (item: Bare) usize { item.n } })
Own* = { n*: usize }
SizeTrait*<Item> = { plus: (left: Ptr<Item>, right: Ptr<Own>) usize }
Own.impl(WorkTrait, { run* = (job: Own) usize { job.n } })
Own.impl(SizeTrait, { plus* = (a: Ptr<Own>, b: Ptr<Own>) usize { a.n + b.n } })
work_names* = () Slice<u8> { @meta(WorkTrait).implementations() }
size_names* = () Slice<u8> { @meta(SizeTrait).implementations() }
both* = () usize {
    x = Own(n: 3);
    y = Own(n: 5);
    item = Bare(n: 1);
    x.plus(y) + apply<Own>(x) + item.read()
}
EOF
cat > "$out/standalone.c" <<'EOF'
#include <string.h>
#include "generated.c"

int main(void) {
    struct zen_slice_u8 work = zen_work_names(), size = zen_size_names();
    return zen_both() != 12 || work.len != 4 || size.len != 4 ||
           memcmp(work.bytes, "Own\n", 4) || memcmp(size.bytes, "Own\n", 4);
}
EOF

reject() {
    printf '%s\n' "$1" > "$out/reject.z"
    if "$compiler" --emit=c "$out/reject.z" --interfaces "$out" > "$out/bad.c" 2> "$out/error"; then
        echo "Expected rejection by $compiler for $1" >&2
        exit 1
    fi
    test ! -s "$out/bad.c"
    grep -Fq "$2" "$out/error" || { cat "$out/error" >&2; exit 1; }
}

for compiler in "$@"; do
    "$compiler" --emit=c "$out/self.z" --header "$out/self.zh" --interfaces "$out" > "$out/generated.c"
    "${CC:-cc}" -std=c11 "$out/check.c" -o "$out/check"
    "$out/check"
    "$compiler" --emit=zh "$out/standalone.z" --interfaces "$out" > "$out/published.zh"
    if grep -Eq 'Bare[.]impl|read[*]' "$out/published.zh"; then
        echo "private method leaked into the imported record's interface" >&2
        exit 1
    fi
    "$compiler" --emit=c "$out/standalone.z" --interfaces "$out" > "$out/generated.c"
    "${CC:-cc}" -std=c11 "$out/standalone.c" -o "$out/check"
    "$out/check"

    reject 'query* = () Slice<u8> { @meta(Missing).implementations() }' 'unknown trait'
    reject '{Bare} = @pkg.local.work
query* = () Slice<u8> { @meta(Bare).implementations() }' 'unknown trait'
    reject '{WorkTrait} = @pkg.local.work
query* = (WorkTrait: usize) Slice<u8> { @meta(WorkTrait).implementations() }' 'unknown trait'
    reject '{WorkTrait} = @pkg.local.work
query* = () Slice<u8> { @meta(WorkTrait).implementations(1) }' 'wrong number of arguments'
    reject '{WorkTrait} = @pkg.local.work
{WorkTrait, Another} = @pkg.local.other
query* = () Slice<u8> { @meta(WorkTrait).implementations() }' 'duplicate imported name'
    reject '{WorkTrait} = @pkg.local.work
{Bad} = @pkg.local.wrong
query* = () Slice<u8> { @meta(WorkTrait).implementations() }' 'trait signatures'
    reject '{Bare, apply} = @pkg.local.work
query* = () usize { apply<Bare>(Bare(n: 3)) }' 'required trait'
    reject '{WorkTrait} = @pkg.local.work
Bad* = { n: usize }
Bad.impl(WorkTrait, { run* = (self: Bad) bool { true } })' 'trait signatures'
    reject '{WorkTrait} = @pkg.local.work
Private = { n: usize }
Private.impl(WorkTrait, { run* = (self: Private) usize { self.n } })' 'module header'
done
