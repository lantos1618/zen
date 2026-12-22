#!/bin/sh
set -eu

compiler=${1:?pass a self-hosted Zen compiler}
interfaces=${2:?pass the compiler interfaces directory}
shift 2
fixtures=$(dirname "$0")/modules
out=$(mktemp -d build/zen-interfaces.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

# Exercise the same compiler inventory as the fixed-point build. Authored
# interfaces must survive intact, and generated ones must be reproducible.
for source do
    module=${source##*/}
    "$compiler" ${ZEN_HOST_OS:+--target-os="$ZEN_HOST_OS"} --emit=zh --interfaces "$interfaces" "$source" -o "$out/${module%.z}.zh"
    cmp "$interfaces/${module%.z}.zh" "$out/${module%.z}.zh"
done

# Use the new interface from a separately compiled caller.
"$compiler" --batch --emit=zh -- "$fixtures/spans.z" "$out/spans.zh" "$fixtures/low_nibble.z" "$out/low_nibble.zh"
cmp "$fixtures/low_nibble.zh" "$out/low_nibble.zh"
cmp "$fixtures/spans.expected.zh" "$out/spans.zh"
"$compiler" --emit=c "$fixtures/spans.z" -o "$out/spans.c"
"$compiler" --emit=c "$fixtures/span_caller.z" --interfaces "$out" -o "$out/caller.c"
"${CC:-cc}" -std=c11 "$fixtures/../check-package-link.c" "$out/spans.c" "$out/caller.c" -o "$out/caller"
"$out/caller"

# The receiver binder may shadow a private record. The record and private
# function must stay out of the published interface.
cat > "$out/shadow.z" <<'ZEN'
Hidden = { value: usize }
IdentityTrait*<Hidden> = { copy: (item: Hidden) Hidden }
helper = (item: Hidden) usize { item.value }
ZEN
"$compiler" --emit=zh "$out/shadow.z" > "$out/shadow.actual"
printf 'IdentityTrait*<Hidden> = {\n    copy: (item: Hidden) Hidden\n}\n\n' > "$out/shadow.expected"
cmp "$out/shadow.expected" "$out/shadow.actual"

reject() {
    if "$compiler" --emit=zh "$1" -o "$out/spans.zh" 2> "$out/error"; then
        echo "Unexpected interface success for $1" >&2
        exit 1
    fi
    grep -Fq "$2" "$out/error"
    cmp "$fixtures/spans.expected.zh" "$out/spans.zh"
}
reject "$fixtures/reject_private_interface.z" 'public interface uses a type that is not exported'
echo 'bad* = () usize { missing }' > "$out/invalid.z"
reject "$out/invalid.z" 'unknown'

# Importers can precede their dependencies. Compare both outputs against
# standalone emission, including the original spelling of authored headers.
mkdir "$out/paired"
paired() {
    "$compiler" --batch-with-headers --jobs=3 --emit=c --interfaces "$out/paired" -- "$@"
}
paired "$fixtures/span_caller.z" "$out/paired/caller.c" - \
    "$fixtures/spans.z" "$out/paired/spans.c" "$out/paired/spans.zh" \
    "$fixtures/low_nibble.z" "$out/paired/low.c" "$out/paired/low_nibble.zh"
for file in caller.c spans.c spans.zh low_nibble.zh; do cmp "$out/$file" "$out/paired/$file"; done

# A private body error must also stop publication of an earlier valid module.
echo 'bad = () usize { missing }' > "$out/bad.z"
reject_batch() {
    expected=$1
    shift
    if paired "$fixtures/spans.z" "$out/ok.c" "$out/ok.zh" "$@" 2> "$out/error"; then
        echo "Unexpected paired batch success for $1" >&2
        exit 1
    fi
    grep -Fq "$expected" "$out/error"
    for file in ok.c ok.zh bad.c bad.zh; do test ! -e "$out/$file"; done
    test -z "$(find "$out" -name '.zen-output.*' -print)"
}
reject_batch 'unknown' "$out/bad.z" "$out/bad.c" "$out/bad.zh"
# The larger module runs first, but the first error still follows argv order.
echo 'larger = () usize { another_missing_function() }' > "$out/larger.z"
reject_batch "$out/bad.z:" "$out/bad.z" "$out/bad.c" - "$out/larger.z" "$out/larger.c" -
test ! -e "$out/larger.c"
echo 'broken =' > "$out/bad.z"
reject_batch 'invalid Zen syntax' "$out/bad.z" "$out/bad.c" "$out/bad.zh"
reject_batch 'public interface uses a type that is not exported' "$fixtures/reject_private_interface.z" "$out/bad.c" "$out/bad.zh"
reject_batch 'could not publish' "$fixtures/spans.z" "$out/bad.c" "$out/./bad.c"
reject_batch 'already exists' "$fixtures/spans.z" "$out/bad.c" "$out/spans.zh"
echo 'read*: () usize' > "$out/stale.zh"
printf 'read = () usize { 1 }\nX* = { n*: usize }\n' > "$out/stale.z"
reject_batch 'exported declaration is missing from the module header' "$out/stale.z" "$out/bad.c" "$out/bad.zh"
cmp "$fixtures/spans.expected.zh" "$out/spans.zh"
