# Zen language reference

[Grammar](../grammar.js) · [Compiler reference](compiler-reference.md)

Zen combines ML-style product and sum types, explicit memory and authority, and Pony-inspired actors. It uses braces and method chains. The first backend is designed to emit C. The interop design uses the target's C ABI for both C and C++ libraries. This reference distinguishes **grammar** (what the parser recognizes) from **design** (what valid programs are intended to mean). Parsing does not imply type checking or runtime support.

## Modules, bindings, and functions

```zen
{read_file, Path*} = fs.files

limit*: u32 = 16
counter ::= 0

add* = (a: u32, b: u32) u32 {
    total: u32 = a + b;
    total
}
```

- A source file contains declarations, selected-name imports, and implementation declarations. Imports use `{Name, Other*} = dotted.module`; `*` exports a declaration or re-exports an imported name.
- Declare a mutable local with `name :: Type = value;` or use `name ::= value;` to infer its type. Plain `=` declares an immutable binding or assigns to an existing mutable local. The parser admits identifier, field, and index targets. The checker determines which can be written. Module declarations use `name: Type = value` or `name: Type ::= value` when annotated.
- Local bindings, assignments, and expression statements need `;`. A block can end in a value expression with no semicolon. Nested type and function declarations have no trailing semicolon. The grammar also admits deferred local declarations `name: Type;` and `name :: Type;`; these are not cleanup operations. The checker must reject reads before initialization.
- Use `name*: (parameter: Type) Result` for a public function signature in a `.zh`. Define its body with `name = (parameter: Type) Result { ... }` in `.z`. Parameter names, order, and types must match the header, as must the result type. Use `()` for a unit result. The `inline` form is available on module declaration values.

**Bootstrap imports.** An entry file can use `{Span, make_span} = spans` to select a record and a function from a sibling `spans.z`. A file can use one import clause per module. Mark functions and records with `*` to make them importable. Only selected names enter the caller's scope. Generated Zen functions and record tags must have distinct C names within their respective namespaces. [Two-file record example](../tests/bootstrap/modules/span_caller.z) · [Standard library client](../tests/bootstrap/mem_client.z)

**Generated interfaces.** The bootstrap emits exported type declarations and function signatures from the checked source. To repeat the export, write to a separate directory.

```sh
mkdir -p build/interfaces
./build/zen --emit=zh tests/bootstrap/modules/spans.z -o build/interfaces/spans.zh
```

An adjacent `spans.zh` becomes an input on the next invocation. Zen protects that file and any header selected with `--header` from being overwritten, even through another path to the same file. Changing `-o` leaves header discovery active.

Public declarations may refer to exported types. The header carries the imports needed by those declarations. In the bootstrap, `--interfaces DIR` loads each dependency through `DIR/module.zh`, follows header imports, and reports cycles. Each source file or header sees the names it selects directly. Imports from an implementation and its own header share the module's scope. [Signature interface](../src/compiler/signatures.zh) · [Build design](build-design.md)

A generic record can be exported as `Name*<T> = { ... }` and used as a concrete specialization in a public signature. Each specialization resolves field types in the declaration's module and gets the same C type name in its callers. [Typed vector declaration](../src/compiler/storage.zh) · [Typed signature access](../src/compiler/signatures.zh)

An exported tagged variant can be used in a record field, function result, or parameter across a `.zh` boundary. Each case can carry a scalar or a record. An expression match on the variant must cover each case. Record storage in the bootstrap supports explicit-tag variants with byte-copyable payloads and checks discriminants when decoding bytes. [Checked expression cases](../src/compiler/sema.zh) · [Exhaustive writer match](../src/compiler/emit_c.z)

A `.zh` can define an exported generic function with a body. The bootstrap specializes it in the caller using the lexical scope of the header. A function declared beside a generic record can be called as a method when its first parameter is that record or a pointer to it and its type parameters match the receiver in order. For example, `nodes.at(index)` borrows the vector and `nodes.release()` consumes it. [Typed vector methods](../src/compiler/storage.zh)

