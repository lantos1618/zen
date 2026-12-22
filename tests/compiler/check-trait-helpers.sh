#!/bin/sh
set -eu
out=$(mktemp -d "${TMPDIR:-/tmp}/zen-trait-helpers.XXXXXXXX")
trap 'rm -rf -- "$out"' EXIT

cat > "$out/metric.zh" <<'ZEN'
MetricTrait*<T> = { measure: (item: T) usize }
scale* = <T: MetricTrait>(item: T, factor: usize) usize { item.measure() * factor }
twice* = <T: MetricTrait>(item: T) usize { scale<T>(item, 2) }
triple* = <T: MetricTrait>(item: T) usize { item.scale(3) }
Envelope*<T: MetricTrait> = { value*: T }
wrap* = <T: MetricTrait>(item: T) Envelope<T> { Envelope<T>(value: item) }
ZEN

# The imported helper forwards T inside its own module. A concrete method wins.
cat > "$out/client.z" <<'ZEN'
{MetricTrait, twice, triple, Envelope, wrap} = @pkg.local.metric
Length* = { n*: usize }
Length.impl(MetricTrait, { measure* = (self: Length) usize { self.n } })
Fixed* = { n*: usize, twice* = (self: Fixed) usize { 40 } }
Fixed.impl(MetricTrait, { measure* = (self: Fixed) usize { self.n } })
probe* = () usize { Length(n: 1).twice() + Fixed(n: 5).twice() }
// Fixed implements the same trait but only Envelope<Length> is needed.
wrapped = (item: Length) Envelope<Length> { item.wrap() }
nested* = () usize { wrapped(Length(n: 14)).value.triple() }
ZEN
cat > "$out/check.c" <<'C'
#include "generated.c"
int main(void) { return zen_probe() != 42 || zen_nested() != 42; }
C

sed 's/MetricTrait, twice/MetricTrait/' "$out/client.z" > "$out/hidden.z"
cat > "$out/unbound.z" <<'ZEN'
{MetricTrait, twice} = @pkg.local.metric
Bare* = { n*: usize, measure* = (self: Bare) usize { self.n } }
probe* = () usize { Bare(n: 4).twice() }
ZEN

reject() {
    if "$compiler" --emit=c "$out/$1.z" --interfaces "$out" > "$out/generated.c" 2> "$out/error"; then
        echo "expected $compiler to reject $1.z" >&2
        exit 1
    fi
    test ! -s "$out/generated.c"
    grep -Eq "$2" "$out/error" || { cat "$out/error" >&2; exit 1; }
}

for compiler in "$@"; do
    "$compiler" --emit=c "$out/client.z" --interfaces "$out" > "$out/generated.c"
    "${CC:-cc}" -std=c11 "$out/check.c" -o "$out/check"
    "$out/check"
    reject hidden 'unknown method'
    reject unbound 'required trait'
done
