// Executes the verified IR dump using the little-endian, 64-bit bootstrap ABI.
const integerBits = { u8: 8, u16: 16, u32: 32, u64: 64, usize: 64, i8: 8, i16: 16, i32: 32, i64: 64, isize: 64 };
const { readModule } = require("./reader");

class IRTrap extends RangeError {}

class Reference {
    constructor(read, write) {
        this.read = read;
        this.write = write;
    }

    field(slot) {
        return new Reference(() => this.read().get(slot), value => {
            const record = new Map(this.read());
            record.set(slot, value);
            this.write(record);
        });
    }
}

function checked(result, type) {
    if (type === "f32") return Math.fround(result);
    if (type === "f64") return result;
    const narrow = type.startsWith("i") ? BigInt.asIntN : BigInt.asUintN;
    if (typeof result !== "bigint" || !Object.hasOwn(integerBits, type) || narrow(integerBits[type], result) !== result) {
        throw new IRTrap(`integer out of range for ${type}`);
    }
    return result;
}

function hostValue(value, type) {
    if (type === "void") return undefined;
    if (type === "bool") return Boolean(value);
    if (type === "f32" || Object.hasOwn(integerBits, type)) return checked(value, type);
    return value;
}

function readPayload(subject, type) {
    return type === "void" ? undefined : subject.payload;
}

// Consume the compiler's once-rounded IEEE bits, including f32 half-way cases.
function decimal(definition) {
    const encoded = definition.plan.find(annotation => annotation.startsWith(" [bits "));
    if (!encoded) return checked(Number(definition.operation), definition.type);
    const view = new DataView(new ArrayBuffer(8));
    view.setBigUint64(0, BigInt(encoded.slice(7, -1)), true);
    return definition.type === "f32" ? view.getFloat32(0, true) : view.getFloat64(0, true);
}

function nonzero(value) {
    if (value === 0n) throw new IRTrap("division by zero");
    return value;
}

function byteRange(bytes, begin, count) {
    if (begin < 0n || count < 0n || begin + count > BigInt(bytes.length)) {
        throw new IRTrap("IR byte range out of bounds");
    }
    return bytes.subarray(Number(begin), Number(begin + count));
}

function addressBytes(address) {
    return address.tag === "none" ? new Uint8Array() : address.payload;
}

const memory = {
    view: (address, length) => byteRange(addressBytes(address), 0n, length),
    copy(address, offset, source, begin, count) {
        if (count !== 0n) byteRange(addressBytes(address), offset, count).set(byteRange(source, begin, count));
        return address;
    },
    store_byte(address, offset, byte) {
        byteRange(addressBytes(address), offset, 1n)[0] = Number(byte);
        return address;
    }
};

function align(offset, alignment) {
    return Math.ceil(offset / alignment) * alignment;
}

function recordLayouts(types) {
    const layouts = new Map();
    for (const [type, bits] of Object.entries(integerBits)) {
        const size = bits / 8;
        const format = (bits === 64 ? "Big" : "") + (type.startsWith("i") ? "Int" : "Uint") + bits;
        layouts.set(type, { size, alignment: size,
            read: (bytes, at) => BigInt(bytes["get" + format](at, true)),
            write: (bytes, at, value) => bytes["set" + format](at, bits === 64 ? value : Number(value), true) });
    }
    for (const size of [4, 8]) {
        const bits = size * 8;
        layouts.set("f" + bits, { size, alignment: size,
            read: (bytes, at) => bytes["getFloat" + bits](at, true),
            write: (bytes, at, value) => bytes["setFloat" + bits](at, value, true) });
    }
    layouts.set("bool", { size: 1, alignment: 1, read: (bytes, at) => Boolean(bytes.getUint8(at)),
        write: (bytes, at, value) => bytes.setUint8(at, Number(value)) });

    function resolve(type) {
        if (layouts.has(type)) return layouts.get(type);
        const definition = /^(record|variant) \w+ \{(.*)\}$/.exec(types.get(type));
        if (!definition) throw new Error(`unsupported byte layout for IR type ${type}`);
        const [, kind, members] = definition;
        const fields = (members ? members.split(", ") : []).map(member => {
            const [slot, , payload] = member.split(/:? /);
            return { slot, layout: payload && resolve(payload) };
        });
        const layout = kind === "variant" ? variantLayout(fields) : recordLayout(fields);
        layouts.set(type, layout);
        return layout;
    }
    return resolve;
}

