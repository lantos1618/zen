# Zen reference docs

[Run the starter](../dev/README.md) · [See what works](../dev/target-coverage.md) · [Compare the compilers](bootstrap-review.md)

- [Language reference](language-reference.md): Zen syntax and intended semantics, including where the grammar and design differ.
- [Compiler reference](compiler-reference.md): the frontend, checked IR, C emission, native backend, and ABI design.
- [Compiler headers and build states](header-build-states.md) traces the bootstrap, native rebuild, import resolution and publication of checked output.
- [Runtime design](runtime-design.md) walks a frame through byte I/O, decoding, storage, allocation, and an actor mailbox. The [writer API sketch](runtime-design.md#what-writing-should-look-like) shows formatted text and raw bytes going to the same destination.
- [Build design](build-design.md) covers packages, targets, products, and build steps.
- [Zen laws](law-design.md) proposes a typed builder, a checker, and replayable counterexamples.
- [Tree-sitter grammar](../grammar.js): the parser grammar behind the syntax reference.

Looking for setup or the VM mount? See the [development guide](../dev/README.md#where-the-vm-mounts-the-project).
