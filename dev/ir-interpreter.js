// Executes the verified IR dump on the 64-bit bootstrap target.
const integerLimits = { u8: 255n, u16: 65535n, usize: (1n << 64n) - 1n };
const annotation = / \[[^\]]*\]/g;

function readModule(text) {
    const functions = new Map();
    const names = new Map();
    let current, step;
    for (const line of text.split("\n")) {
        const declaration = /^(extern )?fn (f\d+) (\w+)\(/.exec(line);
        if (declaration) {
            const [, external, id, name] = declaration;
            const symbol = / = c\.symbol\("[^"]+", "([^"]+)"\)$/.exec(line)?.[1];
            current = { name, external, symbol, values: new Map(), steps: new Map() };
            functions.set(id, current);
            if (!external && !line.includes("[owner ") && !line.includes("[specialization ")) names.set(name, id);
            continue;
        }
        const value = /^    (v\d+): (.+?) = (.+)$/.exec(line);
        if (value) {
            current.values.set(value[1], { type: value[2], operation: value[3].replace(annotation, "") });
            continue;
        }
        const instruction = /^  (s\d+): (.+)$/.exec(line);
        if (instruction) {
            step = { operation: instruction[2], arms: new Map() };
            current.steps.set(instruction[1], step);
            continue;
        }
        const entry = /^  entry (s\d+)$/.exec(line);
        if (entry) current.entry = entry[1];
        const arm = /^    (?:case )?(ok|err|\d+(?:, \d+)*)(?: bind (\w+@\d+): .+)? -> return (v\d+)$/.exec(line);
        if (arm) {
            for (const tag of arm[1].split(", ")) step.arms.set(tag, { binding: arm[2], result: arm[3] });
        }
    }
    return { functions, names };
}

function checked(result, type) {
    if (!Object.hasOwn(integerLimits, type) || result < 0n || result > integerLimits[type]) {
        throw new RangeError(`integer out of range for ${type}`);
    }
    return result;
}

function interpretIR(text, imports = new Map()) {
    const { functions, names } = readModule(text);
    return (name, ...args) => {
        let fuel = 100_000;
        function tick() {
            if (--fuel < 0) throw new RangeError("IR execution limit exceeded");
        }
        function call(id, parameters, depth = 0) {
            if (depth >= 128) throw new RangeError("IR call depth exceeded");
            const fn = functions.get(id);
            if (!fn) throw new Error("unknown IR function");
            if (fn.external) {
                const invoke = imports.get(fn.symbol);
                if (!invoke) throw new Error(`unbound IR import ${fn.symbol ?? fn.name}`);
                return invoke(...parameters);
            }

            const locals = new Map();
            const propagated = {};
            let returnedError;

            function test(condition) {
                if (!condition.startsWith("present ")) return value(condition);
                const [, subject, , binding] = condition.split(" ");
                const choice = value(subject);
                if (choice.tag === "none") return false;
                if (choice.tag !== "some") throw new Error("invalid optional tag");
                locals.set(binding.slice(0, -1), choice.payload);
                return true;
            }

            function value(id) {
                tick();
                const definition = fn.values.get(id);
                if (!definition) throw new Error(`undefined IR value ${id} in ${fn.name}`);
                const { type, operation } = definition;
                const [op, a, b, c] = operation.split(" ");
                if (/^\d+$/.test(op)) return type === "bool" ? op !== "0" : checked(BigInt(op), type);
                if (/^p\d+$/.test(op)) return type === "bool" ? Boolean(parameters[+op.slice(1)]) : parameters[+op.slice(1)];
                const left = () => value(a.slice(0, -1));
                switch (op) {
                case "load":
                    if (!locals.has(a)) throw new Error(`undefined IR binding ${a}`);
                    return locals.get(a);
                case "field": return value(a).get(c);
                case "some": case "ok": case "err": return { tag: op, payload: value(a) };
                case "none": return { tag: "none" };
                case "unit": return undefined;
                case "eq": return left() === value(b);
                case "ne": return left() !== value(b);
                case "ult": return left() < value(b);
                case "checked_add": return checked(left() + value(b), type);
                case "checked_sub": return checked(left() - value(b), type);
                case "and_then": return left() && value(b);
                case "or_else": return left() || value(b);
                case "not": return !value(a);
                case "try": {
                    const result = value(a);
                    if (result.tag === "ok") return result.payload;
                    if (result.tag !== "err") throw new Error("invalid result tag");
                    returnedError = result;
                    throw propagated;
                }
                case "select": {
                    const [, condition, yes, no] = /^select (.+) then (v\d+) else (v\d+)$/.exec(operation);
                    return value(test(condition) ? yes : no);
                }
                case "variant": {
                    const [, tag, payload] = /^variant (\d+)(?:\((v\d+)\))?$/.exec(operation);
                    return { tag, payload: payload && value(payload) };
                }
                }
                const list = /^(bytes|record|call f\d+)\((.*)\)$/.exec(operation);
                if (!list) throw new Error(`unsupported IR operation: ${operation}`);
                const operands = list[2] ? list[2].split(", ") : [];
                if (list[1] === "bytes") return Uint8Array.from(operands, Number);
                if (list[1] === "record") {
                    return new Map(operands.map(field => {
                        const [slot, operand] = field.split(": ");
                        return [slot, value(operand)];
                    }));
                }
                return call(list[1].slice("call ".length), operands.map(value), depth + 1);
            }

            try {
                for (let next = fn.entry; ; ) {
                    tick();
                    const step = fn.steps.get(next);
                    if (!step) throw new Error(`undefined IR step ${next} in ${fn.name}`);
                    const op = step.operation;
                    const assign = /^(?:let(?: mut)?|set) (\w+@\d+): .+ = (v\d+) next (s\d+)$/.exec(op);
                    if (assign) {
                        locals.set(assign[1], value(assign[2]));
                        next = assign[3];
                        continue;
                    }
                    const evaluate = /^eval (v\d+) next (s\d+)$/.exec(op);
                    if (evaluate) {
                        value(evaluate[1]);
                        next = evaluate[2];
                        continue;
                    }
                    const branch = /^(loop|if) (.+) then (return v\d+|s\d+) else (s\d+)$/.exec(op);
                    if (branch) {
                        if (test(branch[2])) {
                            if (branch[1] === "if") return value(branch[3].slice("return ".length));
                            next = branch[3];
                        } else next = branch[4];
                        continue;
                    }
                    const exit = /^return (v\d+)$/.exec(op);
                    if (exit) return value(exit[1]);
                    const match = /^match_(?:result|variant) (v\d+)$/.exec(op);
                    if (!match) throw new Error(`unsupported IR step: ${op}`);
                    const subject = value(match[1]);
                    const arm = step.arms.get(subject.tag);
                    if (!arm) throw new Error(`invalid match tag ${subject.tag}`);
                    if (arm.binding) locals.set(arm.binding, subject.payload);
                    return value(arm.result);
                }
            } catch (error) {
                if (error === propagated) return returnedError;
                throw error;
            }
        }
        return call(names.get(name), args);
    };
}

module.exports = { interpretIR };
