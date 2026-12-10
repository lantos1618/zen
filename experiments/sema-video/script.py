"""Narration for the Zen sema explainer.

Each beat is a list of sentences. The renderer keys animation to the start
time of each sentence, so keep one idea per sentence.
"""

BEATS = [
    # ---------------- Part 1: current compiler ----------------
    ("intro", [
        "Here is a small Zen file.",
        "A record called Header, a function decode_header that builds one from three bytes, and a helper, join_be, defined below it.",
        "Let's follow decode_header through the bootstrap compiler, in the order the code actually runs: parse, then sema, then typed IR.",
    ]),
    ("parse", [
        "First, the parser.",
        "Tree-sitter builds a syntax tree, and read_ast flattens each function body into a list of expressions, in post-order: arguments before the call that uses them.",
        "So b1 is e0, and b2 is e1.",
        "The call to join_be is e2.",
        "Then the tail: b0 is e3, length is e4, and the Header constructor comes last, as e5.",
    ]),
    ("parse_knows", [
        "Every entry carries a span: a pair of byte offsets into the source.",
        "And that's all the AST has.",
        "b1 is bytes 117 to 119. Nothing yet says it's a parameter, or that it's a u8.",
    ]),
    ("records", [
        "Now the check function in sema.cpp. It runs in a fixed order.",
        "After imports come records.",
        "check_records registers the name Header first, then resolves each field annotation.",
        "kind is a u8. length is a u16.",
        "That is now checked data, stored in the module's record table.",
    ]),
    ("signatures", [
        "Next, every function signature, before any body is read.",
        "The comment in the code gives the reason: so forward calls can resolve.",
        "decode_header becomes function 0. Three u8 parameters, returning Header.",
        "join_be becomes function 1. Two u8s, returning u16.",
        "Its body is further down and hasn't been looked at, but its signature is already in the table.",
    ]),
    ("bind", [
        "After traits, implementations and native bindings, the body loop starts, one function at a time.",
        "A BodyChecker opens a scope and binds the parameters.",
        "b0, b1 and b2 become parameter references 0, 1 and 2, each typed u8, straight from the signature.",
    ]),
    ("walk", [
        "check_through walks the expression list in id order.",
        "e0 is the name b1. check_name searches the scopes, innermost first, and finds parameter 1: a u8.",
        "e1, b2, is parameter 2.",
        "e2 is a call. join_be isn't a local, and it isn't a record, so it's looked up in the function table: function 1.",
        "Sema reads only the signature. Two arguments expected, two given, both u8.",
        "So the call's type is the declared result: u16.",
    ]),
    ("let", [
        "That finishes the initializer, so check_let binds the name length in the current scope.",
        "It doesn't copy anything. It's a reference to expression e2, typed u16.",
    ]),
    ("tail", [
        "Now the tail, which is the return value.",
        "e3, b0, is parameter 0. e4, length, finds the local we just bound.",
        "e5 is Header, called like a function. The name matches a record, so check_record takes over.",
        "Each named argument is matched to its field, and constrain checks the argument against the field type.",
        "kind wants a u8, and e3 is a u8. length wants a u16, and e4 is a u16.",
        "The constructor's type is Header, which matches the declared result, so check_return passes.",
    ]),
    ("freeze", [
        "When the walk finishes, each pending expression is frozen into a checked expression: its span, its type, and what it resolved to.",
        "Then check_ownership runs over that checked body, and the loop moves on to join_be.",
    ]),
    ("ir", [
        "Only after the whole module checks does the driver lower it to IR.",
        "Names are gone. The parameters are registers r0, r1 and r2.",
        "The call to join_be gets r3.",
        "And length gets no register at all. It was a reference to e2, so it lowers to r3.",
        "The record is built from r0 and r3, and returned.",
    ]),
    ("error", [
        "Now break it. Pass b1 as the length.",
        "Everything replays the same, until e4.",
        "Now e4 is parameter 1, a u8.",
        "check_record calls constrain on e4 with u16. The types differ, so it throws a Diagnostic: an error code, and e4's span. Bytes 155 to 157.",
    ]),
    ("report", [
        "check catches it and returns it, so join_be's body is never checked.",
        "The driver prints the file name, those offsets, the message, and the source text inside the span.",
        "That's how it knows where to point. The span was attached at parse time, and a failing check reports the span of the expression it was looking at.",
    ]),
    ("recap", [
        "So, pass by pass.",
        "The AST knows shape and spans.",
        "Records know field types.",
        "Signatures know every function's inputs and output, and nothing about bodies.",
        "The body checker knows what every name means, and every expression's type.",
        "Ownership checks that body. And IR knows only registers.",
    ]),
    # ---------------- Part 2: the @meta proposal ----------------
    ("proposal", [
        "Now the proposal. From here on, this is design, not compiler behavior.",
        "Today the parser accepts @meta, but the bootstrap's AST reader rejects it: expression is outside the bootstrap subset.",
    ]),
    ("meta_source", [
        "Same example.",
        "Keep the declared signature, and drop the hand-written body.",
        "Instead, decode_header is @meta of Header, dot decoder, big endian. A generator, asked to supply the body.",
    ]),
    ("meta_slot", [
        "Where would it run? Look at the order again.",
        "Once signatures, traits and natives are done, everything a generator needs to read has been checked, and no body has been looked at yet.",
        "That's the slot. Expand @meta right before the body loop.",
    ]),
    ("meta_reads", [
        "The generator gets a read-only view of checked data.",
        "The Header record: its field names, types, and order.",
        "The signature it has to satisfy: three u8 parameters, returning Header.",
        "And the visible function signatures, like join_be.",
        "What it can't see is any checked body, because none exist yet. Or ownership results, or IR.",
    ]),
    ("meta_writes", [
        "It writes ordinary body syntax.",
        "kind is one byte, so kind comes from b0.",
        "length is a big-endian u16, so length is join_be of b1 and b2.",
        "That's the same six expressions we traced by hand.",
        "The new part is the spans. Generated nodes have no bytes of their own, so each one carries the span of the field it came from, plus the @meta call as a related location.",
    ]),
    ("meta_check", [
        "Then nothing special happens. That's the point.",
        "The same BodyChecker binds the parameters, walks e0 to e5, finds join_be in the function table, and constrains each argument against its field.",
        "The generator isn't trusted. And lowering produces the same IR as before.",
    ]),
    ("meta_error", [
        "And errors. Say someone widens length to u32, but the generator still emits the two-byte read.",
        "constrain on e4 wants a u32 and finds a u16. Same throw as before.",
        "But e4's span is now its origin, so the message points at the length field, with the @meta call as the related location.",
        "Today a Diagnostic holds one span, so that related location is new.",
    ]),
    ("meta_recap", [
        "So the proposal adds one step and one field.",
        "A step between signatures and bodies, where a generator reads checked declarations and returns body syntax.",
        "And an origin on every generated node, so the checks we already have can still point at real source.",
    ]),
]
