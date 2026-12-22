# Compiler headers and build states

A Zen `.zh` describes a module's public declarations. The [Makefile](../Makefile)
uses the [C++ bootstrap](../src/stage0/driver.cpp) to start a clean build.
On Apple silicon, [`./dev/zen-native -o NEW_PROGRAM`](../dev/README.md#native-rebuilds-from-a-previous-zen-compiler)
uses a previous Zen compiler to rebuild from the repository root without Make.
The launcher and `make zen-native` both use [`--build-mac`](../dev/README.md#compile-and-link-in-one-zen-process).
One Zen process compiles modules on worker threads, links the result and
embeds the ad hoc signature. The host and parser can compile in parallel.

## Where the headers come from

```mermaid
flowchart TD
    C["C++ bootstrap · build/zen"] --> H["Copy authored .zh and extract generated .zh with --emit=zh"]
    H --> R["Run build/generate to write outputs.zh and registry.z"]
    R --> Z["Emit C and compile with host CC · build/zen-compiler"]
    Z --> B["Rebuild through C · build/zen-relinked"]
    B -->|default Make seed| A["Fresh native stage · link authored .zh into interfaces/"]
    S["Supplied Zen compiler"] -->|ZEN_STAGE0| A
    S -->|ZEN| M["dev/zen-native · read src/compiler/modules"]
    M --> I["--memory · bind adjacent .zh or generate private interfaces"]
    A --> P["Parse sources and project generated .zh into temporary files"]
    I --> G["Build shared ASTs for registry imports and render outputs.zh and registry.z"]
    P --> G
    G --> Tgt["Resolve target.os matches and Module calls"]
    Tgt --> D["Discover selected imports and build any missing interface ASTs"]
    D --> V["Select declaration ranges in each caller's dependency order"]
    V --> E["Check bodies, lower and keep Mach-O objects in memory"]
    E --> L["Link host objects then Zen buffers in argument order"]
    A --> O["Check or rebuild host and parser objects in parallel"]
    M --> O
    O -->|objects ready| L
    L --> Q["Zen hashes the final image and embeds its signature"]
    Q --> F["Launcher writes NEW_PROGRAM, Make installs build/zen-native"]
    C -.-> T["check-interface-discovery"]
    Z -.-> T
    B -.-> T
```

[Interface discovery tests](../tests/compiler/check-interface-discovery.sh)
run the same fixtures against all three compilers. `make check-zen-self-build`
also regenerates the [headers](../tests/compiler/check-zen-interfaces.sh) and
compares the C emitted by the two Zen compilers.

The fallback `make zen-native-files` uses `--batch-with-headers` to write
objects and a separate `--link-mac` invocation to read them.
`make check-zen-mac-link` compares objects, interfaces and executables
across two file-based generations. It checks both forms of `--build-mac`
against that executable and compares the headers from the file-staging form.

## When a staged header can be used

[Standalone header emission](../src/compiler/compiler.z) checks definitions first.
The [native batch](../src/compiler/batch_driver.z) needs declarations before it
can check their callers. It projects them early and keeps them private to the
batch. Each projected module keeps its local AST for the later body check.
The bootstrap and native compiler share a [registry renderer](../src/compiler/registry_template.zh).
The [compiler adapter](../src/compiler/registry_writer.z) renders the
[backend imports](../src/registry/imports.z) into compiler-owned buffers.
Zen checks the generated `registry.z` against [registry.zh](../src/compiler/registry.zh).

With `--memory`, each source binds its basename once. For example,
`lib/spans.z` supplies `@pkg.local.spans`. Workers read adjacent
authored headers or generate private declarations. Importers borrow those
snapshots after all workers finish this pass. Header-only dependencies such as
`registry_template.zh` fall back to `--interfaces DIR`. Generated headers,
registry source and Zen objects stay private to the build.
Only the signed executable is published by the Mac compiler.

The [target selector](../src/compiler/ast_target.z) resolves an import before
the loader looks for its `.zh`. The loader skips `@pkg.builtin` and all unselected
paths. A build still compiles every source explicitly passed on the command
line. [Make](../Makefile) and [the Mac launcher](../dev/zen-native) therefore
add just the selected SHA-256 implementation to the shared source list.

## What the batch shares

`--batch --interfaces DIR`, `--batch-with-headers` and `--build-mac` share
imported interface ASTs for the lifetime of one invocation. The
[driver](../src/compiler/driver.c) reports two counts on successful builds.

| Counter | What a cache hit means |
| --- | --- |
| `interfaces` | The driver reused a parsed snapshot of a header. Two file aliases can use the same snapshot. |
| `interface ASTs` | The importer reused the declaration tree, body tree and imported-name index for a snapshot under the same module name. A different name needs its own module boundary. |

The [AST builder](../src/compiler/ast_module.z) appends each imported header
after its dependencies. Each caller records the ranges it reached, in its
own import order. Zen copies the selected declaration entries into a local
catalog, adjusting parent and subtree positions. Source spans and generic
body roots still point into the shared text and body buffers. Lowering
computes a template's local identifiers in the caller's import order.
This keeps emitted names independent of which caller reached a header first.
The type checker scans signature declarations once per imported module
during generic record discovery. It checks fields for each concrete type.
The driver maps errors back to the original header and its byte offsets.

Each header indexes its selected names once. The lookup key combines the
header's start in the shared text with a spelling hash. Each result is a
position relative to that header's boundary. A caller adds the boundary in
its own catalog and checks the spelling and module, including on collisions.
The registry borrows the trees available at that point in discovery. After
discovery, workers read the completed buffers. Each caller still indexes
its local names and reachable exports and checks visibility. The batch
releases the shared buffers after the last caller finishes.

[Template discovery](../src/compiler/signature_imports.z) starts from the
caller's local calls. It visits matching declarations in source order.
Instantiating a template can reveal a call to an earlier declaration, so
the next pass considers names reached by newly discovered calls. Adding a
signature without adding a call no longer triggers another pass. Concrete
types, specializations and diagnostics remain local to the caller.

```mermaid
stateDiagram-v2
    [*] --> Loading : first request for an authored or staged header
    Loading --> Failed : self import, active ancestor or missing file
    Loading --> Loaded : dependencies loaded and catalog entry appended
    Loaded --> Loaded : another request for this path in this module
    Loaded --> Checking : resolve visible names once the catalog is complete
    Checking --> Failed : invalid module or emission error
    Checking --> Linking : native executable requested and all jobs succeeded
    Checking --> Publishing : all file outputs ready
    Linking --> Failed : link or signature error
    Linking --> Publishing : signed executable ready
    Publishing --> Failed : a destination could not be created
    Failed --> Discarded : remove temporaries and roll back new files
    Publishing --> Committed : every file published
    Discarded --> [*]
    Committed --> [*]
```

- **File staging.** In a file-based registry build with multiple workers,
  each worker can parse the header it just wrote. After the workers finish,
  the driver adds successful snapshots to the cache. An unsuccessful prefetch
  is retried only if the header is requested. The requesting module still
  checks file identity, self imports and cycles.
- **Cycles.** Loading and loaded belong to one module's import walk. In
  `A → B → A` the second request finds an active ancestor, even through a
  file alias. In `A → B → D` followed by `A → C → D`, the second request
  for `D` finds a completed entry.
- **Visibility.** A source and its header share a catalog. If only `a.z`
  imports `Token`, accepting `Token` in `a.zh` would break callers that
  only receive the header. [Name lookup](../src/compiler/imports.z) checks
  the selected spelling, module and owner.
- **Commit.** `--batch-with-headers` publishes one path at a time and refuses
  to overwrite existing files. Rollback handles reported failures. Other
  processes could observe a partial set during publication. Plain `--batch`
  publishes each successful job independently.

## Signing the native executable

Both `--link-mac` and `--build-mac` use the [Zen linker](../src/compiler/macho_link.z).
It fixes the Mach-O load commands and signature location before hashing.
The [Zen signer](../src/compiler/macho_sign.z) builds the code directory and
embeds the ad hoc signature. It calls the [SHA-256 provider](../src/compiler/sha256.z)
selected when the compiler itself was built. On macOS this is a
[direct CommonCrypto binding](../src/compiler/sha256_macos.z).
[Linker tests](../tests/compiler/check-mac-link.sh) run
`codesign --verify --strict` on Zen's output and compare it byte for byte
with a copy re-signed by macOS.

## What semantic analysis must preserve

The [signature pass](../src/compiler/signatures.z) carries this state across
several functions. A parsed file can be shared while its caller's name bindings
remain private. The arrows below describe the order of those operations.

```mermaid
flowchart TD
    Local["Implementation .z"] --> Names["Index declarations and import selections by owner"]
    Header["Authored .zh if present"] --> Names
    Catalog["Imported .zh catalog"] --> Names
    Names --> Resolve["Resolve header imports, then local imports"]
    Resolve --> Records["Register types and requested specializations"]
    Records --> Scan{"Another registered type?"}
    Scan -->|yes| Advance["Add missing dependencies and advance one row"]
    Advance --> Scan
    Scan -->|no| Layout["Resolve layouts and check the authored header"]
    Layout --> Bind["Match functions and methods to their declarations"]
    Bind --> Freeze["Freeze signature table"]
    Freeze --> Body["Check bodies and lower to IR"]
    Body --> Emit["Run backend and release borrowed views"]
    Layout -->|private import in public type| Reject["Reject before publication"]
    Bind -->|unmatched export| Reject
```

| Assumption that failed | Rule enforced by the compiler |
| --- | --- |
| An authored header can be copied as soon as it parses. | Check for exported records, variants and constants in the implementation that the header would omit. Validate the batch before publication. |
| Any type in the combined table can be named in a header. | A header must import its own external types. A generic parameter can shadow an import. The implementation inherits header imports and cannot select the same name again. |
| A matching hash identifies an export. | Check the spelling, node kind and declaring module. A module path alone grants no access to its members. |
| A repeated visit implies a cycle. | Only an active ancestor indicates an import cycle. For sibling walks, the cursor must advance. The [type scan](../src/compiler/signature_records.z) can discover more work, so it reads the current count on each iteration. |

The [index buffers](../src/compiler/compiler.z) outlive the signature table and
body checks that borrow them. They are released when that module finishes,
including on failure. An AST position is meaningful only in its owning tree.

## Why a flat module could crash

[Signature collection](../src/compiler/signatures.z) used one recursive call
per sibling. Even 4,000 independent functions could exhaust the native stack
without a single import. [Wide declaration tests](../tests/compiler/check-wide-declarations.sh)
exercise these walks. Repeated AST reads had another cause. The parse cache
shared syntax, but each name lookup could scan the same import selections
again. The same issue affected matching each header signature to a body.
Both searches now use the per-module indexes.