**Bootstrap.** Mutable locals support scalar types and inferred fixed byte vectors. The declaration fixes the type, and each read uses the value from the most recent declaration or assignment. [Mutable local example](../dev/examples/zen_count_byte.z)

`while(condition, { ... });` is the Boolean loop primitive. It evaluates the condition in the enclosing scope before each iteration and executes the body in a new scope. Assignment to an outer mutable local updates that binding, and a declaration with `::` or `::=` can shadow an outer name inside the body. Iterator `loop` is a library design built on this primitive. [Byte loop example](../dev/examples/zen_count_byte.z)

## Types, constructors, and bounds

```zen
{Slice} = std.mem

User = {
    name: Slice<u8>,
    age :: u32,
}

Status = | Ready: u32 | Closed

make_user = () User {
    User(name: "Lyndon", age: 31)
}
```

- Members use `:` for immutable fields and `::` for mutable fields. A member can have a default value or be a function declared with `=` or `::=`. Constructors are calls, not standalone record literals. Named call arguments use `name: value`. Record literals are accepted in argument positions. An `impl` uses a brace-delimited method list.
- Variant declarations use `Tag: Type` for a payload. Unbraced declarations also accept `Tag(Type)`. A single-variant declaration needs a leading `|`. A variant has at most one payload type and may specify a discriminant. A braced variant list can be followed by a comma and member declarations.
- The C++ bootstrap supports constant groups with string literals and typed integer literals. `CText = { | indent = "    " }` gives `CText.indent` type `Slice<u8>`. `CstField* = { | name: u8 = 1 }` can live in a `.zh`, and a module that imports `CstField` reads `CstField.name` as a `u8`. [C emitter text](../src/compiler/emit_c.z) · [CST tags](../src/compiler/syntax.z)
- In type position `A | B` is a structural sum. `[1, 2]` is an array literal. `Vec<T, N>` owns exactly `N` inline elements. The bootstrap accepts any scalar `T` and an unsigned 32-bit integer literal for `N`. It checks constructor elements against `T` and bounds-checks indexing. Type names are local names, not dotted module paths.
- The bootstrap accepts private generic functions such as `identity = <T>(value: T) T { value }`. Calls supply scalar or named record type arguments explicitly, as in `identity<u16>(42)`. Sema checks one concrete function per distinct argument list. Type parameters in `<T: A + B>` can have multiple bounds. Bounded generics are planned.
- Private record templates can use type parameters in their fields, as in `Cell<T> = { value: T }`. Explicit concrete applications such as `Cell<u8>` produce distinct record types. A generic function can use an instance declared by a concrete application in the same module.
- The bootstrap supports trait declarations written as structs of method signatures such as `count: (self: @Self, needle: u8) Res<usize>`. `Type.impl(Trait, { method = function })` binds a concrete record to a trait. Sema substitutes the record for `@Self` and checks every required signature. Within the implementation module, `Type.method(value, ...)` becomes an ordinary direct call. A `.zh` can declare a public trait for another module to implement. [Trait header](../dev/examples/zen_count_file_byte.zh) · [File reader implementation](../dev/examples/zen_count_file_byte.z)
- A `.zh` can put a starred method signature directly inside `impl`. For `CheckedBody.impl(CheckedBodyAccess, { expr*: (self: Ptr<CheckedBody>, id: ExprId) Res<CheckedExpr> })`, the implementation function in `.z` is `checked_body_expr`. The compiler joins the snake-case receiver name and the trait method name with an underscore. [Checked body interface](../src/compiler/sema.zh) · [Checked body implementation](../src/compiler/sema.z)
- A method body can live inside the matching `.z` impl block. The record, trait, and method must match the header. Declare the receiver, other parameters, and return type on the body. [Allocator signature](../std/mem.zh) · [Allocator body](../std/mem.z)
- A concrete record in `.z` can define a method alongside its fields. For example, `Counter = { value: usize, read = (self: Ptr<Counter>) usize { self.value } }` defines `counter.read()`. The first parameter takes the record, `Ptr` to the record, or `MutPtr` to the record. On an exported record in a standalone `.z`, star the methods that belong in its generated interface. Methods declared in an authored `.zh` use the matching `impl` block. [Example](../tests/bootstrap/zen_control_flow.z)
- A record can hold a `Slice<u8>` from a parameter, static bytes, or another view's field. Calls returning such a record apply the same rule to slice arguments.
- A function in scope that takes `Ptr<T>` or `MutPtr<T>` first and returns a non-slice type can also be called with dot syntax. The receiver can be a matching pointer or a record place that can be borrowed. A `MutPtr<T>` requires a writable place. [Receiver type check](../src/compiler/sema_expr.z)
- A function in scope whose first parameter is `Slice<u8>` can be called as `bytes.function(...)`. The slice is the first argument, with the same borrow rules as a direct call. Built-in slice methods such as `.len()` take precedence. [Operator reader](../src/compiler/sema.z)
- The parser recognizes `@Self`, `@scope`, and `@meta(value)` or `@meta(name: Type)`. Reflection and injection are compiler contracts.

