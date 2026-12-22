# Zen language reference

[Grammar](../grammar.js) · [Compiler reference](compiler-reference.md)

Zen gives you explicit control over memory and lets you model a value as a group of fields or a choice between cases. This reference covers syntax, current behavior and design sketches. The parser accepts more than either compiler can run. Actors and capability-based I/O are [runtime designs](runtime-design.md).

## Modules, bindings, and functions

Save this as `add.z` and run `./build/zen-relinked --emit=c add.z` after [building Zen](../dev/README.md). The `*` exports the function. The last expression returns its value.

```zen
add* = (a: usize, b: usize) usize { a + b }
```

- A source file contains declarations, selected-name imports and implementation declarations. Select public names with `{Span, make_span} = @pkg.local.spans` or [choose a module at compile time](#choosing-a-module-at-compile-time). Mark exported declarations with `*`. Each import brings only the selected names into scope.
- Declare a mutable local with `name :: Type = value;` or use `name ::= value;` to infer its type. Plain `=` declares an immutable binding or assigns to an existing mutable local. The parser admits identifier, field, and index targets. The checker determines which can be written. Module declarations use `name: Type = value` or `name: Type ::= value` when annotated.
- Local bindings, assignments, and expression statements need `;`. A block can end in a value expression with no semicolon. Nested type and function declarations have no trailing semicolon. For scalars and `void`, use `name: Type = value;` for an explicitly typed immutable local. You can defer initialization with `name: Type;` or `name :: Type;`. Reading a local before its first assignment is an error.
- Use `name*: (parameter: Type) Result` for a public function signature in a `.zh`. Define its body with `name = (parameter: Type) Result { ... }` in `.z`. Parameter names, order, and types must match the header, as must the result type. The `inline` form is available on module declaration values.

**Void.** The reserved word `void` names the unit type and its only value. In `reset* = () void {}`, `()` is the empty parameter list and `void` is the explicit return type. A `void` function can end after its last statement or return `void` explicitly. Empty parentheses are reserved for parameter and argument lists.

**Typed collection literals.** In the self-hosted compiler a record type can define `empty* = () T` and `append* = (self: T, item: E) T`. With that expected type, `[a, b]` constructs `T.empty().append(a).append(b)` in order. The empty literal constructs `T.empty()`. This works in function results and arguments, including `Packages` lists. Existing byte literals still produce a byte slice.

**Project imports.** In a build with `.local("src")`, `{count_lines, count_words} = @pkg.local` finds each public name recursively under `src`. Use `@pkg.local.ascii` to select a directly declared dependency or a specific local file by basename. The external name `@pkg.remote.chart` comes from the target’s `.use(...)` list. Both the aggregate `@pkg.local` and `@pkg.remote.name` require a project build. [Resolution by build mode](build-design.md#named-local-imports) · [Working example](../dev/examples/zen_example/README.md)

**Standard library imports.** Select public names with `{AddressFamily, SocketKind, open_socket} = @pkg.std.sock`. A package build locates the installed standard library and links its implementations. Single-module emission can load the interfaces with `--interfaces DIR`. [Resolution and example](build-design.md#standard-library-imports)

**Standalone imports.** With no interface directory, `@pkg.local.spans` resolves to a sibling `spans.z`. A sibling can select its own `@pkg.std` dependencies. Those names stay private to the sibling. Use interfaces for nested local or remote dependencies. Use one import clause per module. A bare module name is an error even when the file exists. Zen functions and record tags must have distinct generated C names within their respective namespaces. [Two-file record example](../tests/compiler/modules/span_caller.z) · [Standard library client](../tests/compiler/mem_client.z)

**Generated interfaces.** Zen emits exported type declarations and function signatures from the checked source. Use a separate directory when you need to repeat the export.

```sh
mkdir -p build/interfaces
./build/zen --emit=zh tests/compiler/modules/spans.z -o build/interfaces/spans.zh
```

An adjacent `spans.zh` becomes an input on the next invocation. Zen protects that file and any header selected with `--header` from being overwritten, even through another path to the same file. Changing `-o` leaves header discovery active.

Public declarations may refer to exported types. The header carries the imports needed by those declarations. In the bootstrap, `--interfaces DIR` loads each dependency through `DIR/module.zh`, follows header imports, and reports cycles. Each source file or header sees the names it selects directly. An implementation and its own header share one import scope. Declare each imported name once. For example, [ast_types.z](../src/compiler/ast_types.z) selects `{ModuleAst, AstId} = @pkg.local.ast_module`. Zen includes that import in the generated header because the public types use those names. [Signature collection](../src/compiler/signatures.z) · [Build design](build-design.md)

**In-memory interfaces.** With [`--build-mac --memory`](../dev/README.md#compile-and-link-in-one-zen-process), `lib/spans.z` provides `@pkg.local.spans` regardless of its directory or position in the input list. Zen uses the adjacent `lib/spans.zh` if present and otherwise generates an interface in memory. Duplicate module names are errors. Header-only imports resolve through `--interfaces DIR`. [Build states](header-build-states.md)

A generic record can be exported as `Name*<T> = { ... }` and used as a concrete specialization in a public signature. Each specialization resolves field types in the declaration's module and gets the same C type name in its callers. [Typed vector declaration](../src/compiler/storage.zh) · [Typed signature access](../src/compiler/signature_table.z)

An exported tagged variant can be used in a record field, function result, or parameter across a `.zh` boundary. Each case can carry a scalar or a record. An expression match on the variant must cover each case. Record storage in the bootstrap supports explicit-tag variants with byte-copyable payloads and checks discriminants when decoding bytes. [Checked expression cases](../src/compiler/sema.zh) · [Exhaustive writer match](../src/compiler/emit_c.z)

A `.zh` can define an exported generic function with a body. The bootstrap specializes it in the caller using the lexical scope of the header. A function declared beside a generic record can be called as a method when its first parameter is that record or a pointer to it and its type parameters match the receiver in order. For example, `nodes.at(index)` borrows the vector and `nodes.release()` consumes it. [Typed vector methods](../src/compiler/storage.zh)

**Bootstrap.** Mutable locals support scalar types and inferred fixed byte vectors. The declaration fixes the type, and each read uses the value from the most recent declaration or assignment. [Mutable local example](../dev/examples/zen_count_byte.z)

`while(condition, { ... });` is the Boolean loop primitive. It evaluates the condition in the enclosing scope before each iteration and executes the body in a new scope. Assignment to an outer mutable local updates that binding, and a declaration with `::` or `::=` can shadow an outer name inside the body. Iterator `loop` is a library design built on this primitive. [Byte loop example](../dev/examples/zen_count_byte.z)

## Types, constructors, and bounds

```zen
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
- The bootstrap accepts private generic functions such as `identity = <T>(value: T) T { value }`. Calls supply scalar or named record type arguments explicitly, as in `identity<u16>(42)`. Sema checks one concrete function per distinct argument list. Type parameters in `<T: LeftTrait + RightTrait>` can have multiple bounds. The Zen-built compiler specializes imported functions with a trait bound and an explicit concrete receiver, as in [the emission loop](../src/compiler/emission.zh).
- Private record templates can use type parameters in their fields, as in `Cell<T> = { value: T }`. Explicit concrete applications such as `Cell<u8>` produce distinct record types. A generic function can use an instance declared by a concrete application in the same module.

### Traits and receivers

Put methods that belong to a single record beside its fields, as in [ArmSelector](../src/compiler/emit_arm64_select.z).

```zen
Counter* = {
    value*: usize,
    read* = (counter: Ptr<Counter>) usize { counter.value }
}
```

Use a private function for a module-specific operation on an imported type. When callers need a named contract, declare a trait and implement it explicitly. Here is the same counter with a shared read contract.

```zen
ReadTrait*<T> = { read: (value: Ptr<T>) usize }

Counter* = { value*: usize }
Counter.impl(ReadTrait, {
    read* = (counter: Ptr<Counter>) usize { counter.value }
})

answer* = () usize {
    counter = Counter(value: 42);
    counter.read()
}
```

By convention, Zen source uses the `Trait` suffix to distinguish traits from records. In this example, `ReadTrait` declares one unbounded receiver type parameter, `T`. Each method takes its receiver first, by value (`T`), by shared borrow (`Ptr<T>`) or by mutable borrow (`MutPtr<T>`). The type parameter is local to the trait. The receiver variable can have any name.

`Counter.impl(ReadTrait, …)` binds `T` to `Counter` throughout each signature, including return types. The compiler checks the methods and resolves `counter.read()` to a direct call. A bound such as `<B: BackendTrait>` uses the trait name alone.

Built-in scalar types can implement traits as well. The [ASCII interface](../std/ascii.zh) declares `u8.impl(AsciiTrait, { ... })`, and importing `AsciiTrait` makes `byte.is_ascii_digit()` available for a `u8` value. The [implementation](../std/ascii.z) defines the methods with `u8` receivers. A primitive implementation belongs in the module that declares its trait, so an unrelated import cannot silently add methods to every `u8`.

> **Migration from `@Self` (removed).** The old spelling hid two different operations behind one name. In a trait, declare a type parameter and use it in the signatures. In a concrete method, name the record in both the signature and the constructor, for example `Counter(value: 0)`.

- A standalone `.z` can export a record and starred methods inside `Counter.impl(ReadTrait, { ... })`. The bootstrap's `--emit=zh` includes their signatures in the generated interface. [JS example](../src/compiler/emit_js.z)
- In a hand-written `.zh`, declare the public methods in a named implementation such as `Socket.impl(SocketTrait, { ... })`. Define the methods in the matching `.z` block with the same receiver, other parameter types and return type. [Socket interface](../std/sock.zh) · [Socket implementation](../std/sock.z)
- Generated interfaces can use anonymous implementation blocks for methods declared inside records. The compiler also accepts these blocks for private extensions of imported records. Such methods stay in the importing module and can only access fields visible there.
- The bootstrap also accepts a named function in an implementation, as in `FileReader.impl(ByteCounterTrait, { count = count_from_file })`. [Trait header](../dev/examples/zen_count_file_byte.zh) · [File reader implementation](../dev/examples/zen_count_file_byte.z)
- `@meta(ReadTrait).implementations()` takes no arguments. It returns a compile-time `Slice<u8>` containing one name per visible concrete receiver in declaration order, each terminated by a newline. An empty set produces an empty slice. Directly selected imports and local implementations participate. Generic receivers, hidden dependencies and queries inside template bodies are outside the supported subset. [Reflection tests](../tests/compiler/check-implementations.sh)
- `@meta(function).emit(Output.Js)` runs the emitter at compile time and embeds the generated module as a read-only `Slice<u8>`. Reading the slice at runtime does no compilation. The compiler's [backend inventory](compiler-reference.md#output-variants-and-third-party-backends) lists other selectors.
- A concrete record in `.z` can define a method alongside its fields. For example, `Counter = { value: usize, read = (self: Ptr<Counter>) usize { self.value } }` defines `counter.read()`. The first parameter takes the record, `Ptr` to the record, or `MutPtr` to the record. On an exported record in a standalone `.z`, star the methods that belong in its generated interface. Methods declared in an authored `.zh` use the matching `impl` block. [Example](../tests/compiler/zen_control_flow.z)
- A record can hold a `Slice<u8>` from a parameter, static bytes, or another view's field. Calls returning such a record apply the same rule to slice arguments.
- An imported helper such as `write_all* = <W: WriterTrait>(out: W, text: Slice<u8>) Res<void, WriteError> { ... }` accepts `file.write_all(text)`. The compiler infers `W` from the receiver and checks the declared trait. A concrete method takes priority. The helper name must be in scope. Its body resolves other helpers against its own imports. [Lookup tests](../tests/compiler/check-trait-helpers.sh)
- A function in scope that takes `Ptr<T>` or `MutPtr<T>` first and returns a non-slice type can also be called with dot syntax. The receiver can be a matching pointer or a record place that can be borrowed. A `MutPtr<T>` requires a writable place. [Receiver type check](../src/compiler/sema_expr.z)
- A function in scope whose first parameter is `Slice<u8>` can be called as `bytes.function(...)`. The slice is the first argument, with the same borrow rules as a direct call. Built-in slice methods such as `.len()` take precedence. [Operator reader](../src/compiler/sema.z)
- In the Zen-built compiler, `@scope.f()` calls a module function even when a local binding shadows its name.

### Reflection and compile-time evaluation

`@meta` refers to a declaration or the type of a binding. An immutable local such as `info` below names that metadata within its scope. The handle cannot be reassigned, returned or passed as a runtime object. Query results are ordinary Zen values.

```zen
Sky = { width: f32, height: f32, glow: u8 }

label* = (index: usize) Slice<u8> {
    info = @meta(Sky);
    info.field_name(index)
}
```

Here `label(1)` returns `"height"`. The index can come from runtime input. An indexed query evaluates it once and returns an empty slice when out of bounds. Imported records expose only visible fields.

| Subject | Queries |
| --- | --- |
| Type or value | `.name` |
| Record | `.fields()`, `.field_count`, `.field_name(i)`, `.field_type(i)` |
| Function | `.name`, `.parameters()`, `.parameter_count`, `.parameter_name(i)`, `.parameter_type(i)`, `.return_type` |
| Trait | `.name`, `.implementations()` |
| Function with a body | `.ir()`, `.emit(Output.Js)`, `.emit(Output.Js, allocator)` |

The list queries for fields and parameters return one `name: Type` line per entry. Counts are `usize`. The function's `.ir()` returns the versioned `Output.BackendIr` byte stream. The native form `.emit(Output.Js, allocator)` runs the backend on retained, lowered IR at runtime. It accepts any `A: AllocatorTrait` and returns `Res<DynVec<A>>`. Release the vector after use. See [runtime emission](compiler-reference.md#native-runtime-emission) for the import and link steps.

```zen
factorial = (n: usize) usize {
    n == 0 ? 1
    n * factorial(n - 1)
}

answer* = () usize { comptime factorial(5) }
```

`comptime` requires a known result before lowering. The checked evaluator handles pure function calls, recursion, loops, Boolean guards, checked integer arithmetic, byte slices, records and metadata queries. It diagnoses overflow, invalid indexes, runtime inputs and unsupported operations. Host calls, floating-point arithmetic and variant matches are outside the evaluator's current subset. Each request has a [work and depth limit](../src/compiler/sema_checked_body.z) of 100,000 work units and 96 levels. These features use the Zen-built compiler.

### Other supported forms

The [Zen-built compiler fixture](../tests/compiler/zen_linear.z) also exercises these forms.

- A character literal denotes one byte. Constant byte lists such as `['A', 0]` and `[u8, 2]('A', 0)` create immutable `Slice<u8>` values. The fixed form checks the element count.
- A deferred scalar local requires initialization in its declaring scope before use. A nested statement block keeps its effects and discards its final value. Its bindings end at the closing brace.
- Locally declared functions and immediately invoked function literals compile to direct calls. They cannot capture enclosing locals or escape as values.
- `consume value` requires an owning value in a moving context. Subsequent reads of the moved binding are rejected.

**Bootstrap.** Record fields can hold scalars or other records by value. Forward references are allowed. Cycles through record fields are rejected. The C++ bootstrap can borrow a nested record field mutably when each field in the path uses `::` and the root is mutable. Exclusivity is checked at the root record for the call. [Nested record example](../tests/compiler/zen_nested_record.z)

In an exported record, `field*` exposes the field to importing modules. Unstarred fields are accessible within the defining module. Owning fields are private and can be moved independently. Moving or borrowing the whole record requires all its owning fields to be live. Sema requires every owner to be moved or released before leaving scope. An exported `.impl` makes its methods available to callers through the record's interface. [Memory interface](../std/mem.zh)

**Bootstrap.** Each case can carry a scalar or record payload. Constructors use `Type.Tag(value)` or `Type.Empty()`. Match arms use `.Tag(binding)`, `.Tag(_)` to ignore a payload, or `.Empty`. A final `| _ => expression` covers the remaining cases. Bindings are scoped to their arm, and an owning payload must be bound and released or moved. [Tagged variant example](../dev/examples/zen_expr_len.z)

## Expressions and matching

```zen
read_status = (status: Status) u32 {
    status ?
        | Status.Ready(value) => value
        | Status.Closed => 0
}

on_ready = (status: Status) void {
    status ?
        | Status.Ready(value) => report(value)
        | _;
}
```

**Full match.** In `value ? | ...`, the leading bar introduces one or more `| pattern => expression` or `| pattern => { ... }` arms. A full match must cover every case, even when used as a statement. The subject is evaluated once and the first matching arm runs. A final bare `| _` covers all remaining cases and yields `void`. Use `| _ => expression` for a fallback that produces a value or runs code. Arms that continue must agree with the match's result type. An arm that terminates control flow can omit a result.

Patterns can be wildcards, literals, names, qualified or leading-dot variants, or a variant with one nested pattern. The checker resolves binders versus variants and rejects unreachable arms. Wrap a nested full match in an arm block when more outer arms follow it. Parenthesize bitwise `|` in an unbraced arm value. The parser also accepts match-block arguments such as `{ Status.Closed => 0 }` in calls, where `.match` is an ordinary method name.

**Return guard.** Write `condition ? value` on its own line. The condition must be `bool` and is evaluated once. On `true`, evaluate the value and return it from the function. On `false`, continue with the next statement or the final expression. The value must match the function's return type and follows the same ownership and borrow rules as the final expression. An initial `|` after `?` introduces a full match.

```zen
choose_byte = (value: u8, fallback: u8) u8 {
    (value == 0) ? fallback
    value
}
```

Use a block when the return path needs statements. The block runs only when the condition is true. Its locals stay inside the block. End it with an expression matching the function's return type, without a trailing semicolon. In a `void` function, `condition ? void` returns immediately. A guard block without a final expression also returns `void` after its statements run. Put a newline after the closing brace.

```zen
pixel = (x: usize, y: usize) usize {
    forest(x, y) ? { log("hi"); 0x18132f }
    sky(x, y)
}
```

Here a forest pixel logs once and returns `0x18132f`. Other pixels skip the log and return the sky color.

**Pattern return guard.** Write `value ? .Case(payload) => result` and end the guard with a newline. The result can be an expression or a block. The subject is evaluated once. On a match, the payload is available throughout the result and the function returns its value. On a miss, execution continues. The bootstrap supports this form for a payload case with a payload-free fallback, such as `.Some(address)` with `.None`. An owning payload moves into the binding on the return path. [System allocator](../std/mem.z)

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

Binary operators associate left. `+%`, `-%`, and `*%` are wrapping forms in the compiler design. Parenthesize when mixing bitwise operators and shifts rather than assuming C precedence. Identifiers are ASCII letters, digits, and underscores (no leading digit). Literals include decimal integers and fractions, hexadecimal integers, booleans, the unit value `void`, strings (including triple-quoted strings), and character tokens. Escape validity and character byte width are checked beyond lexing. `//` and non-nesting `/* ... */` comments are allowed.

**Numeric types.** The integer types are `u8`, `u16`, `u32`, `u64`, `usize`, `i8`, `i16`, `i32`, `i64`, and `isize`. Integer `+`, `-`, `*`, and signed negation check the result width. Integer division truncates toward zero. A zero divisor traps for `/` and `%`. The signed minimum divided by `-1` traps, and its remainder is zero.

Use decimal literals such as `0.5` for `f32` and `f64`. They round at the type chosen by context. A decimal with no type context defaults to `f64`. Floats support `+`, `-`, `*`, `/`, negation, and scalar comparisons. Float C callers establish the floating-point environment at the ABI boundary. [C floating-point contract](compiler-reference.md#d2-floating-point-c-toolchain)

## Results, traps, and bytes

**Design:** `Res<T>` is an option, not an error channel; `Res<T, E>` can fail. A bare `T` lifts into the successful/present case in a matching result context. An optional function that falls through without a value returns `.None`; this is not a general missing-return rule. Expected failure is data and can propagate through `.try()`; bugs trap, not return an `Err`. The grammar also recognizes `.try(expr)`; the checker must distinguish a replacement error value from a mapper and reject incompatible propagation. Leading-dot cases such as `.Err(...)` are design shorthand, not parsed expressions in this grammar.

**Bootstrap.** Scalar `Res<T>` values use explicit `Res.Some(value)` and `Res.None()` constructors. An untyped constructor takes its type from context, such as an annotated return type. A match uses `.Some(name)` and `.None` arms, and the payload name is scoped to its `.Some` arm. [Byte readers](../std/bytes.z) · [Caller that matches the result](../tests/compiler/zen_primitives.z)

The bootstrap supports records and tagged variants on either side of `Res<T, E>`. Use `Res.Ok(value)` and `Res.Err(error)` where the expected result type is known, and match both `.Ok(value)` and `.Err(error)`. Each branch owns its payload when the payload owns storage. [Memory interface](../std/mem.zh)

Use `Res<void>` for presence alone. Construct `Res.Some(void)` or `Res.None()` and match `.Some(done)` or `.None`. Use `Res<void, E>` when failure carries an error record or variant. Success stores only the tag. A standalone `.try();` continues on success and returns the original error on failure. You can also bind the outcome of a match to a local. Only the selected arm runs.

```zen
Error* = { code*: usize }
check = (n: usize) Res<void, Error> {
    n == 0 ? Res.Err(Error(code: 1))
    Res.Ok(void)
}

check_pair* = (x: usize, y: usize) Res<void, Error> {
    check(x).try();
    check(y)
}

status* = (n: usize) usize {
    code: usize = check(n) ? | .Ok(_) => 0 | .Err(e) => e.code;
    code
}
```

`value = result.try();` evaluates a `Res<T, E>` once. It binds the success payload or returns the original error from the enclosing function, whose result must use the same `E`. In a local value, call statement, or function tail, `.try()` can also be a call argument or a method receiver, including inside nested calls. The receiver goes first, then the arguments evaluate left to right. In `write(format(read_once().try()))`, a failed read skips `format`, `write`, and any later arguments. The checker rejects an earlier owned operand that the early return would leave unconsumed. A forwarded mutable receiver can be reused during argument evaluation when the other arguments carry no byte views. Loans passed to the callee still have to be compatible.

Logical expressions preserve short-circuiting with `.try()`, including in return guards and `while` conditions. In `enabled && accept(read_once().try())`, the read runs only when `enabled` is true. With `||`, it runs only when the left side is false.

In a match arm, `.try()` runs only when the arm is selected. On error it returns the original error from the enclosing function. Both compilers support this in single-expression arms of Boolean, `Res<T, E>`, and tagged variant matches at the function tail.

```zen
greeting* = () Slice<u8> { "hello" }
```

`Slice<u8>` is a built-in borrowed byte view. It requires no import. To check text, select `{is_valid_utf8} = @pkg.std.bytes` and call `is_valid_utf8(bytes)`. The function returns `true` only for complete UTF-8 encodings of Unicode scalar values. [Bytes interface](../std/bytes.zh)

Import `{equal_range} = @pkg.std.bytes` to compare part of a slice with `bytes.equal_range(start, end, expected)`. The end offset is exclusive. A reversed range or an offset outside the slice returns `false`.

Import `{AsciiTrait, parse_decimal} = @pkg.std.ascii` to classify bytes and read numbers. For example, `'F'.ascii_hex_value()` gives `Res.Some(15)` and `'g'.ascii_hex_value()` gives `Res.None()`. The call `bytes.parse_decimal(start, end, limit)` requires at least one digit and checks the inclusive limit before each multiplication and addition. Invalid input and overflow both return `Res.None()`. [ASCII interface](../std/ascii.zh)

Text storage uses bytes. A literal is a static immutable view. An owned, growable byte buffer is a `DynVec<A>`, where `A` is the allocator type. `len()` counts bytes. A proposed UTF-8 validation API would produce a `Utf8` proof for code that needs valid text. Grapheme counting belongs in a library.

A module can bind a quoted or triple-quoted string directly. For example, `greeting* = "Hello"` in `messages.z` exports an immutable `Slice<u8>`. Import it with `{greeting} = @pkg.local.messages` and pass `greeting` as a value. The generated `.zh` preserves the literal. Omit the star for a private constant, as in the [WebGPU stage declarations](../zen-playground/examples/webgpu/gpu.z).

**Bootstrap.** Double-quoted and triple-quoted strings produce `Slice<u8>` values over immutable static bytes. Both decode `\\`, `\"`, `\n`, `\r`, `\t`, and `\0`. Triple quotes preserve the whitespace between the delimiters. The slice counts every decoded byte, including embedded zeroes.

## Capabilities, actors, and memory

[AllocatorTrait<A>](../std/mem.zh) pairs `allocate` with `free`. Implementors exchange an owned `Allocation`. Call `allocate_block<A>(allocator, layout)` to get a `Res<Block<A>>`. The block remembers the allocator that issued it. Its `release()` consumes the block and returns nonempty storage to that allocator. A checked `write` outside the block returns `false` and leaves the bytes unchanged.

A `DynVec<A>` owns a `Block<A>` and tracks the initialized length. Growth returns the old allocation after copying the bytes. If growth fails, the vector keeps its original bytes and capacity.

The caller chooses the allocator when creating a buffer. A generic function in the receiver's interface can infer the allocator from a later parameter. For example, [socket reads](../std/sock.zh) have the following signature.

```zen
read* = <A: AllocatorTrait>(self: Socket, out: MutPtr<DynVec<A>>, limit: usize) bool
```

With `out ::= dyn_vec<Limited>(Limited(limit: 4096))`, the call `socket.read(out, 512)` specializes `read` for `Limited`. The same socket can read into a second buffer with a different allocator. The [JSON reader](../std/json.zh), [I/O helpers](../std/io.zh) and [process argument builder](../std/process.zh) use the same convention. [Two-allocator example](../tests/compiler/allocator_client.z)

An [arena](../std/arena.zh) shares a fixed byte budget across all copies of its allocator. Call `scratch(owner.allocator())` to borrow space from the arena. Once all nonempty blocks have been released, `owner.reset()` reclaims the space for reuse. Call `owner.release()` when finished with the arena.

```zen
{ArenaAllocator} = @pkg.std.arena
{Block, Layout, allocate_block} = @pkg.std.mem

use_scratch = (input: Block<ArenaAllocator>) bool {
    block ::= input;
    ok = block.write(0, "hello");
    block.release();
    ok
}

scratch* = (mem: ArenaAllocator) bool {
    layout = Layout(size: 16, align: 8);
    allocate_block<ArenaAllocator>(mem, layout) ? .Some(block) => use_scratch(block)
    false
}
```

The [runtime design](runtime-design.md) gives a worked example of byte utilities, borrowed text, an allocator-backed string builder, and an owned buffer sent to a worker.

[`OwnedDescriptor`](../std/os.zh) holds a process-local descriptor as a move-only record. `Address.send_descriptor(owner)` consumes it. On success the receiver takes it through `Mailbox.receive_descriptor()`. On failure `.Err(owner)` gives it back to the sender. Sema rejects a second send, close or view after that move. `FileDescriptor` is a copyable raw view, and `adopt_descriptor_unchecked` and `view_unchecked` expose the boundary where the caller must prevent aliases from closing the same OS handle. Mailbox messages carry distinct tags for words, addresses and descriptors. [Handoff checks](../tests/compiler/check-handoff.sh)

[`Reactor<A>`](../std/reactor.zh) watches an actor inbox and application descriptors. It returns `.Message`, `.Ready(slot)`, `.Timeout` or `.Failed` and rotates the first slot examined after a ready event. Set sockets nonblocking before using the `try_*` operations, then retain partial input or output in actor-owned buffers until the next readiness event. The [playground](../zen-playground/server/connection.z) does this with two connection slots per detached actor. Compiler subprocesses still occupy their actor while running.

- Both compilers recognize `Slice<u8>` in signatures and `bytes.slice()` on a named local `Vec<u8, N>`. A returned slice can borrow from any slice parameter in the signature. Sema rejects a return that may borrow local storage. Indexing checks the length before loading.
- Both compilers accept immediate `len()` and simple scalar indexing on a scoped byte view. A scoped view may be passed directly to a Zen function with a non-slice result. The borrow checker rejects an overlapping move or mutable borrow, a mutating index expression, a saved or escaping view and a direct foreign call that could retain the view. An error on a forwarded view points back to where the borrow began. [Shared checks](../tests/compiler/check-scoped-borrows.sh)
- **Bootstrap:** `buffer.slice().len()` reads the length of a scoped view immediately. A mutable byte vector can also lend its storage as a direct argument to a Zen call with a non-slice result. That borrow starts when the callee is entered, after argument evaluation, and ends when the call returns. [Scoped borrow example](../tests/compiler/zen_scoped_borrow.z)
- **Design:** operations that allocate take an explicit `Alloc`; authority starts at the `Env` passed to `main` and flows through explicit capabilities. Neither the allocator nor I/O authority is ambient.
- **Planned actor runtime:** a scheduler runs handlers that process one message and return without blocking. I/O completion arrives in another message, without `async`/`await`. Actors replace iterators with messages and an explicit `Done` variant. `Ref<A>` and `iso`/`val`/`ref` express the intended transfer model. Supervision, child shutdown and restart behavior still need contracts. The current `Actor` starts a detached POSIX thread per actor.
- **Planned stage-3 safety:** `let` reads, `inout` borrows mutably only for the call, and `sink` moves ownership. Check escapes of arena-backed views through returns, storage, captures, and messages. Generation checks are intended to trap on a stale view before dereference; incrementing a counter alone is not a lifetime proof. The grammar does not have these parameter-mode keywords.

## Choosing a module at compile time

The [stdout example](../dev/examples/stdout/main.z) imports the shared `println` API. [std.stdout](../std/stdout.z) selects the implementation at compile time.

```zen
{target, Module} = @pkg.builtin
{platform_println} = provider()

provider = () Module {
    target.os ?
        | .Web => @pkg.std.stdout_web
        | .Windows => @pkg.std.stdout_stdio
        | _ => @pkg.std.stdout_native
}

println = (message: Slice<u8>) bool { platform_println(message) }
```

Zen evaluates the selector before loading interfaces. Web loads the console provider, Windows loads the stdio provider, and macOS and Linux load the descriptor provider. Zen supplies `@pkg.builtin` directly and removes the selector before lowering. [Run the variants](../dev/README.md#run-the-stdout-example).

A `Module` function is a private, pure, zero-argument function in the same file. Its body contains one module path, a `target.os` match or a call to another such function. Every module path must be explicit, including paths in unselected arms. Only the selected calls run and only the chosen interface is loaded. To put the match directly after `{platform_println} =`, import just `{target} = @pkg.builtin`.

The [target flags](compiler-reference.md#target-os-and-foreign-calls) also apply to matches in ordinary function bodies and constants. For example, `target.os ? | .Windows => 2 | _ => 1` becomes a single value before lowering.

## C and C++ interop

**Host bindings.** An `ffi(...)` expression supplies the implementation of a typed declaration. Give the signature inline for a private function.

```zen
put: (byte: u8) usize = ffi(c.symbol("stdio.h", "putchar"))
```

The C emitter checks `putchar`'s `int(int)` signature against the system header. If a library has no header, Zen can generate a C prototype from scalar parameters and a scalar or `void` result. You are responsible for matching the library's ABI and linking it. For a public function, declare the signature once in the paired interface.

```zen
// math.zh
sine*: (x: f32) f32

// math.z
sine = ffi(c.symbol("sinf"))
```

The [POSIX descriptor provider](../std/os_posix.z) uses explicit adapters when the C arguments differ from the Zen signature. These private declarations require a header.

```zen
read_once: (fd: i32, address: usize, length: usize) usize =
    ffi(.Buffer, c.symbol("unistd.h", "read"))
write_once: (fd: i32, bytes: Slice<u8>, start: usize, length: usize) usize =
    ffi(.ByteRange, c.symbol("unistd.h", "write"))
```

`.Buffer` passes a writable address as `void *`. The caller must keep the allocation alive and provide enough space. `.ByteRange` checks the requested range, then passes the selected bytes as a pointer and count. Both accept an `i32` descriptor or a `usize` that fits a C `int`. A native return of `-1` appears as the maximum `usize`.

For a zero-argument binding returning `i32`, `.Load` reads through the non-null pointer returned by a C function, such as Darwin's `__error`. `.Value` reads an integer expression supplied by a C header, such as `errno`. Direct machine-code targets need an addressable symbol and cannot read a C macro.

The [WebGPU shader](../zen-playground/examples/webgpu/shader.z) uses the [standard single-precision math interface](../std/math.zh). Each emitter translates these calls for its output, so JavaScript and WGSL can use different implementations inside one web build.

```zen
{sin, cos} = @pkg.std.math

wave* = (x: f32) f32 { sin(x) + cos(x) }
```

When an implementation depends on the operating system, use an ordinary `target.os` match. Only the selected binding enters the IR.

```zen
{target} = @pkg.builtin

sin: (x: f32) f32 = target.os ?
    | .Web => ffi(gpu.intrinsic("sin"))
    | _ => ffi(c.symbol("math.h", "sinf"))
```

**JavaScript.** The [web stdout provider](../std/stdout_web.z) sends the whole message to the JavaScript console. The [native provider](../std/stdout_native.z) uses Zen's `FileDescriptor` writer.

```zen
console: { log: (message: Slice<u8>) void } = ffi(js.import("console"))

greet* = (quiet: bool, short: bool) void {
    quiet ? void
    short ? { console.log("Hi!"); }
    console.log("Hello, Zen!");
}
```

A one-argument `js.import` names a host namespace. To bind a single function directly, use `log: (message: Slice<u8>) void = ffi(js.import("console", "log"))`. Use `.Object` to describe an opaque instance returned by a call or property. The following example declares the part of the DOM it uses.

```zen
Canvas*: {
    width:: u32,
    clientHeight: u32,
    setAttribute: (name: Slice<u8>, value: Slice<u8>) void
} = ffi(.Object, js.import("HTMLCanvasElement"))

document*: {
    createElement: (name: Slice<u8>) Canvas
} = ffi(js.import("document"))

main* = () void {
    canvas = document.createElement("canvas");
    canvas.width = 800;
    canvas.setAttribute("aria-label", "Scene");
}
```

A single colon declares a readable property. A double colon permits writes. Methods receive the actual JS object as `this`. An instance keeps its identity through Zen record copies. Zen cannot construct it as an ordinary record or read its raw bytes. Use `Res<Canvas>` for a method or getter that can return `null` or `undefined`.

Add `*` to export a namespace or object type. A caller can import `{document} = @pkg.local.dom` and call `document.createElement(...)`. Generated interfaces preserve the members and their types. See [dom.z](../zen-playground/examples/webgpu/dom.z) and [gpu.z](../zen-playground/examples/webgpu/gpu.z).

The following conversions apply at a JS import in either the JS backend or a [web Wasm build](build-design.md#building-a-web-executable).

| Zen declaration | JavaScript host value |
| --- | --- |
| `Slice<u8>` | UTF-8 string |
| `usize` | `bigint` |
| `i32`, `u32` | Range-checked integer `number` |
| `f32`, `f64`, `bool` | `number` or `boolean` |
| Ordinary record argument | Dictionary keyed by field name, recursively |
| Foreign object | The original reference |
| `void` result | Discard the host return value |

Native targets reject JS bindings. Use `target.os` to select a provider at compile time.

**C ABI.** Zen requires a typed declaration for each imported function. It does not parse arbitrary C headers into Zen declarations. The C emitter includes the named header and checks the function signature with C11 `_Generic` and `_Static_assert`. The usual read-only slice ABI passes `const uint8_t *` and `size_t`. A mutable slice accepts a named mutable `Vec<u8, N>` and passes its storage and capacity as `uint8_t *` and `size_t`. Both borrow storage for the call. [File read example](../dev/examples/zen_count_file_byte.z)

The parse probe reads a whole file into a Zen-owned 64-byte vector and passes the filled length to Tree-sitter. The host frees the tree and parser before returning a syntax status. An I/O failure, capacity overflow, or parser setup failure returns `Res.None()`. [Parser fixture](../tests/compiler/zen_parse_file.z)

The host copies CST rows with node kinds, Tree-sitter field roles, parent links, and 32-bit source offsets. It releases the tree and parser before returning. The [AST builder](../src/compiler/ast_module.z) reads the [snapshot](../src/compiler/cst_snapshot.z) and preserves source offsets for semantic diagnostics.

Use C++ classes, namespaces, overloaded functions, and templates in `.cpp` files that include their `.hpp` headers. Give each operation Zen calls a C-compatible declaration in a shared header and a C-linkage wrapper in the `.cpp` file. A wrapper's signature uses supported fixed-arity C ABI types. Return status values for failures and handle C++ exceptions inside the wrapper. Keep C++ objects behind opaque handles, with creation and destruction paired on the C++ side. Document whether the wrapper reads, mutates, retains, or consumes a pointer. A foreign declaration does not prove those behaviors. [C++ language linkage](https://eel.is/c++draft/dcl.link)

For example, [the C++ adapter in the compiler reference](compiler-reference.md#d1-c-and-c-translation-units) exposes `zen_clamp_u32` in `clamp_abi.h`. The Zen declaration names that C symbol. The wrapper chooses the C++ template from `clamp.hpp`.

```zen
clamp: (value: u32, ceiling: u32) u32 = ffi(c.symbol("clamp_abi.h", "zen_clamp_u32"))

limit* = (value: u32) u32 {
    clamp(value, 4)
}
```

## Tooling and syntax gaps

The self-hosted compiler runs typed [build programs](build-design.md#writing-a-build-program). Dependencies may be inline or returned by a helper. The [package resolver](build-design.md#external-sources) handles local sources, Git tags, exact revisions and transitive requirements.


| Design-note form | Current grammar / next decision |
| --- | --- |
| `value ?` with `\| pattern => ...` or bare `\| _` | Parses directly. Coverage, variant resolution and branch types are checker rules. |
| `condition ? action` | A true condition returns the action's value. A false condition continues with the next statement. |
| `.Data(bytes)`, `.None`, `.Err(e)` | Leading-dot variants parse in patterns. Construction in expression position is still a design spelling. |
| `User(age = 31)` and `User(..other, age = 31)` | `User(age: 31)` is the current named form. No constructor spread. |
| `[head, ..rest]` | No slice patterns. A bracketed expression is not a pattern. |
| `Conn.receive = (...) { ... }` | No dotted declaration target. Function members can be declared in a type body; receiver registration is not defined by the grammar. |
| Explicit `return` or `if` statements | No dedicated productions. Use block tail expressions and `?` matches for their supported cases. |

Inspiration: Zig for explicit allocation and cleanup, Pony and Erlang/OTP for actors and supervision, ML for sums and exhaustive matching, and Hylo/Vale for the proposed memory model. Actors, rather than Nim-style multisync, are the proposed async boundary.
