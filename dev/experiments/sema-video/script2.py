"""Narration v2: built around one idea, told against the code and a growing tree."""

BEATS = [
    ("intro", [
        "Here's a tiny Zen program.",
        "A record, Header. A function, decode_header, that builds a Header from three bytes. And a helper, join_be, that it calls.",
        "Before any of this becomes machine code, the compiler has to answer two questions about every piece of it.",
        "What does this name refer to? And what type is this value?",
        "That's semantic analysis. And nearly everything about how Zen's sema is built comes down to one rule: only ask a question once its answer already exists.",
    ]),
    ("tree", [
        "First, the parser turns the text into a tree.",
        "The body of decode_header has two parts: a let, and a final expression, which becomes the return value.",
        "The let binds length to a call: join_be of b1 and b2.",
        "The tail builds a Header, with kind set to b0, and length set to length.",
        "read_ast stores these nodes in a flat list, children before parents. So b1 is e0, b2 is e1, the call is e2, then b0, length, and last of all the Header constructor, e5.",
    ]),
    ("span", [
        "Every node remembers exactly where it came from: a span, two byte offsets into the file.",
        "This b1 is bytes 117 to 119. Hold on to that. It's how errors find their way home later.",
        "But that's all the tree knows. It has no idea that b1 is a parameter, or that it's a u8.",
    ]),
    ("records", [
        "Now sema. And it doesn't start with decode_header. It starts with records.",
        "Header's fields get checked first. kind is a u8. length is a u16.",
        "Why first? Because signatures mention Header. When sema reads a signature, Header already has to mean something.",
    ]),
    ("signatures", [
        "Next, every function signature, and no bodies at all.",
        "decode_header takes three u8s and returns a Header.",
        "join_be takes two u8s and returns a u16.",
        "Notice that join_be is written below decode_header. That doesn't matter. Its signature is known before any body is opened.",
        "The bodies stay in the fog for now. Sema knows what each function promises, but not yet whether it keeps that promise.",
    ]),
    ("bind", [
        "Now the bodies, one at a time. Sema opens a scope for decode_header, and the parameters go in.",
        "b0, b1, and b2. Each one a u8, taken straight from the signature.",
        "Then it walks the tree in the same order it was stored: children first.",
    ]),
    ("walk", [
        "e0 is b1. Sema looks it up in the scope, and finds the parameter. Type: u8.",
        "e1 is b2. Also a parameter. Also a u8.",
        "e2 is the call. join_be isn't a local, and it isn't a record, so sema looks in the function table. And there it is, already known.",
        "Two arguments expected, two given. Both u8, just what the signature asks for. So the call has the type join_be promised: u16.",
        "And this is why children come first. By the time sema reaches the call, its arguments already have types.",
    ]),
    ("let", [
        "The let is done, so length enters the scope.",
        "Not as a copy. As a pointer back to e2. Its type is u16.",
    ]),
    ("tail", [
        "Now the tail. e3, b0, is a parameter: u8. e4, length, finds the binding we just made: u16.",
        "e5 is Header. That name is a record, so each named argument gets matched to its field.",
        "kind wants a u8, and gets a u8. length wants a u16, and gets a u16.",
        "So e5 is a Header. The function promised to return a Header. The body keeps its promise.",
    ]),
    ("frozen", [
        "Every node is now frozen with three things: its span, its type, and what it resolved to.",
        "Ownership gets checked over that body, and then sema moves on to join_be.",
    ]),
    ("ir", [
        "Only once the whole file checks does Zen lower it to IR. And here, the names disappear.",
        "The parameters become registers: r0, r1, and r2. The call becomes r3.",
        "And length doesn't get a register at all. It was only ever a pointer to e2, so it simply is r3.",
        "The Header is built from r0 and r3, and returned. That's real output from the compiler.",
    ]),
    ("error", [
        "Now let's break it. Pass b1 as the length.",
        "The walk goes exactly as before, until e4. Now e4 is b1, a u8.",
        "But the length field wants a u16. The check fails, and sema throws a diagnostic: an error code, and the span of the node it was looking at.",
        "Bytes 155 to 157. The driver prints those offsets, the message, and the source text they cover.",
        "Sema never goes looking for where the error is. It just hands back the span the parser attached. And since the first error ends the check, join_be's body is never even opened.",
    ]),
    ("rule", [
        "So, step back.",
        "Records before signatures, because signatures name records.",
        "Signatures before bodies, because bodies call functions.",
        "Children before parents, because a call needs its arguments' types.",
        "Every question is asked after its answer exists.",
    ]),
    ("proposal", [
        "Now, a proposal. Everything from here on is design. It's not what the compiler does today.",
        "Right now the grammar accepts @meta, but the bootstrap rejects it: outside the bootstrap subset.",
    ]),
    ("meta_source", [
        "Keep the same example. Keep decode_header's signature. But don't write the body.",
        "Instead: @meta of Header, dot decoder, big endian. Ask a generator to write the body for us.",
    ]),
    ("meta_when", [
        "So when should the generator run? Use the same rule.",
        "The generator reads Header's fields, and the signature it has to fill. So it must run after those are checked.",
        "And what it produces is a body. So it must run before bodies are checked.",
        "There's exactly one gap like that: after signatures and native bindings, right before the body loop.",
    ]),
    ("meta_reads", [
        "So what can it see? Exactly what sema already knows.",
        "Header's fields, their types, and their order.",
        "The signature: three u8s in, a Header out. And the other signatures, like join_be.",
        "What it can't see is any checked body, because none exist yet.",
    ]),
    ("meta_writes", [
        "Now it writes. kind is one byte, so kind comes from b0.",
        "length is a big-endian u16, so length comes from join_be of b1 and b2.",
        "That's the same tree we built by hand.",
        "Except for one thing. These nodes were never parsed from text, so they have no bytes of their own. No span.",
        "So each generated node borrows one: the span of the field that caused it. And it remembers the @meta call as a related location.",
    ]),
    ("meta_check", [
        "Then sema checks it exactly like any other body. Same scope, same walk, same lookups, same field checks.",
        "The generator isn't trusted. It's just another source of syntax. And the IR comes out identical.",
    ]),
    ("meta_error", [
        "And here's why the borrowed spans matter. Say someone widens length to a u32, but the generator still emits a two-byte read.",
        "The walk reaches e4: a u16, where a u32 is needed. The same check fails, in the same place in sema.",
        "But now the span leads back along the thread, to the length field itself. And the @meta call comes along as the related location.",
        "Today a diagnostic holds just one span. So that related location is the new part.",
    ]),
    ("meta_close", [
        "So @meta doesn't need a new kind of checking.",
        "It needs one new step, in the one place the ordering rule allows. And one new field, an origin, so errors still find their way home.",
    ]),
]
