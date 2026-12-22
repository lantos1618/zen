# Record layout loses the cause of a cycle

**Confirmed diagnostic defect.** Zen correctly rejects a by-value cycle but can point to a record outside it. When layout stops making progress, [report_recursive_layout](../../../src/compiler/record_layouts.z#L87) selects the first unresolved declaration. A record waiting for a cycle looks just like a participant.

This is an AI review using the [structural simplicity profile](../reviewers/geohot.md). I reviewed local snapshot `e1c0564475a3`, including unpublished signature ownership and emitter changes over `aaf51b3`.

```sh
printf '%s\n' 'Box = { child: Left }' 'Left = { right: Right }' \
  'Right = { left: Left }' | build/mac-arm64/zen --emit=ir
```

I reproduced the error in IR, C and JS modes at bytes `0-3` (`Box`). Moving `Box` last moved the diagnostic to `Left`. Changing the last field type to `usize` restored successful IR output.

| Area | Score | Evidence and remaining gap |
| --- | ---: | --- |
| Signatures and ownership | 8/10 | [compile](../../../src/compiler/compiler.z#L101) keeps nine buffers alive until emission returns. [borrow_table](../../../src/compiler/signature_table.z#L457) accepts nine same-typed slices, so exchanging two positions can silently mislabel rows. |
| Lowering and IR | 8/10 | [Lowering](../../../src/compiler/lower.z#L168) preserves the lazy right operand. [valid_fields](../../../src/compiler/lower.z#L115) checks bounds and earlier values but relies on semantic analysis for unique slots. |
| Emitters | 8/10 | [C](../../../src/compiler/emit_c.z#L1471) guards temporary assignments and [JS](../../../src/compiler/emit_js.z#L485) uses a logical operator. [WAT](../../../src/compiler/emit_wat.z#L925) reconstructs offsets per non-flat, unpacked constructor and [rescans prefixes](../../../src/compiler/emit_wat.z#L526) on field reads. |
| Build and bootstrap | 8/10 | [Self-build](../../../Makefile#L103) compares generated C. The [cache test](../../../tests/compiler/check-native-build.sh#L94) catches a broken imported signature but drops the consumer dependency before checking repair. |
| Diagnostics and recovery | 6/10 | [Layout resolution](../../../src/compiler/record_layouts.z#L53) detects a stalled pass. The highlighted declaration can send users to the wrong record. |
| Tests and reproducibility | 8/10 | I ran all 23 [control-flow cases](../../../tests/compiler/check-zen-control-flow.c#L125) through C, JS and interpreted IR with matching results and traces. The [wide test](../../../tests/compiler/check-wide-declarations.sh#L15) covers 2,000 independent records, missing dependency depth. |

**Mean 46/6 = 7.7/10.** I did not rerun bootstrap or execute WAT, direct ARM64 or shader output. I found no miscompilation in the probes.

## Ranked changes

1. Add this three-record test first. On a stalled pass, follow unresolved by-value fields until a record repeats. Require a cycle member's span in both orders and preserve the [existing span](../../../Makefile#L275).
2. Test replacing [full rescans](../../../src/compiler/record_layouts.z#L43) with a dependency worklist. I compiled 64 records, each containing the next and ending in `usize`. Reversing declaration order produced identical 4,296-byte C. The loop implies 4,096 versus 64 slot visits, a static count. Keep the simpler scan if worklist storage outweighs savings on real modules or [C declaration order](../../../src/compiler/emit_c.z#L839) changes.

**Keep the branch boundary.** [The disabled call](../../../tests/compiler/zen_control_flow.z#L106) wrote only `N`. Eagerly preparing both operands would run the skipped calls. The enabled case wrote `SFRY`, preserving source order even with reversed field slots.