**Bootstrap.** Record fields can hold scalars or other records by value. Forward references are allowed. Cycles through record fields are rejected. The C++ bootstrap can borrow a nested record field mutably when each field in the path uses `::` and the root is mutable. Exclusivity is checked at the root record for the call. [Nested record example](../tests/bootstrap/zen_nested_record.z)

In an exported record, `field*` exposes the field to importing modules. Unstarred fields are accessible within the defining module. Owning fields are private and can be moved independently. Moving or borrowing the whole record requires all its owning fields to be live. Sema requires every owner to be moved or released before leaving scope. An exported `.impl` makes its methods available to callers through the record's interface. [Memory interface](../std/mem.zh)

**Bootstrap.** Each case can carry a scalar or record payload. Constructors use `Type.Tag(value)` or `Type.Empty()`. Match arms use `.Tag(binding)`, `.Tag(_)` to ignore a payload, or `.Empty`. A final `| _ => expression` covers the remaining cases. Bindings are scoped to their arm, and an owning payload must be bound and released or moved. [Tagged variant example](../dev/examples/zen_expr_len.z)

## Expressions and matching

```zen
read_status = (status: Status) u32 {
    status ?
        | Status.Ready(value) => value
        | Status.Closed => 0
}

on_ready = (status: Status) () {
    status ?
        | Status.Ready(value) => report(value)
        | _;
}
```

**Full match.** In `value ? | ...`, the leading bar introduces one or more `| pattern => expression` or `| pattern => { ... }` arms. A full match must cover every case, even when used as a statement. The subject is evaluated once and the first matching arm runs. A final bare `| _` covers all remaining cases and yields unit `()`. Use `| _ => expression` for a fallback that produces a value or runs code. Arms that continue must agree with the match's result type. An arm that terminates control flow can omit a result.

Patterns can be wildcards, literals, names, qualified or leading-dot variants, or a variant with one nested pattern. The checker resolves binders versus variants and rejects unreachable arms. Wrap a nested full match in an arm block when more outer arms follow it. Parenthesize bitwise `|` in an unbraced arm value. The parser also accepts match-block arguments such as `{ Status.Closed => 0 }` in calls, where `.match` is an ordinary method name.

**Return guard.** Write `condition ? value` on its own line. The condition must be `bool` and is evaluated once. On `true`, evaluate the value and return it from the function. On `false`, continue with the next statement or the final expression. The value must match the function's return type and follows the same ownership and borrow rules as the final expression. An initial `|` after `?` introduces a full match.

```zen
choose_byte = (value: u8, fallback: u8) u8 {
    (value == 0) ? fallback
    value
}
```

A semicolon-terminated guard that conditionally runs a unit action and continues the function is planned.

**Pattern return guard.** Write `value ? .Case(payload) => result` and end the result expression with a newline. The subject is evaluated once. On a match, the payload is scoped to the result expression and the function returns that expression. On a miss, execution continues. The bootstrap supports this form for a payload case with a payload-free fallback, such as `.Some(address)` with `.None`. An owning payload moves into the binding on the return path. [Block release](../std/mem.z)

Calls, field access and indexing compose into chains. From tightest to loosest, expression precedence is:

