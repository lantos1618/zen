# Zen showcase: transcript

Video: [zen-showcase.mp4](zen-showcase.mp4) · 7:37 · 1080p60

The video has no voice. Each chapter opens on a title card, then narration lines appear one at a time at the bottom of the screen. Below are those lines in order, with the code and labels shown on screen. The tag after each chapter title is the status pill shown in the corner.

---

## Opening

**On screen:** `tag_flags* = (tag: u8) u8 { tag & 0x1f }`, with labels: *exported* (`*`), *one byte in* (`(tag: u8)`), *one byte out* (`u8`), *keep the low five bits* (`tag & 0x1f`).

The line then drops through the stages *source → checked IR → C* (via *parse · check · lower*, then *emit*):

```text
fn tag_flags(r0: u8) -> u8, exported
  r1: u8 = and r0, 31
  return r1
```

```c
uint8_t zen_tag_flags(uint8_t r0) {
    return (uint8_t)(r0 & 31);
}
```

The constant `0x1f` is highlighted in the source, then as `31` in the IR and in the C.

> Every stage is plain text you can read, diff, and test.
>
> The output is the C you'd have written by hand.

**Title card:** **Zen**, *a language that keeps the costs on the page*. *Ten design choices, and the reason for each.*

---

## 1 · Nothing is ambient · *designed*

**On screen:** `main* = (env: Env) Res<(), NetErr> {`

> Authority starts at main, as a value. Nothing is global.

An `env` box exposes four ports: `mem`, `net`, `out`, `threads`. Three call cards sit beside it:
`Buf.fixed(env.mem, 64 * 1024)` (wired to `mem`), `env.net.connect(addr)` (wired to `net`), and `work(line: Slice<u8>) LineResult` (no wires).

> To allocate, you need the memory capability. To touch the network, you need net.

Under `work`: *can't allocate · can't do I/O · can't start a thread*

> No capability in the signature means it can't do any of those things.
>
> So the signature lists everything a call can touch. A test just passes in less.

---

## 2 · Allocation you can see · *designed*

**On screen:**

```zen
buf = Buf.fixed(env.mem, 64 * 1024).try();
text = DynVec<u8>(alloc, 256).try();
```

> If a call allocates, it takes an allocator. There is no hidden malloc.

`allocate` forks two ways: a new block, or `.Err(NoMem)`, *returned to the caller as a value*.

> Running out of memory is an ordinary error, written in the type.

Three allocators:
- *scratch arena*: freed all at once. Its blocks vanish together on `reset()`.
- *transfer allocator*: for data that moves between actors. A message hops from one actor to another.
- *fixed buffer*: a hard cap you chose. It fills, then returns `.Err(NoMem)`.

> You choose the allocator by how long the data must live.

---

## 3 · Cases you can't forget · *runs today*

**On screen:**

```zen
Expr =
    | Name(Span)
    | Missing

expr_len = (expr: Expr) usize {
    expr ?
        | .Name(span) => span.end - span.begin
        | .Missing => 0
}
```

> An Expr is either a Name or Missing. Never both, never neither.

Each match arm connects to its case tile.

> The match covers both cases, so it compiles.

The `.Missing` arm is struck out, and the *Missing* tile turns red:
`error: expected one payload pattern and one empty pattern`

> Leave a case out and today's compiler rejects it.
>
> Add a case later, and every match that needs updating stops compiling.

The C the bootstrap compiler emits (`build/expr-len.c`):

```c
struct zen_record_Span {
    size_t field_begin;
    size_t field_end;
};
struct zen_variant_Expr { _Bool present; struct zen_record_Span value; };
```

> The sum compiles to a flag and a payload, the struct you'd write by hand.

---

## 4 · Failures are values. Bugs stop. · *runs today*

The screen splits into two columns: **expected failure** and **broken invariant**.

**Left column:** `count_file_byte* = (fd: usize, needle: u8) Res<usize>`, then `.Some(count)` or `.None()`. *The caller decides.*

> A read that can fail says so in its type. The caller handles it or passes it up with .try().

**Right column:** `span.end - span.begin`, which compiles to:

```c
size_t zenrt_sub_usize(size_t left,
                      size_t right) {
    if (left < right) abort();
    return left - right;
}
```

`end = 3, begin = 5` → **trap**

> Unsigned underflow doesn't become a huge number. It stops right where the bug is.
>
> A wrong answer that keeps running is worse than a crash you can find.

