# Explain why a second header extraction fails

Running `--emit=zh t.z -o t.zh` twice gave me exit codes 0 and 1. On the second run [select_header](../../../src/compiler/file_driver.z#L76) discovers the first output as an input. [parse_source](../../../src/compiler/file_driver.z#L46) then correctly refuses to overwrite it. The message calls it “the source” and leaves the discovery step unexplained. A separate destination worked repeatedly.

Independent AI review using the [profile](../reviewers/tsoding.md). I reviewed local snapshot `e1c0564475a3` over `aaf51b3`, including unpublished changes to signature ownership and shared emission. Probes used the existing Apple silicon compiler.

**Mean 7.8/10** across six areas (47/60). **Confirmed correctness failures** — none in these probes. The refusal protects an input.

| Area | /10 | Evidence and remaining gap |
| --- | ---: | --- |
| Signatures and ownership | 8 | [Collection](../../../src/compiler/signatures.z#L164) has one owner. [Compilation](../../../src/compiler/compiler.z#L102) keeps nine buffers alive through emission, but their positional byte slices permit accidental swaps. |
| Lowering and IR | 8 | [Call checking](../../../src/compiler/sema_expr.z#L467) resolves typed arguments. [Lowering](../../../src/compiler/lower.z#L233) marks both nested calls temporary, yet [only the first is captured](../../../src/compiler/lower.z#L66). [IrCallPlan](../../../src/compiler/ir.z#L152) leaves that distinction implicit. |
| Emitters | 8 | [C](../../../src/compiler/emit_c.z#L905) saves `identity(41)` before passing `identity(42)` inline. [JS](../../../src/compiler/emit_js.z#L518) nests both calls, relying implicitly on JavaScript’s argument order. C printed `42` and Node printed `42n`. |
| Build and bootstrap | 7 | [Mac setup](../../../dev/README.md#L153) uses curl, shasum and tar for Tree-sitter, Clang for its runtime and Make with [C++17](../../../Makefile#L75) for stage zero. [Native seed rebuilds](../../../dev/zen-native#L52) can reuse host objects after `CC` changes unless forced with `--rebuild-host`. |
| Diagnostics and recovery | 7 | [Arity checking](../../../src/compiler/sema_expr.z#L453) pinpoints `()`. Reusing the adjacent output masks that diagnostic before checking starts. |
| Tests and reproducibility | 9 | [Order assertions](../../../tests/compiler/check-zen-ir.js#L82) and [failed-header preservation](../../../tests/compiler/check-zen-interfaces.sh#L39) cover both behaviors separately. The latter omits adjacent regeneration. |

Keep [shared body validation](../../../src/compiler/emission.zh#L37) before [header publication](../../../src/compiler/emit_header.z#L367). I inspected WAT only and skipped native bootstrapping and other targets.

## Reproduce from the repository root

```sh
z=build/mac-arm64/zen
d=$(mktemp -d)
cat >"$d/t.z" <<'EOF'
answer* = () u8 { right(identity(41), identity(42)) }
right = (a: u8, b: u8) u8 { b }
identity = (value: u8) u8 { value }
EOF
for mode in ir c js zh; do "$z" -O0 --emit="$mode" "$d/t.z" -o "$d/out.$mode"; done
cp "$d/out.js" "$d/out.mjs"
(cd "$d" && node --input-type=module -e 'import {answer} from "./out.mjs"; console.log(answer())')
sed 's/(42)/()/' "$d/t.z" >"$d/bad.z"
for mode in js zh; do "$z" -O0 --emit="$mode" "$d/bad.z" -o "$d/out.$mode"; done
for n in 1 2; do "$z" --emit=zh "$d/t.z" -o "$d/t.zh"; done
```

As predicted, valid emissions exited 0 silently. Removing `42` gave JS and header emission exit 1, empty stdout and stderr ending in `46-48: wrong number of arguments`. Both previous outputs survived byte-for-byte.

**Smallest next change** — document the adjacent-header rule beside the CLI example. Test the final loop for refusal and unchanged bytes, then require two successful extractions to `out.zh`.
