#!/bin/sh
set -eu
zen=${1:?pass a Zen compiler}
shift
out=$(mktemp -d build/ir-boundary.XXXXXX)
trap 'rm -rf -- "$out"' EXIT

# Backends and the optimizer must build without the semantic body or lowering
# interfaces. Compile a client in the same environment to check the public API.
mkdir "$out/interfaces"
for header in build/compiler-interfaces/*.zh; do
    case ${header##*/} in
        sema_checked_body.zh|sema.zh|sema_expr.zh|lower_control.zh|lower.zh|sema_ownership.zh) continue ;;
    esac
    cp "$header" "$out/interfaces/"
done
modules="$*"
set -- tests/bootstrap/compiler-builder.z "$out/client.ir"
for module in $modules; do
    set -- "$@" "src/compiler/$module.z" "$out/$module.ir"
done
"$zen" --batch --emit=ir --interfaces "$out/interfaces" -- "$@"