function recordLayout(fields) {
    let size = 0, alignment = 1;
    for (const field of fields) {
        field.offset = align(size, field.layout.alignment);
        size = field.offset + field.layout.size;
        alignment = Math.max(alignment, field.layout.alignment);
    }
    return {
        size: align(size, alignment), alignment,
        read: (bytes, at) => new Map(fields.map(({ slot, offset, layout }) => [slot, layout.read(bytes, at + offset)])),
        write(bytes, at, record) {
            for (const { slot, offset, layout } of fields) layout.write(bytes, at + offset, record.get(slot));
        }
    };
}

function variantLayout(fields) {
    const alignment = Math.max(4, ...fields.map(({ layout }) => layout?.alignment ?? 1));
    const payloadOffset = align(4, alignment);
    const payloadSize = Math.max(0, ...fields.map(({ layout }) => layout?.size ?? 0));
    return {
        size: align(payloadOffset + payloadSize, alignment), alignment,
        read(bytes, at) {
            const tag = bytes.getUint32(at, true);
            if (tag >= fields.length) throw new IRTrap("invalid IR record tag");
            return { tag: String(tag), payload: fields[tag].layout?.read(bytes, at + payloadOffset) };
        },
        write(bytes, at, { tag, payload }) {
            bytes.setUint32(at, Number(tag), true);
            fields[tag].layout?.write(bytes, at + payloadOffset, payload);
        }
    };
}