**On screen:** `h = (h ^ b) *% 0x100000001b3   // wrapping multiply`

> When you want wraparound, as in a hash, it's a different operator, so you never get it by accident.

---

## 5 · Views can't outlive their bytes · *runs today*

**On screen:**

```zen
bad = () Slice<u8> {
    bytes = Vec<u8, 1>(0xab);
    forward(bytes.slice())
}
```

A stack diagram shows the frame `bad()` holding `bytes` (`ab`), with a `ptr, len` view pointing at it.

> A slice is just a pointer and a length. Making one allocates nothing.
>
> Now bad returns that view, and its frame goes away.

The frame pops off the stack, and the view turns red: *points at nothing*.
`error: cannot return a slice that may borrow a local Vec`

> So it doesn't get that far. Today's compiler follows where each view points and rejects this.
>
> No garbage collector, no reference counts, and no use-after-free.

---

## 6 · Concurrency by message · *planned*

A reader, four workers with three-slot mailboxes, and an aggregator. Messages flow from reader to workers to aggregator.

> Each actor owns its state and handles one message at a time. Mailboxes are bounded.
>
> Sending moves the message. Nothing is shared, so there's nothing to race on.

Worker 2 is busy, and its mailbox fills. The next send bounces back to the reader: `.Err(.Full)`

> A full mailbox says so, and hands the message back. The sender decides what to do next.
>
> There's no async/await split: when I/O finishes, that's just another message.

Worker 3 traps, and a supervisor restarts it.

> If an actor traps, its supervisor restarts it. That's the Erlang idea.

---

## 7 · Laws: checked, not just tested · *proposed*

**On screen:**

```zen
doors_interlocked = law(LawId.DoorsInterlocked)
    .for_all((moves: Expr<Slice<Move>>) Predicate {
        state = replay.call(start, moves);
        state.inner_open.eq(false)
            .or(state.outer_open.eq(false))
    })
```

> An airlock rule: whatever moves you make, at least one door stays closed.

*moves: ToggleInner · ToggleOuter · MoveCrate · QuickCycle*

> The checker searches outward from the start, one move at a time.

The graph grows: start → (ToggleInner) inner open; start → (ToggleOuter) outer open. *QuickCycle and MoveCrate land on states it has already seen.* Then from inner open → (QuickCycle) **both doors open**.

`Refuted([ToggleInner, QuickCycle])`, and a token replays the path.

> It returns the shortest sequence of moves that breaks the rule, ready to replay.
>
> A test checks the inputs you thought of. A law covers every state the game can reach.

*fix: QuickCycle closes the inner door first.* QuickCycle now lands on a state already seen, and the result reads `Proven`.

---

## 8 · Meta: code that knows its types · *runs today → syntax today → design sketch*

**On screen:**

```zen
ByteCounter* = {
    count = (self: @Self, needle: u8) Res<usize>
}
```

> A trait is a struct of signatures. @Self stands for whichever record implements it.

```zen
FileReader = { fd: usize }
FileReader.impl(ByteCounter, {
    count = count_from_file,
})
```

> FileReader says it implements ByteCounter, and names the function that does it.

In the *required* signature, `@Self` becomes `FileReader`. It's checked part by part against the *provided* one:
`count = (self: FileReader, needle: u8) Res<usize>`
`count_from_file = (self: FileReader, needle: u8) Res<usize>`

> The checker substitutes FileReader for @Self and checks every signature the trait requires.
>
> Inside the module, FileReader.count(...) is a plain direct call: no vtable, no lookup.

**Pill changes to *syntax today*.** A table of source forms and what the parser reads them as:

| Source | Parsed as | Meaning |
| --- | --- | --- |
| `@Self` | `self_type` | runs today: traits |
| `@meta(value)` | `meta_expression` | reflect on a value |
| `@meta(name: Type)` | `meta_expression · typed_meta_argument` | reflect on a typed name |
| `@scope` | `scope_expression` | the enclosing scope |

> The parser already reads reflection and scope access, and @Self works today.
>
> So what does a meta function look like?

**Pill changes to *design sketch*.**

```zen
(n: N) {
    kind(n) ?
        | Struct(s) => ...
        | Fn(f) => ...
}
```

> A meta function takes a piece of your program, n, as an ordinary value.

From *your program*, `Span = { begin: usize, end: usize, }` flows in as `n = Span`. `kind(n)` gives `Struct`, the `Struct(s)` arm lights up, and `s` takes the fields: `s: begin: usize, end: usize`.

