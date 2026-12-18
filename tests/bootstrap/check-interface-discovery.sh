#!/bin/sh
set -eu

seed=${1:?pass the C++ bootstrap}
zen=${2:?pass the Zen compiler}
relinked=${3:?pass the relinked Zen compiler}
bootstrap=$(dirname "$0")
fixtures=$bootstrap/modules/discovery
standard=$(cd "$bootstrap/../../std" && pwd)
scratch=$(mktemp -d build/interface-check.XXXXXX)
trap 'rm -rf -- "$scratch"' EXIT

cp "$fixtures/box.zh" "$fixtures/cycle_a.zh" "$fixtures/cycle_b.zh" "$scratch/"
ln -s cycle_a.zh "$scratch/alias_a.zh"
ln -s "$(cd "$fixtures" && pwd)/token.zh" "$scratch/token-alias.zh"
mkdir "$scratch/invalid"
cp "$fixtures/box.zh" "$scratch/invalid/box.zh"
cp "$fixtures/invalid_token.zh" "$scratch/invalid/token.zh"
mkdir "$scratch/malformed"
cp "$fixtures/box.zh" "$scratch/malformed/box.zh"
cp "$fixtures/malformed_token.zh" "$scratch/malformed/token.zh"

# TokfO and Token hash to the same key. The first export has the wrong field.
mkdir "$scratch/collision"
cp "$fixtures/box.zh" "$scratch/collision/"
printf 'TokfO* = { other*: usize }\n' > "$scratch/collision/token.zh"
cat "$fixtures/token.zh" >> "$scratch/collision/token.zh"

# Aa and BB share a hash. Only the helper called by make_boxed may be instantiated.
cat > "$scratch/collision/boxed.zh" <<'EOF'
Boxed*<T> = { item*: T }
BB = <T>(item: T) Boxed<T> { missing_item }
Aa = <T>(item: T) Boxed<T> { Boxed<T>(item: item) }
relay = <T>(item: T) Boxed<T> { Aa<T>(item) }
make_boxed* = <T>(item: T) Boxed<T> { relay<T>(item) }
EOF

# The binder shadows the module's Item record only inside AdvanceTrait.
"$seed" --emit=zh "$fixtures/receiver_api.z" -o "$scratch/receiver_api.zh"
grep -Fq 'AdvanceTrait*<Item>' "$scratch/receiver_api.zh"

reject() {
    candidate=$1
    input=$2
    diagnostic=$3
    shift 3
    status=0
    "$candidate" --emit=c "$fixtures/$input" "$@" > "$scratch/output" 2> "$scratch/error" || status=$?
    if [ "$status" -ne 1 ] || [ -s "$scratch/output" ] || ! grep -Fq -- "$diagnostic" "$scratch/error"; then
        printf 'Unexpected interface resolution for %s with %s (exit %s)\n' "$input" "$candidate" "$status" >&2
        cat "$scratch/error" >&2
        exit 1
    fi
}

reject_header() {
    for mode in zh c; do
        status=0
        "$compiler" --emit="$mode" "$scratch/paired.z" --interfaces "$scratch/header" \
            > "$scratch/output" 2> "$scratch/error" || status=$?
        test "$status" -eq 1
        test ! -s "$scratch/output"
        grep -Fq "$1" "$scratch/error"
    done
}

mkdir "$scratch/header"
cp "$fixtures/token.zh" "$fixtures/boxed.zh" "$fixtures/box.zh" "$fixtures/generic_receiver.zh" "$scratch/header/"
cat > "$scratch/header/measures.zh" <<'EOF'
Left*<T> = { item*: T }
Right*<T> = { item*: T }
measure* = <T>(v: Ptr<Left<T>>) usize { 1 }
measure* = <T>(v: Ptr<Right<T>>) usize { 2 }
EOF
ln -s token.zh "$scratch/header/alternate.zh"
printf '{Token} = @pkg.local.alternate\nread* = (x: Token) usize { x.code }\n' > "$scratch/alternate.z"
echo 'WorkTrait*<T> = { run: (s: T) usize }' > "$scratch/header/work.zh"
printf '{Token} = @pkg.local.token\nGood* = { item*: Token }\n' > "$scratch/header/good.zh"
printf '{Box} = @pkg.local.box\nBad* = { item*: Token }\n' > "$scratch/header/bad.zh"
printf '{Good} = @pkg.local.good\nread* = (a: Good) usize { a.item.code }\n' > "$scratch/visible.z"
printf '{Bad} = @pkg.local.bad\n{Good} = @pkg.local.good\nread* = (a: Bad, b: Good) usize { a.item.code + b.item.code }\n' > "$scratch/missing.z"