| Tier | Forms |
| --- | --- |
| Member | `value.field` |
| Call / index | `f(x)`, `items[i]`, `value.try()` |
| Unary | `!`, `-`, `&`, `~` |
| Multiplicative | `*`, `/`, `%`, `*%` |
| Additive | `+`, `-`, `+%`, `-%` |
| Bitwise / shift | `&`, `^`, `<<`, `>>` |
| Bitwise OR | `a \| b` |
| Comparison | `<`, `>`, `<=`, `>=` |
| Equality | `==`, `!=` |
| Logical | `&&` binds more tightly than `\|\|` |
| Move | `consume expression` |
| Match and guard | `value ?` followed by arms, or `condition ? value` as a return guard |

`==` and `!=` compare operands of the same scalar type and return `bool`. `!` negates a `bool`. Both operands of `&&` and `||` must be `bool`. Evaluate the left operand first. `&&` evaluates the right operand only if the left is true, and `||` evaluates it only if the left is false.

A local declared with `:: usize` accepts a Boolean initializer or later assignment. It stores `0` for `false` and `1` for `true`. An inferred local such as `value = flag` keeps type `bool`. Use `flag.as_usize()` for an explicit conversion in other expressions.

Binary operators associate left. `+%`, `-%`, and `*%` are wrapping forms in the compiler design. Parenthesize when mixing bitwise operators and shifts rather than assuming C precedence. Identifiers are ASCII letters, digits, and underscores (no leading digit). Literals include decimal integers and fractions, hexadecimal integers, booleans, unit `()`, strings (including triple-quoted strings), and character tokens. Escape validity and character byte width are checked beyond lexing. `//` and non-nesting `/* ... */` comments are allowed.

**Bootstrap numbers.** The integer types are `u8`, `u16`, `u32`, `u64`, `usize`, `i8`, `i16`, `i32`, `i64`, and `isize`. Integer `+`, `-`, `*`, and signed negation check the result width. Integer division truncates toward zero. A zero divisor traps for `/` and `%`. The signed minimum divided by `-1` traps, and its remainder is zero.