function interpretIR(text, imports = new Map()) {
    const { constants, types, functions, names } = readModule(text);
    const layoutOf = recordLayouts(types);
    return (name, ...args) => {
        let fuel = 100_000;
        function tick() {
            if (--fuel < 0) throw new RangeError("IR execution limit exceeded");
        }
        function call(id, parameters, depth = 0) {
            if (depth >= 128) throw new RangeError("IR call depth exceeded");
            const fn = functions.get(id);
            if (!fn) throw new Error(`unknown IR function ${id ?? name}`);
            if (fn.external) {
                const binding = fn.symbol ?? fn.name;
                const invoke = imports.get(binding);
                if (!invoke) throw new Error(`unbound IR import ${binding}`);
                return hostValue(invoke(...parameters), fn.result);
            }

            const locals = new Map();
            const propagated = {};
            let returnedError;

            function test(condition) {
                if (!condition.includes(" ")) return value(condition);
                const [kind, subject, , binding, type, , error, errorType] = condition.split(" ");
                const choice = value(subject);
                if (kind === "ok" && choice.tag === "err") {
                    locals.set(error.slice(0, -1), readPayload(choice, errorType));
                    return false;
                }
                if (kind === "present" && choice.tag === "none") return false;
                if (choice.tag !== (kind === "ok" ? "ok" : "some")) throw new Error("invalid test tag");
                locals.set(binding.slice(0, -1), readPayload(choice, type));
                return true;
            }

            function definitionOf(id) {
                const definition = fn.values.get(id);
                if (!definition) throw new Error(`undefined IR value ${id} in ${fn.name}`);
                return definition;
            }

            function place(id) {
                const { type, operation } = definitionOf(id);
                if (/^(?:mut)?ptr /.test(types.get(type))) return value(id);
                const [op, a, , slot] = operation.split(" ");
                if (op === "field") return place(a).field(slot);
                if (op === "load") return new Reference(() => locals.get(a), value => locals.set(a, value));
                if (/^p\d+$/.test(op)) {
                    const index = Number(op.slice(1));
                    return new Reference(() => parameters[index], value => { parameters[index] = value; });
                }
                throw new Error(`IR value ${id} is not an addressable place`);
            }

            function value(id) {
                tick();
                const { type, operation } = definitionOf(id);
                const [op, a, b, c] = operation.split(" ");
                if (/^\d+\.\d+$/.test(op)) return decimal(definitionOf(id));
                if (/^-?\d+$/.test(op)) return type === "bool" ? op !== "0" : checked(BigInt(op), type);
                if (/^p\d+$/.test(op)) return hostValue(parameters[Number(op.slice(1))], type);
                const left = () => value(a.slice(0, -1));
                switch (op) {
                case "load":
                    if (!locals.has(a)) throw new Error(`undefined IR binding ${a}`);
                    return locals.get(a);
                case "field": {
                    const receiver = value(a);
                    return (receiver instanceof Reference ? receiver.read() : receiver).get(c);
                }
                case "consume": return value(a);
                case "borrow": return place(a);
                case "replace": {
                    // The C backend evaluates the replacement before reading the old value.
                    const replacement = value(b);
                    const target = place(a.slice(0, -1));
                    const previous = target.read();
                    target.write(replacement);
                    return previous;
                }
                case "some": case "ok": case "err": {
                    const payload = value(a);
                    return definitionOf(a).type === "void" ? { tag: op } : { tag: op, payload };
                }
                case "none": return { tag: "none" };
                case "unit": return undefined;
                case "eq": return left() === value(b);
                case "ne": return left() !== value(b);
                case "negate": return checked(-value(a), type);
                case "slt": case "flt": case "ult": return left() < value(b);
                case "checked_add": return checked(left() + value(b), type);
                case "checked_sub": return checked(left() - value(b), type);
                case "checked_mul": return checked(left() * value(b), type);
                case "checked_div": return checked(left() / nonzero(value(b)), type);
                case "checked_rem": return checked(left() % nonzero(value(b)), type);
                case "bit_and": return left() & value(b);
                case "bit_or": return left() | value(b);
                case "widen": return BigInt(value(a));
                case "shl": return BigInt.asUintN(integerBits[type], left() << BigInt(b));
                case "slice": return constants.get(a);
                case "slice_len": return BigInt(value(a).length);
                case "slice_index": return BigInt(byteRange(left(), value(b), 1n)[0]);
                case "record_bytes": {
                    const layout = layoutOf(definitionOf(a).type);
                    const bytes = new Uint8Array(layout.size);
                    layout.write(new DataView(bytes.buffer), 0, value(a));
                    return bytes;
                }
                case "record_at": {
                    const source = left();
                    const index = value(b);
                    const layout = layoutOf(type);
                    if (!layout.size) throw new IRTrap("empty IR record layout");
                    const size = BigInt(layout.size);
                    const bytes = byteRange(source, index * size, size);
                    return layout.read(new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), 0);
                }
                case "and_then": return left() && value(b);
                case "or_else": return left() || value(b);
                case "not": return !value(a);
                case "try": {
                    const result = value(a);
                    if (result.tag === "ok") return readPayload(result, type);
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
                const list = /^(record|call f\d+|memory\.\w+)\((.*)\)$/.exec(operation);
                if (!list) throw new Error(`unsupported IR operation: ${operation}`);
                const operands = list[2] ? list[2].split(", ") : [];
                if (list[1] === "record") {
                    return new Map(operands.map(field => {
                        const [slot, operand] = field.split(": ");
                        return [slot, value(operand)];
                    }));
                }
                const arguments_ = operands.map(value);
                if (list[1].startsWith("memory.")) return memory[list[1].slice("memory.".length)](...arguments_);
                return call(list[1].slice("call ".length), arguments_, depth + 1);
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
                            if (branch[3].startsWith("return ")) return value(branch[3].slice("return ".length));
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
                    if (arm.binding) locals.set(arm.binding, readPayload(subject, arm.type));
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

module.exports = { interpretIR, IRTrap, Reference };