# A completed dependency can be reused by another branch. Its names remain
# private to the selecting modules until the caller imports them too.
printf '{Token} = @pkg.local.token\nLeft* = { item*: Token }\n' > "$scratch/header/left.zh"
printf '{Token} = @pkg.local.token\nRight* = { item*: Token }\n' > "$scratch/header/right.zh"
printf '{Left} = @pkg.local.left\n{Right} = @pkg.local.right\n' > "$scratch/diamond.z"
cp "$scratch/diamond.z" "$scratch/transitive.z"
echo 'read* = (l: Left, r: Right) usize { l.item.code + r.item.code }' >> "$scratch/diamond.z"
echo 'read* = (x: Token) usize { x.code }' >> "$scratch/transitive.z"
printf 'Self* = { n*: usize }\n' > "$scratch/self.zh"
printf '{Self} = @pkg.local.self_alias\n' > "$scratch/self.z"
ln -s self.zh "$scratch/self_alias.zh"
# Sections have a fixed order. Preserve declaration order within each one.
cat > "$scratch/mixed.z" <<'EOF'
{Token} = @pkg.local.token
late* = (x: Token) usize { x.code }
Zed* = { n*: usize, read* = (x: Zed) usize { x.n } }
Hidden = { x: usize }
Kind* = | Yes | No
Alpha* = { k*: Kind }
early* = (x: Alpha) Alpha { x }
EOF
cat > "$scratch/mixed.expected" <<'EOF'
{Token} = @pkg.local.token

Zed* = { n*: usize }

Alpha* = { k*: Kind }

Kind* = | Yes | No

late*: (x: Token) usize
early*: (x: Alpha) Alpha

Zed.impl({ read*: (x: Zed) usize })
EOF
cp "$scratch/mixed.z" "$scratch/leak.z"
echo 'leak* = (x: Hidden) Hidden { x }' >> "$scratch/leak.z"

