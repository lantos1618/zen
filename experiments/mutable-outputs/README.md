# Mutable outputs and fallible results

The operation is “append `04` to the bytes `01 02`.” Compare what the caller owns during the call and what it can use after either outcome.

| Form | During the call | On success | If allocation fails |
| --- | --- | --- | --- |
| Return a fresh value | The callee reads both inputs. | The caller gets a new buffer `01 02 04` and keeps both inputs. | The caller keeps both inputs and receives an error. |
| Borrow and mutate | The caller owns `dst`. The callee has exclusive access for the call. | The caller's `dst` holds `01 02 04`. The result is `.None`. | The caller's `dst` still holds `01 02` under the proposed append contract. The result is `.Some(error)`. |
| Move and return | The callee owns `dst` after the move. | The success case carries the updated owner with `01 02 04`. | The failure case carries the original owner with `01 02`. |

## Three signatures

```zen
joined: (left: Slice<u8>, right: Slice<u8>, alloc: Alloc) Res<DynVec, AllocError>
append: (self: MutPtr<DynVec>, src: Slice<u8>) Res<AppendError>
append_owned: (dst: DynVec, src: Slice<u8>) Res<DynVec, GrowFailure>
```

The bootstrap supports the borrowed `append` and the consuming `append_owned` on `DynVec`. The consuming failure value offers `recover()` to get the original vector. `joined` sketches a fresh-allocation API. Mutable append uses a checked record replacement through the borrow to reuse the consuming implementation. [Memory interface](../../std/mem.zh) · [Implementation](../../std/mem.z)

The mutable append reports an optional error. `.None` means success and `.Some(error)` carries the reason for failure. A caller that also returns `Res<AppendError>` can propagate the error with a guard.

```zen
dst.append(src) ? .Some(error) => Res.Some(error)
```

An optional lookup such as `find_byte(bytes, needle)` returns `Res<usize>`. Its `.Some(index)` carries a found value. The proposed optional `.try()` unwraps `.Some` and returns early on `.None`, so the append guard explicitly checks the error case. Use `Res<T, E>` when success produces a value and failure carries a separate error type. [Result semantics](../../docs/language-reference.md#results-traps-and-bytes)

The mutable receiver can update length and capacity and replace the backing allocation if it grows. At return, the caller already holds the handle. Return a count or other newly produced data when the caller needs it. For an operation that takes ownership, such as handing a buffer to another actor, use a result that can return the owner when the handoff fails. [Actor handoff](../../docs/runtime-design.md#crossing-an-actor-boundary)

## Where it gets tricky

- **Aliases.** A slice into `dst` ends before an append that might grow it. Copying within one buffer has a separate operation that takes two ranges on one mutable receiver and defines how overlap works.
- **Failure.** Specify the state after failure per operation. An append can check lengths and reserve before committing the update, so allocation failure preserves the original bytes, length, and capacity. A stream writer may already have accepted a prefix. Its error reports that progress. [Writer contract](../../docs/runtime-design.md#what-writing-should-look-like)
- **Context.** A managed buffer can keep the allocator it was given at construction. An unmanaged buffer can take the allocator on operations that may grow it. An application `Context` can hold the allocator, I/O, and scheduler when it assembles the pipeline. Leaf functions can declare the capability they actually use.

## What to borrow from other languages

- **Nim** separates effect guarantees from routine bodies. `func` implies `noSideEffect`, which still permits changes through parameters such as `var`. For Zen, keep one function syntax while testing separate checks for mutation through parameters, allocation, and I/O. A callback that updates caller-owned state needs an ordering contract if the compiler wants to fuse or reorder it. [Nim side effects](https://nim-lang.org/docs/manual.html#effect-system-side-effects)
- **Rust** gives mutable references exclusive access and returns errors separately. `Vec::try_reserve` takes `&mut self`, returns a result, and preserves the contents on failure. Zen can put the borrow in the method's signature and use the existing dot-call shape. [Rust borrowing](https://doc.rust-lang.org/book/ch04-02-references-and-borrowing.html#mutable-references) · [Fallible reserve](https://doc.rust-lang.org/std/vec/struct.Vec.html#method.try_reserve)
- **Zig** shows the explicit allocator form. Its array-list append takes a mutable receiver and an allocator, reserves room, then appends the items. This is useful when the caller supplies allocation policy at the operation. [Zig allocation](https://ziglang.org/documentation/0.15.1/#Memory) · [Array list source](https://github.com/ziglang/zig/blob/0.15.1/lib/std/array_list.zig#L881-L887)
- **Go** puts the receiver in its own group in `func (dst *Buffer) Append(src []byte) error`. Go also supports a result group such as `(int, error)`. Zen can get the first benefit from a named `self` and a dot call. `Res<usize, WriteError>` can carry success counts and a structured failure, including progress when appropriate. [Go methods](https://go.dev/ref/spec#Method_declarations) · [Go function signatures](https://go.dev/ref/spec#Function_types)

## What actually moves

The [C probe](abi.c) isolates the calling convention. It pushes into existing storage and rejects a full buffer, so allocation cannot affect the comparison.

| Call shape | Observed in optimized Apple ARM64 assembly |
| --- | --- |
| Return a scalar XOR | One XOR instruction computes the result in the return register. |
| Borrow the buffer and return status | Store one byte and update the caller's length on success. Return status in a register. |
| Pass the buffer and return it with status | Store the same byte on success. At the function boundary, also store the pointer, length, capacity, and status into the result area. The existing payload stays in place. |

```sh
clang -O2 -target arm64-apple-macos14 -S experiments/mutable-outputs/abi.c -o -
```

The probe shows one optimized C calling convention. Inlining can change the cost of either call.

## Bootstrap check

The maintained check appends into spare capacity and then grows the same vector. It reads and releases the vector after both calls. The rejection fixture passes the vector's own slice to `append`. [Runtime check](../../tests/bootstrap/mem_client.z) · [Overlap rejection](../../tests/bootstrap/reject_overlapping_append.z)