Use decimal literals such as `0.5` for `f32` and `f64`. They round at the type chosen by context. A decimal with no type context defaults to `f64`. Floats support `+`, `-`, `*`, `/`, negation, and scalar comparisons. Float C callers establish the floating-point environment at the ABI boundary. [C floating-point contract](compiler-reference.md#d2-floating-point-c-toolchain)

## Results, traps, and bytes

**Design:** `Res<T>` is an option, not an error channel; `Res<T, E>` can fail. A bare `T` lifts into the successful/present case in a matching result context. An optional function that falls through without a value returns `.None`; this is not a general missing-return rule. Expected failure is data and can propagate through `.try()`; bugs trap, not return an `Err`. The grammar also recognizes `.try(expr)`; the checker must distinguish a replacement error value from a mapper and reject incompatible propagation. Leading-dot cases such as `.Err(...)` are design shorthand, not parsed expressions in this grammar.

**Bootstrap.** Scalar `Res<T>` values use explicit `Res.Some(value)` and `Res.None()` constructors. An untyped constructor takes its type from context, such as an annotated return type. A match uses `.Some(name)` and `.None` arms, and the payload name is scoped to its `.Some` arm. [Byte readers](../std/bytes.z) · [Caller that matches the result](../tests/bootstrap/zen_primitives.z)

The bootstrap supports records and tagged variants on either side of `Res<T, E>`. Use `Res.Ok(value)` and `Res.Err(error)` where the expected result type is known, and match both `.Ok(value)` and `.Err(error)`. Each branch owns its payload when the payload owns storage. [Memory interface](../std/mem.zh)

`value = result.try();` evaluates a `Res<T, E>` once. It binds the success payload or returns the original error from the enclosing function, whose result must use the same `E`. In a local value, call statement, or function tail, `.try()` can also be a call argument or a method receiver, including inside nested calls. The receiver goes first, then the arguments evaluate left to right. In `write(format(read_once().try()))`, a failed read skips `format`, `write`, and any later arguments. The checker rejects an earlier owned operand that the early return would leave unconsumed. A forwarded mutable receiver can be reused during argument evaluation when the other arguments carry no byte views. Loans passed to the callee still have to be compatible.

Logical expressions preserve short-circuiting with `.try()`, including in return guards and `while` conditions. In `enabled && accept(read_once().try())`, the read runs only when `enabled` is true. With `||`, it runs only when the left side is false.

In a match arm, `.try()` runs only when the arm is selected. On error it returns the original error from the enclosing function. Both compilers support this in single-expression arms of Boolean, `Res<T, E>`, and tagged variant matches at the function tail.

```zen
{Slice} = std.mem

s: Slice<u8> = "hello"
```

**Bootstrap:** `is_valid_utf8(bytes)` accepts a borrowed byte slice and returns a `bool`. It accepts only complete UTF-8 encodings of Unicode scalar values. [Bytes interface](../std/bytes.zh)

**Design:** text storage is bytes. A literal is a static immutable view. `str` is an alias for `Slice<u8>`. An owned, growable `DynVec<u8>` takes an explicit `Alloc`, as in the proposed `DynVec<u8>(alloc, capacity).try()`. `len()` counts bytes. A UTF-8 validation API such as `bytes.utf8().try()` produces a `Utf8` proof for code that needs valid text. Grapheme counting belongs in a library.

**Bootstrap.** Double-quoted and triple-quoted strings produce `Slice<u8>` values over immutable static bytes. Both decode `\\`, `\"`, `\n`, `\r`, `\t`, and `\0`. Triple quotes preserve the whitespace between the delimiters. The slice counts every decoded byte, including embedded zeroes.

## Capabilities, actors, and memory

The [runtime design](runtime-design.md) gives a worked example of byte utilities, borrowed text, an allocator-backed string builder, and an owned buffer sent to a worker.

- **Design:** `std.mem` provides `Slice<T>`, a borrowed immutable range of elements. Byte helpers in `std.bytes` use `Slice<u8>`. The bootstrap recognizes `Slice<u8>` in signatures and `bytes.slice()` on a named local `Vec<u8, N>`. A returned slice can borrow from any slice parameter in the signature. Sema rejects a return that may borrow local storage. Indexing checks the length before loading.
- **Bootstrap:** `buffer.slice().len()` reads the length of a scoped view immediately. A mutable byte vector can also lend its storage as a direct argument to a Zen call with a non-slice result. That borrow starts when the callee is entered, after argument evaluation, and ends when the call returns. [Scoped borrow example](../experiments/ir-to-c/compile_u8_binary.z)
- **Design:** operations that allocate take an explicit `Alloc`; authority starts at the `Env` passed to `main` and flows through explicit capabilities. Neither the allocator nor I/O authority is ambient.
- **Planned actor runtime:** a `receive` handler handles one message synchronously and returns without blocking. I/O completion arrives in another message, not through `async`/`await`. Actors replace iterators with messages and an explicit `Done` variant; per-sender order prevents `Done` from overtaking earlier messages from that sender, but is not a total order across senders. `Ref<A>` and `iso`/`val`/`ref` express the intended transfer model. An actor owns an arena, its children stop with it, and a supervisor can restart an actor that traps. The runtime must define how shutdown, cleanup, and restart interact.
- **Planned stage-3 safety:** `let` reads, `inout` borrows mutably only for the call, and `sink` moves ownership. Check escapes of arena-backed views through returns, storage, captures, and messages. Generation checks are intended to trap on a stale view before dereference; incrementing a counter alone is not a lifetime proof. The grammar does not have these parameter-mode keywords.

## C and C++ interop

**Host bindings.** Declare the private Zen signature in the implementation file, then attach host bindings to that function.

```zen
emit_byte: (byte: u8) bool

ffi.bind(emit_byte, .Posix, c.symbol("host_output.h", "host_emit_byte"))
ffi.bind(emit_byte, .Browser, js.import("./host.js", "emitByte"))
```

Direct emission uses `--host posix` by default. `--host browser` selects `.Browser` independently of `--emit`. Each declaration requires a binding for the selected host. A repeated function and host pair is an error. Sema passes the selected C symbol into IR and reports an unsupported adapter when a JavaScript import is selected. A public Zen function can wrap a private foreign call and expose the library contract in its `.zh` interface. [Memory example](../std/mem.z)

**C ABI.** A read-only slice passes a byte slice or vector as `const uint8_t *` and `size_t`. A mutable slice accepts a named mutable `Vec<u8, N>` and passes its storage and capacity as `uint8_t *` and `size_t`. Both borrow storage for the call. The C emitter includes the selected header and uses a C11 static assertion to check the imported function's type. [File read example](../dev/examples/zen_count_file_byte.z)

The parse probe reads a whole file into a Zen-owned 64-byte vector and passes the filled length to Tree-sitter. The host frees the tree and parser before returning a syntax status. An I/O failure, capacity overflow, or parser setup failure returns `Res.None()`. [Parser fixture](../tests/bootstrap/zen_parse_file.z)

The compiler probe copies CST rows with node kinds, Tree-sitter field roles, parent links, and 32-bit source offsets. The host releases the tree and parser when the binding returns. Zen checks each byte initializer before introducing its name into scope. It checks that a comparison guard's return value has the function's declared type. The checked function carries the ordered instruction list and tail as separate fields. Diagnostics point into the still-live source. [Zen compiler probe](../experiments/ir-to-c/compile_u8_binary.z)

Use C++ classes, namespaces, overloaded functions, and templates in `.cpp` files that include their `.hpp` headers. Give each operation Zen calls a C-compatible declaration in a shared header and a C-linkage wrapper in the `.cpp` file. A wrapper's signature uses supported fixed-arity C ABI types. Return status values for failures and handle C++ exceptions inside the wrapper. Keep C++ objects behind opaque handles, with creation and destruction paired on the C++ side. Document whether the wrapper reads, mutates, retains, or consumes a pointer. A foreign declaration does not prove those behaviors. [C++ language linkage](https://eel.is/c++draft/dcl.link)

For example, [the C++ adapter in the compiler reference](compiler-reference.md#d1-c-and-c-translation-units) exposes `zen_clamp_u32` in `clamp_abi.h`. The Zen declaration names that C symbol. The wrapper chooses the C++ template from `clamp.hpp`.

```zen
clamp: (value: u32, ceiling: u32) u32

ffi.bind(clamp, .Posix, c.symbol("clamp_abi.h", "zen_clamp_u32"))

limit* = (value: u32) u32 {
    clamp(value, 4)
}
```

## Tooling and syntax gaps

`zen build` and `zen test` read a local `Package.z` manifest with standalone static libraries and test targets. Planned tooling includes a canonical formatter for generated ASTs, diagnostic fixes, and `build.z` for custom build steps. Fetching packages requires explicit authority and a hash-pinned lock. Features such as `.or_return(...)`, `self.defer()`, and `b.package(...)` use ordinary calls whose behavior comes from their definitions. [Build design](build-design.md)

| Design-note form | Current grammar / next decision |
| --- | --- |
| `value ?` with `\| pattern => ...` or bare `\| _` | Parses directly. Coverage, variant resolution and branch types are checker rules. |
| `condition ? action` | Planned syntax. The current parser accepts the full arm form. |
| `.Data(bytes)`, `.None`, `.Err(e)` | Leading-dot variants parse in patterns. Construction in expression position is still a design spelling. |
| `User(age = 31)` and `User(..other, age = 31)` | `User(age: 31)` is the current named form. No constructor spread. |
| `[head, ..rest]` | No slice patterns. A bracketed expression is not a pattern. |
| `Conn.receive = (...) { ... }` | No dotted declaration target. Function members can be declared in a type body; receiver registration is not defined by the grammar. |
| Explicit `return` or `if` statements | No dedicated productions. Use block tail expressions and `?` matches for their supported cases. |

Inspiration: Zig for explicit allocation and cleanup, Pony and Erlang/OTP for actors and supervision, ML for sums and exhaustive matching, and Hylo/Vale for the proposed memory model. Actors, rather than Nim-style multisync, are the proposed async boundary.