for compiler in "$seed" "$zen" "$relinked"; do
    "$compiler" --emit=c "$scratch/diamond.z" --interfaces "$scratch/header" > "$scratch/diamond.c"
    if "$compiler" --emit=c "$scratch/transitive.z" --interfaces "$scratch/header" > "$scratch/output" 2> "$scratch/error"; then
        echo "Transitive name leaked into the caller with $compiler" >&2
        exit 1
    fi
    test ! -s "$scratch/output"
    grep -Fq 'transitive.z:' "$scratch/error"
    # An authored header must not silently drop data exported by its source.
    echo 'read*: () usize' > "$scratch/paired.zh"
    for declaration in 'X* = { n*: usize }' 'X* = | A | B' 'X* = { | a: usize = 1 }'; do
        printf 'read = () usize { 1 }\n%s\n' "$declaration" > "$scratch/paired.z"
        reject_header 'header'
    done
    # A selection in the header is already in scope for the implementation.
    printf '{Token} = @pkg.local.token\nread*: (x: Token) usize\n' > "$scratch/paired.zh"
    printf '{Token} = @pkg.local.token\nread = (x: Token) usize { x.code }\n' > "$scratch/paired.z"
    reject_header 'duplicate imported name'
    # Block and DynVec share capacity and release. Dispatch uses the record
    # declaration even when the allocator type is the same for both.
    ZEN_STD="$standard" "$compiler" --emit=c "$bootstrap/mem_client.z" --interfaces "$standard" > "$scratch/mem_client.c"
    # The factory result must bring its methods into scope without another
    # declaration spelling out Block<SystemAllocator>.
    cat > "$scratch/factory.z" <<'EOF'
{Layout, allocate_block, SystemAllocator, system_allocator} = @pkg.std.mem
dispose* = () () {
    allocate_block<SystemAllocator>(system_allocator(), Layout(size: 8, align: 8)) ? .Some(block) => block.release()
    ()
}
EOF
    ZEN_STD="$standard" "$compiler" --emit=c "$scratch/factory.z" --interfaces "$standard" > "$scratch/factory.c"
    echo 'read = () usize { 1 }' > "$scratch/paired.z"
    printf '{measure} = @pkg.local.measures\nread*: () usize\n' > "$scratch/paired.zh"
    reject_header 'duplicate imported name'
    cp "$scratch/header/measures.zh" "$scratch/paired.zh"
    echo 'read*: () usize' >> "$scratch/paired.zh"
    "$compiler" --emit=zh "$scratch/paired.z" --interfaces "$scratch/header" > "$scratch/checked.zh"
    cmp "$scratch/paired.zh" "$scratch/checked.zh"
    # Changing the binder or borrow does not create a distinct receiver.
    for receiver in 'Left<U>' 'MutPtr<Left<U>>' 'Right<U>' 'U'; do
        cp "$scratch/checked.zh" "$scratch/paired.zh"
        echo "measure* = <U>(v: $receiver) usize { 3 }" >> "$scratch/paired.zh"
        reject_header 'duplicate function'
    done
    # Aa and BB collide. A module path is not itself a selected name.
    printf 'Aa* = { n*: usize }\nBB* = { n*: usize }\n' > "$scratch/Aa.zh"
    printf '{BB} = @pkg.local.Aa\nread*: (x: BB) usize\n' > "$scratch/paired.zh"
    printf '{Aa} = @pkg.local.Aa\nread = (x: BB) usize { x.n }\n' > "$scratch/paired.z"
    "$compiler" --emit=zh "$scratch/paired.z" --interfaces "$scratch" > "$scratch/checked.zh"
    cmp "$scratch/paired.zh" "$scratch/checked.zh"
    # A consumer sees only header imports, even inside a generic declaration.
    printf '{Token} = @pkg.local.token\nread = () usize { 1 }\n' > "$scratch/paired.z"
    for declaration in 'X* = { n*: Token }' 'X* = | A(Token) | B' 'X*<T> = { n*: Token, t*: T }'; do
        printf 'read*: () usize\n%s\n' "$declaration" > "$scratch/paired.zh"
        reject_header 'paired.zh:'
    done
    # A receiver binder and a value parameter do not depend on the imported Token.
    printf 'read*: () usize\nXTrait*<Token> = { n: (self: Token) usize }\nYTrait*<T> = { f: (s: T, Token: usize) usize }\n' > "$scratch/paired.zh"
    "$compiler" --emit=zh "$scratch/paired.z" --interfaces "$scratch/header" > "$scratch/checked.zh"
    cmp "$scratch/paired.zh" "$scratch/checked.zh"
    printf '{Boxed} = @pkg.local.boxed\nread = (x: Boxed<N>) usize { 1 }\n' > "$scratch/paired.z"
    printf 'N* = { n*: usize }\nread*: (x: Boxed<N>) usize\n' > "$scratch/paired.zh"
    reject_header 'paired.zh:'
    printf '{Token} = @pkg.local.token\nread = (x: Ptr<Token>) usize { 1 }\n' > "$scratch/paired.z"
    echo 'read*: (x: Ptr<Token>) usize' > "$scratch/paired.zh"
    reject_header 'paired.zh:'
    printf '{WorkTrait} = @pkg.local.work\nX.impl(WorkTrait, { run = (s: X) usize { s.n } })\n' > "$scratch/paired.z"
    printf 'X* = { n*: usize }\nX.impl(WorkTrait, { run*: (s: X) usize })\n' > "$scratch/paired.zh"
    reject_header 'paired.zh:'
    "$compiler" --emit=c "$fixtures/receiver_api.z" > "$scratch/api.c"
    "$compiler" --emit=c "$fixtures/use_receiver.z" --interfaces "$scratch" > "$scratch/receiver.c"
    "$compiler" --emit=c "$fixtures/use_generic_receiver.z" --interfaces "$fixtures" > "$scratch/generic.c"
    for binder in '' '<T, U>' '<T: WorkTrait>' '<usize>'; do
        echo "AdvanceTrait*$binder = { run: (s: T) usize }" > "$scratch/invalid/receiver_api.zh"
        reject "$compiler" invalid_receiver.z 'expected one unbounded receiver type parameter' --interfaces "$scratch/invalid"
    done
    for receiver in '' 's: usize' 's: Res<T>' 'other: usize, s: T' 's: T, out: MutPtr<T>'; do
        echo "AdvanceTrait*<T> = { run: ($receiver) T }" > "$scratch/invalid/receiver_api.zh"
        reject "$compiler" invalid_receiver.z 'unsupported type in trait method signature' --interfaces "$scratch/invalid"
    done

    "$compiler" --emit=c "$fixtures/client.z" --interfaces "$fixtures/" > "$scratch/client.c"
    "$compiler" --emit=c "$fixtures/client.z" --interfaces "$fixtures/" -o "$scratch/client-file.c" > "$scratch/stdout"
    cmp "$scratch/client.c" "$scratch/client-file.c"
    test ! -s "$scratch/stdout"
    "$compiler" --emit=c "$fixtures/client.z" --interfaces "$scratch/collision" > "$scratch/collision.c"
    for source in "$scratch/client.c" "$scratch/collision.c"; do
        "${CC:-cc}" -std=c11 -Wall -Wextra -Werror "$source" "$scratch/api.c" "$scratch/receiver.c" \
            "$scratch/generic.c" "$fixtures/check.c" -o "$scratch/check"
        "$scratch/check"
    done
    reject "$compiler" client.z "$scratch/token.zh" --interfaces "$scratch"
    reject "$compiler" missing_close.z '41-41: invalid Zen syntax'
    reject "$compiler" qualified.z 'invalid Zen syntax' --interfaces "$scratch"
    reject "$compiler" cycle.z "$scratch/cycle_b.zh:22-29: cyclic interface import" --interfaces "$scratch"
    reject "$compiler" client.z "$scratch/invalid/token.zh:18-25:" --interfaces "$scratch/invalid"
    reject "$compiler" client.z "$scratch/malformed/token.zh:26-27: invalid Zen syntax" --interfaces "$scratch/malformed"
    reject "$compiler" client.z "$scratch/invalid/token.zh:18-25:" \
        --interfaces "$scratch/invalid" -o "$scratch/client-file.c"
    cmp "$scratch/client.c" "$scratch/client-file.c"
    reject "$compiler" client.z 'output would overwrite the source' \
        --interfaces "$fixtures/" -o "$scratch/token-alias.zh"
    test -L "$scratch/token-alias.zh"

    [ "$compiler" != "$seed" ] || continue
    "$compiler" --emit=zh "$scratch/mixed.z" --interfaces "$fixtures" > "$scratch/checked.zh"
    cmp "$scratch/mixed.expected" "$scratch/checked.zh"
    if "$compiler" --emit=zh "$scratch/leak.z" --interfaces "$fixtures" > "$scratch/output" 2> "$scratch/error"; then
        echo "Private type leaked into the header with $compiler" >&2
        exit 1
    fi
    test ! -s "$scratch/output"
    grep -Fq 'public interface uses a type that is not exported' "$scratch/error"

    batch=$(mktemp -d "$scratch/batch.XXXXXX")
    # Both modules export Token with different layouts. Importing an unrelated
    # Marker first used to silently change the offset of Box.token.code.
    cp "$fixtures/token.zh" "$batch/token.zh"
    printf 'Token* = { pad*: usize, code*: usize }\nMarker* = { y*: usize }\nTokfO* = { n*: usize }\n' > "$batch/other.zh"
    printf '{Box} = @pkg.local.box\nread* = (x: Box) usize { x.token.code }\n' > "$batch/plain.z"
    printf '{Marker} = @pkg.local.other\n' > "$batch/prefixed.z"
    cat "$batch/plain.z" >> "$batch/prefixed.z"
    printf '{Token} = @pkg.local.token\n{Token} = @pkg.local.other\nBox* = { token*: Token }\n' > "$batch/box.zh"
    duplicate="$batch/box.zh:1-6: duplicate imported name"
    reject "$compiler" client.z "$duplicate" --interfaces "$batch"
    for first in plain prefixed; do
        if [ "$first" = plain ]; then second=prefixed; else second=plain; fi
        if "$compiler" --batch-with-headers --jobs=2 --emit=ir --interfaces "$batch" -- \
            "$batch/$first.z" "$batch/one.ir" - "$batch/$second.z" "$batch/two.ir" - 2> "$batch/error"; then
            exit 1
        fi
        grep -Fq "$duplicate" "$batch/error"
        test ! -e "$batch/one.ir"
        test ! -e "$batch/two.ir"
    done
    printf '{Token} = @pkg.local.other\n{Marker} = @pkg.local.other\nBox* = { token*: Token }\n' > "$batch/box.zh"
    reject "$compiler" client.z "$batch/box.zh:27-54: module was already imported" --interfaces "$batch"
    printf '{Bogus, Token} = @pkg.local.token\nBox* = { token*: Token }\n' > "$batch/box.zh"
    reject "$compiler" client.z "$batch/box.zh:1-6: interface has no exported declaration" --interfaces "$batch"

    # Token and TokfO hash alike. A symlink and a reordered catalog must
    # still resolve the selected Token from alias, ignoring other.Token.
    ln -s token.zh "$batch/alias.zh"
    printf '{Token} = @pkg.local.alias\n{TokfO} = @pkg.local.other\nBox* = { token*: Token, spare*: TokfO }\n' > "$batch/box.zh"
    "$compiler" --batch-with-headers --jobs=2 --emit=ir --interfaces "$batch" -- \
        "$batch/plain.z" "$batch/plain.ir" - "$batch/prefixed.z" "$batch/prefixed.ir" - 2> "$batch/stats"
    for input in plain prefixed; do
        "$compiler" --emit=ir "$batch/$input.z" --interfaces "$batch" > "$batch/expected.ir"
        grep -Fq 'record Token {0 code: usize}' "$batch/expected.ir"
        cmp "$batch/expected.ir" "$batch/$input.ir"
    done

    # Only good.zh selects Token. Sharing the index must not grant it to bad.zh.
    if "$compiler" --batch-with-headers --jobs=2 --emit=c --interfaces "$scratch/header" -- \
        "$scratch/visible.z" "$batch/visible.c" - "$scratch/missing.z" "$batch/missing.c" - 2> "$batch/error"; then
        exit 1
    fi
    grep -Fq "$scratch/header/bad.zh:39-44: expected a scalar or record field type" "$batch/error"
    test ! -e "$batch/visible.c"
    # Paired jobs share parsed bytes but must check cycles against their own
    # active path, even when an alias already has a cached snapshot.
    for input in "$scratch/self.z" "$fixtures/cycle.z"; do
        if "$compiler" --batch-with-headers --emit=c --interfaces "$scratch" -- \
            "$input" "$batch/rejected.c" - 2> "$batch/error"; then
            exit 1
        fi
        grep -Eq 'cannot import itself|cyclic interface import' "$batch/error"
        test ! -e "$batch/rejected.c"
    done
    # The second caller reaches the same generic bodies after token and box.
    # An alias shares token's file snapshot but needs its own module name.
    printf '{Box} = @pkg.local.box\n' > "$batch/prefix.z"
    cat "$fixtures/use_generic_receiver.z" >> "$batch/prefix.z"
    "$compiler" --emit=c --interfaces "$fixtures" "$batch/prefix.z" > "$batch/expected.c"
    "$compiler" --batch-with-headers --jobs=3 --emit=c --interfaces "$scratch/header" -- \
        "$fixtures/use_generic_receiver.z" "$batch/generic.c" - "$batch/prefix.z" "$batch/prefix.c" - \
        "$fixtures/client.z" "$batch/client.c" - "$scratch/alternate.z" "$batch/alternate.c" - 2> "$batch/stats"
    grep -Fxq 'interfaces: 4 parsed, 4 reused' "$batch/stats"
    grep -Fxq 'interface ASTs: 4 built, 3 reused' "$batch/stats"
    cmp "$scratch/generic.c" "$batch/generic.c"
    cmp "$batch/expected.c" "$batch/prefix.c"
    cmp "$scratch/client.c" "$batch/client.c"

    # The template's local binding must have the same spelling when the
    # shared arena and the caller see its header at different byte offsets.
    for mode in c js ir backend-ir mac-arm64 mac-object zh; do
        "$compiler" --emit="$mode" --interfaces "$fixtures" "$batch/prefix.z" > "$batch/expected"
        "$compiler" --batch --emit="$mode" --interfaces "$fixtures" -- \
            "$fixtures/use_generic_receiver.z" "$batch/first.$mode" "$batch/prefix.z" "$batch/second.$mode" 2> "$batch/stats"
        grep -Fxq 'interface ASTs: 3 built, 1 reused' "$batch/stats"
        cmp "$batch/expected" "$batch/second.$mode"
    done

    # A template error must retain its header-relative span and roll back the whole batch.
    if "$compiler" --batch-with-headers --jobs=2 --emit=c --interfaces "$fixtures" -- \
        "$batch/prefix.z" "$batch/good.c" - "$fixtures/use_box.z" "$batch/bad.c" - 2> "$batch/error"; then
        exit 1
    fi
    grep -Fq "$fixtures/boxed.zh:64-76: unknown name" "$batch/error"
    test ! -e "$batch/good.c"
    test ! -e "$batch/bad.c"

    "$compiler" --batch --emit=c --interfaces "$fixtures" -- \
        "$fixtures/client.z" "$batch/a.c" "$fixtures/client.z" "$batch/b.c" 2> "$batch/stats"
    grep -Fxq 'interfaces: 3 parsed, 3 reused' "$batch/stats"
    cmp "$scratch/client.c" "$batch/a.c"
    cmp "$batch/a.c" "$batch/b.c"
    if "$compiler" --batch --interfaces "$fixtures" -- \
        "$fixtures/client.z" "$batch/ok.c" "$fixtures/use_box.z" "$batch/fail.c" 2> "$batch/error"; then
        exit 1
    fi
    grep -Fq "$fixtures/boxed.zh:64-76: unknown name" "$batch/error"
    test ! -e "$batch/fail.c"
    cmp "$scratch/client.c" "$batch/ok.c"
    if "$compiler" --batch --emit=ir -- "$fixtures/client.z" "$batch/a.c" 2> "$batch/error"; then
        exit 1
    fi
    grep -Fq 'batch output already exists' "$batch/error"
    cmp "$scratch/client.c" "$batch/a.c"
    reject "$compiler" client.z 'expected a .zh interface path' --header "$scratch/.zh"
    reject "$compiler" client.z 'usage:' --interfaces "$fixtures" --interfaces "$fixtures"
    reject "$compiler" client.z 'usage:' -o
    # Keep both ends of a function alive across multiple reads and vector growth.
    printf 'sample* = () u8 { %8200s42 }\n' '' > "$scratch/large.z"
    "$compiler" --emit=ir "$scratch/large.z" --emit=c > "$scratch/large.c"
    printf 'sample* = () u8 { 42 }\n' | "$compiler" --emit=c > "$scratch/small.c"
    printf 'sample* = () u8 { 42 }\n' | "$compiler" > "$scratch/default.c"
    cmp "$scratch/small.c" "$scratch/default.c"
    cmp "$scratch/small.c" "$scratch/large.c"
    reject "$compiler" use_box.z "$fixtures/boxed.zh:64-76: unknown name" --interfaces "$fixtures"
    "$compiler" --emit=ir "$fixtures/use_box.z" --interfaces "$scratch/collision" > "$scratch/template.ir"
    grep -Eq '^fn f[0-9]+ Aa\(' "$scratch/template.ir"
    grep -Eq '^fn f[0-9]+ relay\(' "$scratch/template.ir"
    "$compiler" --header "$fixtures/client.zh" --interfaces "$fixtures" \
        < "$fixtures/client.z" > "$scratch/explicit.c"
    cmp "$scratch/client.c" "$scratch/explicit.c"
done
