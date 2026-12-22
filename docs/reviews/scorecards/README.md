# Zen compiler review scorecards

Three AI reviewers used the [shared protocol and profiles](../reviewers/README.md) independently. George Hotz, David Plummer and Tsoding did not take part. These are the original scores, before fixes. Each column links to its evidence, reproduction and limitations.

| Area, out of 10 | [Hotz-inspired](geohot.md) | [Plummer-inspired](dave-plummer.md) | [Tsoding-inspired](tsoding.md) |
| --- | ---: | ---: | ---: |
| Signatures and ownership | 8 | 8 | 8 |
| Lowering and IR | 8 | 8 | 8 |
| Emitters | 8 | 8 | 8 |
| Build and bootstrap | 8 | 8 | 7 |
| Diagnostics and recovery | 6 | 6 | 7 |
| Tests and reproducibility | 8 | 8 | 9 |
| **Mean of six scores** | **7.7** | **7.7** | **7.8** |

## Fixes in priority order

| Finding | What changed in the reviewed compiler | Regression test |
| --- | --- | --- |
| [#125 · Interrupted writes](https://github.com/lantos1618/zen/issues/125) | The CLI handles file-size limits, reports the failed destination and discards uncommitted files. The previous good output survives. | [Single and paired outputs](../../../tests/compiler/check-output-limits.sh) |
| [#124 · Recursive records](https://github.com/lantos1618/zen/issues/124) | After layout stalls, the compiler follows blocked fields until a record repeats. In `Box → Left → Right → Left`, it identifies `Left`. Successful builds retain declaration order. | [Cycles and long chains](../../../tests/compiler/check-wide-declarations.sh) |
| [#126 · Repeated exports](https://github.com/lantos1618/zen/issues/126) | An adjacent `.zh` becomes an input on the next build. The diagnostic identifies automatic discovery or an explicit `--header`. A separate output directory permits repeatable exports. | [Input protection and retry](../../../tests/compiler/check-adjacent-header.sh) |

The file-size limit could leave partial files behind. The other two findings concerned misleading diagnostics. The [port to the public Zen v3 compiler](https://github.com/lantos1618/zen/pull/127) includes all three fixes and their regression tests.

## Scope

The reviewers read an unpublished working tree based on [aaf51b3](https://github.com/lantos1618/zen/commit/aaf51b3d525266edffa55c3ab416d096545e874a). Line references describe that snapshot. Follow the named symbols if lines have moved. The published `zen-v3` branch has an older driver and a smaller set of outputs, so its fixes and tests use different paths.

The source fingerprint covers 397 existing `.z` and `.zh` files, including untracked files outside the ignore rules. In bytewise path order, hash the concatenation of each repository-relative path, a NUL byte and the raw SHA-256 digest of that file. The original SHA-256 was `e1c0564475a332ae052f683181641d834d5358676619b1818407b4d1c1fc1ec7`.
