# Zen laws

[Language reference](language-reference.md) · [Compiler reference](compiler-reference.md) · [Runtime design](runtime-design.md)

This proposal gives Zen a Drizzle-style builder for statements that must hold over every input in a declared domain. Laws use ordinary calls and method chains. A law states the requirement, and a checker either establishes it, finds a counterexample, or reports an inconclusive result. The listings sketch a library and compiler integration beyond the current bootstrap.

The builder takes its API style from Drizzle's schema declarations and its distinction between a claim and a checked proof from Bend's laws. [Drizzle schema](https://orm.drizzle.team/docs/sql-schema-declaration) · [Bend laws and proofs](https://github.com/bendlang/bend/blob/main/guide/GUIDE.md#laws-and-proofs)

## Airlock example

A cargo airlock has an inner door, an outer door, and a crate. The rule is that at least one door stays closed throughout play. Declare the law over move sequences, using the game's initial state and its actual replay function.

```zen
Move = | ToggleInner | ToggleOuter | MoveCrate | QuickCycle
LawId = | DoorsInterlocked | CargoConserved

doors_interlocked = law(LawId.DoorsInterlocked)
    .for_all((moves: Expr<Slice<Move>>) Predicate {
        state = replay.call(start, moves);
        state.inner_open.eq(false).or(state.outer_open.eq(false))
    })
```

The domain includes the empty sequence, so the law checks the initial state. Every intermediate state is the result of replaying a prefix, so quantifying over all sequences also checks the state after every move.

Both doors start closed. Each ordinary door action opens its door only while the other door is closed. Moving the crate leaves the doors as they are. Suppose a new quick-cycle action opens the outer door in any state and leaves the inner door as it is. The shortest failing sequence is `[Move.ToggleInner(), Move.QuickCycle()]`. Updating quick cycle to close the inner door before opening the outer door restores the invariant. If those updates can be observed independently, the state model must include them as separate transitions.

## Typed expressions and predicates

`Expr<T>` represents a value of type `T` in a law. A `Predicate` represents a claim about those values. The builder records typed expressions for the checker to inspect.

| Operation | Contract |
| --- | --- |
| `law(LawId.DoorsInterlocked)` | Select a law by an enum member. Diagnostics can render the member as text. |
| `.for_all((input: Expr<T>) Predicate { ... })` | Bind an arbitrary input of type `T` and require the returned predicate to hold throughout that domain. |
| `replay.call(start, moves)` | Refer to a resolved function and check its argument and result types. The verifier follows the implementation's checked IR. |
| `state.inner_open` | Project a declared field from the symbolic state. Renames and type changes go through ordinary name resolution and type checking. |
| `.add(...)`, `.eq(...)`, `.lt(...)` | Build numeric expressions and comparisons. Operand types determine which operations are valid. |
| `.and(...)`, `.or(...)`, `.implies(...)` | Compose predicates. A helper can return a `Predicate` for reuse in other laws. |

For a version of the game with multiple crates, the same builder can express conservation of cargo.

```zen
cargo_conserved = law(LawId.CargoConserved)
    .for_all((moves: Expr<Slice<Move>>) Predicate {
        state = replay.call(start, moves);
        state.station_crates
            .add(state.chamber_crates)
            .add(state.delivered_crates)
            .eq(initial_crates)
    })
```

The arithmetic follows the declared types. A proposed specification type such as `Nat` would use exact nonnegative arithmetic. For fixed-width integers, `.add(...)` uses checked addition and wrapping requires an explicit operation. A checked overflow remains a trap, and a verifier comparing two implementations must account for it. [IR arithmetic semantics](compiler-reference.md#b1-values-and-arithmetic)

The same approach applies to byte schemas. A length constraint such as `.length_from(FrameFields.payload_len)` takes a typed reference to a length field. The builder checks the field's owner and type. A decoder law can separately require that every attempted read fits inside the slice, including the full width of a vector load. [Byte utilities](runtime-design.md#bits-and-byte-utilities)

## Checker results and replay

```zen
LawResult<Input> =
    | Proven
    | Refuted: Counterexample<Input>
    | Inconclusive: CheckReason
```

A counterexample carries the original input type. For `LawResult<Slice<Move>>`, the counterexample retains the reconstructed move sequence and exposes it as a borrowed slice. The demo's Replay button can pass those moves directly to `replay`. A diagnostic can also render the moves for a developer.

`Proven` establishes the law over its declared domain. `Refuted` gives an input where it fails. A search limit, timeout, or unsupported operation yields `Inconclusive`. A build that requires a law to hold accepts `Proven`.

## First implementation

1. Add the typed builder for enum IDs, universal inputs, resolved function calls, field projections, equality, and Boolean composition. Keep other predicates as library helpers until their behavior warrants a primitive.
2. Check the airlock law over validated IR. Start with a finite state machine that supplies an initial state, an exhaustive move domain, and a deterministic transition function. Construct replay from the same transition function used by the game. The first checker can handle predicates over the result of that replay.
3. Search reachable states breadth-first and check the predicate at each state, including the initial state. Compare complete states when deciding whether a state has already been visited. Save the incoming move and predecessor for each new state. If a state fails, reconstruct the shortest move sequence. When the search exhausts the reachable states, every move from every reached state has been checked, which covers sequences of arbitrary length.
4. Verify the demo with three versions. The original and the corrected quick cycle should satisfy the law. The buggy quick cycle should produce the two-move counterexample, and replaying that result in the game should open both doors.

Later checkers can consume the same typed expressions. A checker for integer IR rewrites can compare returned values and traps before C emission or native lowering. A byte decoder checker can additionally observe attempted read ranges. Each checker establishes claims within the semantics it models. [Compiler pipeline](compiler-reference.md#0-the-pipeline)
