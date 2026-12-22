#!/bin/sh
set -eu

compiler=${1:?pass a Zen compiler}
arity='26-28: wrong number of arguments'
if [ "${2:-}" = stage0 ]; then
    arity='18-28: argument count does not match the function signature'
fi
out=$(mktemp -d)
trap 'rm -rf -- "$out"' EXIT
source_file="$out/answer.z"
adjacent="$out/answer.zh"
explicit="$out/declared.zh"
generated="$out/generated/answer.zh"
mkdir "$out/generated"

reject() {
    destination=$1
    message=$2
    path=$3
    shift 3
    cp "$destination" "$out/before"
    status=0
    "$compiler" --emit=zh "$source_file" "$@" -o "$destination" >"$out/stdout" 2>"$out/stderr" || status=$?
    if [ "$status" != 1 ] || [ -s "$out/stdout" ] ||
       ! grep -Fq "$message" "$out/stderr" || ! grep -Fq "$path" "$out/stderr"; then
        echo "Expected exit 1 and '$message' for $path, got exit $status" >&2
        cat "$out/stdout" "$out/stderr" >&2
        exit 1
    fi
    cmp "$out/before" "$destination"
}

# The first output becomes an input on the next invocation.
cat >"$source_file" <<'ZEN'
answer* = () u8 { identity(42) }
identity = (value: u8) u8 { value }
ZEN
printf 'answer*: () u8\n' >"$out/expected"
"$compiler" --emit=zh "$source_file" -o "$adjacent"
cmp "$out/expected" "$adjacent"
reject "$adjacent" 'output would overwrite the automatically discovered header' "$adjacent"
ln "$adjacent" "$out/alias.zh"
reject "$out/alias.zh" 'output would overwrite the automatically discovered header' "$out/alias.zh"
reject "$out/alias.zh" 'output would overwrite the explicit header' "$out/alias.zh" --header "$adjacent"
cp "$adjacent" "$explicit"
reject "$explicit" 'output would overwrite the explicit header' "$explicit" --header "$explicit"
reject "$source_file" 'output would overwrite the source' "$source_file"

for pass in 1 2; do
    "$compiler" --emit=zh "$source_file" -o "$generated"
    cmp "$out/expected" "$generated"
    "$compiler" --emit=zh "$source_file" --header "$explicit" -o "$generated"
    cmp "$out/expected" "$generated"
done

# Use distinct prior bytes so an early publication cannot pass the comparison.
printf 'previous*: () u8\n' >"$generated"
cp "$(dirname "$0")/reject_forward_arity.z" "$source_file"
reject "$generated" "$arity" "$source_file"
reject "$generated" "$arity" "$source_file" --header "$explicit"