> kind(n) is a sum, so you take it apart with an ordinary match. A struct arrives as Struct(s), fields and all.

An arrow runs from the struct arm into `Span`, and a new member slides in, marked *injected*: `len = span_len,` (placeholder syntax).

> And it can inject into n. Here the struct arm adds a member to Span.

`make_span = (begin: usize, end: usize) Span` flows in as `n = make_span`. `kind(n)` gives `Fn`, the `Fn(f)` arm lights up, and `f` takes the signature: `f: (begin: usize, end: usize) Span`.

> A function arrives as Fn(f), with its signature to read or extend.
>
> Meta is ordinary Zen code that reads the program, and can add to it.

---

## 9 · Packages are Zen too · *runs today*

**On screen (Package.z):**

```zen
spans = StaticLibrary(source: "modules/spans.z")
check_spans = Test(
    source: "modules/span_caller.z",
    dependencies: [spans],
    harness: "check-package-link.c"
)
```

> The manifest is ordinary Zen calls: a library, and a test that depends on it.

**spans.z:**

```zen
Span* = { begin: usize, end: usize }

make_span* = (begin: usize, end: usize) Span {
    Span(begin: begin, end: end)
}
```

> A * marks what a module exports. Everything else stays private.

**span_caller.z:**

```zen
{Span, make_span} = spans

import_span_begin* = (begin: usize, end: usize) usize {
    make_span(begin, end).begin
}
```

> An import selects names. Only the names you pick come into scope.

`{low_four} = masks` produces `error: imported module has no exported name: low_four`

`zen --emit=zh spans.z` writes **spans.zh**:

```zen
Span* = { begin: usize, end: usize }

make_span* = (begin: usize, end: usize) Span
```

> The compiler writes the public interface. Callers compile against spans.zh, not the source.

The build graph is drawn: spans.z → spans.zh and spans.o; spans.zh + caller.z → caller.o; spans.o → libspans.a; caller.o + libspans.a → link and run.

> zen build resolves this graph, rejects unknown names and cycles, then compiles and links it.
>
> caller.o leaves zen_make_span unresolved, and the archive supplies it at link time.

*next: build.z steps, and a lock that pins content hashes*

---

## 10 · One IR, many backends · *runs today*

A ribbon across the top lights up stage by stage: **source → CST → Ast → CheckedAst → Ir → C · run · asm**

**On screen:** `tag_flags* = (tag: u8) u8 { tag & 0x1f }`

> Tree-sitter parses the text into a concrete syntax tree.

The tokens fly out of the source into a tree labeled with the grammar's node names: `declaration` → `declaration_name` (`tag_flags`, `*`) and `function` → `parameters` → `parameter` (`tag`, `u8`), the return type `u8`, and `block` → `binary_expression` (`tag`, `&`, `0x1f`).

> Normalizing keeps the meaning and drops the punctuation: that's the Ast.

Types attach: `binary_expression : u8`, `tag : u8`, `0x1f` *fits u8*.

> The checker resolves every name and type. 0x1f fits in a u8, so the AND stays a u8.

```text
fn tag_flags(r0: u8) -> u8, exported
  r1: u8 = and r0, 31
  return r1
```

> Lowering gives the IR: typed, validated, then frozen. Registers are plain variables, not SSA.

The IR forks three ways:
- **write_c → C** (*runs today*): `uint8_t zen_tag_flags(uint8_t r0) { return (uint8_t)(r0 & 31); }`
- **run → reference interpreter** (*designed*): `Returned(value)` or `Trapped`
- **lower · alloc · write → arm64 assembly** (*designed*). Shown with the worked example `b = a + 2` from compiler reference §0.4:

```asm
movz x9, #40
mov x19, x9
mov x9, x19
movz x10, #2
add x9, x9, x10
mov x19, x9
mov x0, x19
```

> C works today: every IR register becomes one C local.
>
> The native path gives each register one home and writes arm64 directly. That part is designed, not built.
>
> No optimizer on purpose: plain output you can audit, with every stage checked before the next.

---

## Closing

Where the ideas come from, each with a line drawn into **Zen**:

| Source | Idea |
| --- | --- |
| Zig | allocators you pass in |
| ML | sums and exhaustive matches |
| Pony · Erlang/OTP | actors and supervision |
| Hylo · Vale | views without a garbage collector |
| SwiftPM · Zig build | packages, targets, and build steps |

**Zen**, *keep the costs on the page*. `docs/language-reference.md`
