# A failed write points at the source and can leave partial temporary files

**AI review by Codex** using the [reliability profile](../reviewers/dave-plummer.md). I reviewed unpublished Zen source snapshot `e1c0564475a3` over `aaf51b3`, including signature collection, shared emission and output handling. Probes used the existing `build/mac-arm64/zen` on macOS.

**Confirmed failure.** A file size limit stopped a valid compile. With the default signal disposition, the child died from `SIGXFSZ` (Python return code −25), printed nothing and left a 64-byte `.zen-output.*` file. A paired build also left its 16-byte temporary header. Retrying succeeded but left both files. With the signal ignored, both builds exited 1 and cleaned up, reporting `a.z:0-0: output write failed`. The user cannot tell whether the header or the implementation failed. I saw no corrupt final output.

| Area | Score | Evidence and remaining gap |
| --- | ---: | --- |
| Signatures and ownership | 8/10 | [load_signatures](../../../src/compiler/signatures.z#L164) rejects partial state. [CompilerEnv.compile](../../../src/compiler/compiler.z#L101) keeps nine buffers alive through emission. A new buffer needs matching edits to take, borrow and release it. |
| Lowering and IR | 8/10 | [verify_call_arguments](../../../src/compiler/lower.z#L49) checks types and order. I saw the first write captured in [the guarded call](../../../tests/compiler/zen_ir_ordered_calls.z#L7). [C](../../../src/compiler/emit_c.z#L883) traverses the plan twice, so preparation and use must stay aligned. |
| Emitters | 8/10 | [CheckedHeader](../../../src/compiler/emit_header.z#L361) shares [cancellation](../../../src/compiler/emission.zh#L65). [Artifact.flush](../../../src/compiler/artifact.z#L13) releases bytes even on failure but loses the write cause. |
| Build and bootstrap | 8/10 | [Self-build](../../../Makefile#L103) compares generated C. [Object restore](../../../src/compiler/object_cache.z#L92) checks payload integrity, but a damaged entry looks like an ordinary miss. |
| Diagnostics and recovery | 6/10 | [Batch staging](../../../src/compiler/batch_driver.z#L70) drops the failed destination. [Reporting](../../../src/compiler/driver.c#L389) defaults to the input. A genuine unknown name correctly identified bytes 19–26. |
| Tests and reproducibility | 8/10 | [Paired rollback tests](../../../tests/compiler/check-zen-interfaces.sh#L62) cover collisions. I reproduced rollback and successful retry. They miss failures during writes. |

**Unweighted mean across six areas** is 46/6 = **7.7/10**. I did not rebuild, measure performance or test WGSL.

## Regression test and ranked fixes

In a disposable directory write `five* = () usize { 5 }` to `a.z` and seed `a.c` with `lastgood`. Run `zen --emit=c a.z -o a.c` with child-only `RLIMIT_FSIZE=(64,64)`, capturing stderr through a pipe.

1. **Smallest change** — retain the destination on write errors. With `SIGXFSZ` ignored, require stderr to identify `a.c`. For `--batch-with-headers --jobs=2 --emit=c --interfaces . -- a.z new.c out.zh`, an 8-byte limit should identify `out.zh`.
2. Handle the limit in the CLI so [cleanup](../../../src/compiler/file_driver.z#L172) runs under default signal settings too. Require exit 1 and zero temporary files.

Keep the invariant that only complete, closed files replace prior output. With the signal ignored and an 8-byte limit, C, JS, both IR modes, Mac assembly, Mac objects, WAT and headers all preserved the sentinel. Unrestricted retries matched clean stdout byte for byte.
