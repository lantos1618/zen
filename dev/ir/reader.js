// Shared decoder for the interpreter and standalone emitters.
const Target = Object.freeze({
    C: "c", TextIr: "ir", Js: "js", Wat: "wat", Wgsl: "wgsl", MacArm64: "mac-arm64", MacObject: "mac-object", BackendIr: "backend-ir"
});
const IR_VERSION = 2;
const Text = Object.freeze({
    parameter: "parameter", integer: "integer", decimal: "decimal", values: "  values:", link: "link",
    exported: "[exported]", specialization: "[specialization ", nested: "[nested]",
    newline: "\n", space: " ", member: ".", comma: ", ", type: ": ", empty: ""
});
const Message = Object.freeze({
    unknownLine: "unknown lowered IR line: ",
    version: "unsupported backend IR version (expected --emit=backend-ir v2)",
    invalidSymbol: "invalid link symbol for ",
    unsupported: (target, op, fn) => target + " does not support " + op + " in " + fn
});
const Pattern = Object.freeze({
    annotation: / \[[^\]]*\]/g,
    opcodeEnd: /[ (]/,
    parameter: /^p\d+$/,
    integer: /^-?\d+$/, decimal: /^\d+\.\d+$/,
    constant: /^const (@s\d+): \[(\d+)\]u8 = "((?:[^"\\]|\\[\da-f]{2})*)"$/,
    metadata: /^(backend-ir|link|tags) (\w+)(?: (\w+))?$/,
    type: /^type (t\d+) = (.+)$/,
    declaration: /^(extern )?fn (f\d+) (\w+)\((.*?)\) -> (\S+)/,
    owner: / \[owner (t\d+)\]/,
    symbol: / = c\.symbol\((?:"[^"]+", )?"([^"]+)"\)$/,
    value: /^    (v\d+): (.+?) = (.+)$/,
    instruction: /^  (s\d+): (.+)$/,
    entry: /^  entry (s\d+)$/,
    arm: /^    (?:case )?(ok|err|\d+(?:, \d+)*)(?: bind (\w+@\d+): (\S+))? -> return (v\d+)$/,
    linkSymbol: /^[_a-zA-Z]\w*$/
});

function opcode(operation) {
    const name = operation.split(Pattern.opcodeEnd, 1)[0];
    if (Pattern.parameter.test(name)) return Text.parameter;
    if (Pattern.decimal.test(name)) return Text.decimal;
    return Pattern.integer.test(name) ? Text.integer : name;
}

function readModule(text) {
    const constants = new Map();
    const types = new Map();
    const functions = new Map();
    const names = new Map();
    const symbols = new Map(), tags = new Map();
    let current, step, version;
    for (const line of text.split(Text.newline)) {
        if (!line || line === Text.values) continue;
        const constant = Pattern.constant.exec(line);
        if (constant) {
            const [, id, length, text] = constant;
            const decoded = text.replace(/\\([\da-f]{2})/g, (_, hex) => String.fromCharCode(parseInt(hex, 16)));
            if (constants.has(id) || decoded.length !== Number(length)) throw new Error("invalid IR constant " + id);
            constants.set(id, Uint8Array.from(decoded, c => c.charCodeAt(0)));
            continue;
        }
        const metadata = Pattern.metadata.exec(line);
        if (metadata) {
            const [, kind, id, value] = metadata;
            if (kind === Target.BackendIr) version = Number(id);
            else if (kind === Text.link) symbols.set(id, value);
            else tags.set(id, Number(value));
            continue;
        }
        const type = Pattern.type.exec(line);
        if (type) {
            types.set(type[1], type[2]);
            continue;
        }
        const declaration = Pattern.declaration.exec(line);
        if (declaration) {
            const [, external, id, name] = declaration;
            const owner = Pattern.owner.exec(line)?.[1];
            const qualified = owner ? types.get(owner).split(Text.space)[1] + Text.member + name : name;
            const symbol = Pattern.symbol.exec(line)?.[1];
            const parameters = declaration[4] ? declaration[4].split(Text.comma).map(p => p.split(Text.type)[1]) : [];
            current = { name: qualified, external: Boolean(external), symbol, parameters, result: declaration[5],
                exported: line.includes(Text.exported), values: new Map(), steps: new Map() };
            functions.set(id, current);
            if (!external && !line.includes(Text.specialization) && !line.includes(Text.nested)) names.set(qualified, id);
            continue;
        }
        const value = Pattern.value.exec(line);
        if (value) {
            const operation = value[3].replace(Pattern.annotation, Text.empty);
            if (operation.startsWith("slice ") && !constants.has(operation.slice(6))) throw new Error("unknown IR constant " + operation);
            current.values.set(value[1], { type: value[2], operation, opcode: opcode(operation),
                plan: value[3].match(Pattern.annotation) ?? [] });
            continue;
        }
        const instruction = Pattern.instruction.exec(line);
        if (instruction) {
            step = { operation: instruction[2], opcode: opcode(instruction[2]), arms: new Map() };
            current.steps.set(instruction[1], step);
            continue;
        }
        const entry = Pattern.entry.exec(line);
        if (entry) { current.entry = entry[1]; continue; }
        const arm = Pattern.arm.exec(line);
        if (arm) {
            for (const tag of arm[1].split(Text.comma)) step.arms.set(tag, { binding: arm[2], type: arm[3], result: arm[4] });
            continue;
        }
        throw new Error(Message.unknownLine + line);
    }
    for (const [id, fn] of functions) fn.link = fn.symbol ?? symbols.get(id);
    return { version, constants, types, functions, names, tags };
}

function emitModule(text, backend) {
    const module = readModule(text);
    if (module.version !== IR_VERSION || backend.version !== module.version) {
        throw new Error(Message.version);
    }
    for (const fn of module.functions.values()) {
        if (!Pattern.linkSymbol.test(fn.link ?? Text.empty)) throw new Error(Message.invalidSymbol + fn.name);
        for (const nodes of [fn.values, fn.steps]) {
            for (const node of nodes.values()) {
                if (!backend.operations.has(node.opcode)) {
                    throw new Error(Message.unsupported(backend.target, node.opcode, fn.name));
                }
            }
        }
    }
    return backend.emit(module);
}

module.exports = { Target, readModule, emitModule };
