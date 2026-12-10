#include "ir_write.hpp"

#include "diagnostic.hpp"
#include "emit_c.hpp"
#include "overloaded.hpp"

#include <array>
#include <limits>
#include <locale>
#include <ostream>
#include <sstream>
#include <string_view>
#include <variant>

namespace zen {
namespace {

constexpr char register_prefix = 'r';
constexpr std::string_view c_wide_unsigned_suffix = "ULL";

std::string_view result_case_name(std::uint32_t index) {
    return builtin_name(index == result_case_index(ResultCase::Ok) ? Builtin::ResOk : Builtin::ResErr);
}

namespace ir_text {

constexpr std::size_t indent_width = 2;
constexpr std::string_view function = "fn";
constexpr std::string_view imported = "extern fn ";
constexpr std::string_view c_symbol = " = c.symbol ";
constexpr std::string_view exported = "exported";
constexpr std::string_view zero_extend = "zext";
constexpr std::string_view call_prefix = "call ";
constexpr char specialization_separator = '#';
constexpr std::string_view yield_prefix = "yield ";
constexpr std::string_view make_vec = "vec";
constexpr std::string_view static_bytes = "bytes(";
constexpr std::string_view record = "record";
constexpr std::string_view variant = "variant ";
constexpr std::string_view case_prefix = "case ";
constexpr std::string_view field = "field ";
constexpr std::string_view replace_record = "replace_record ";
constexpr std::string_view borrow = "borrow ";
constexpr std::string_view make_slice = "make_slice ";
constexpr std::string_view store_byte = "store_byte ";
constexpr std::string_view copy_bytes = "copy_bytes ";
constexpr std::string_view record_bytes = "record_bytes ";
constexpr std::string_view read_record = "read_record ";
constexpr std::string_view record_at = "record_at ";
constexpr std::string_view mutable_argument = "mut ";
constexpr std::string_view slice_len = "slice_len ";
constexpr std::string_view index = "index ";
constexpr std::string_view some = "some ";
constexpr std::string_view none = "none";
constexpr std::string_view type_separator = ": ";
constexpr char type_arguments_open = '<';
constexpr char type_arguments_close = '>';
constexpr std::string_view result_arrow = ") -> ";
constexpr std::string_view if_prefix = "if ";
constexpr std::string_view if_case_prefix = "if_case ";
constexpr std::string_view if_some_prefix = "if_some ";
constexpr std::string_view if_none_prefix = "if_none ";
constexpr std::string_view if_ok_prefix = "if_ok ";
constexpr std::string_view if_err_prefix = "if_err ";
constexpr std::string_view trap_if_prefix = "trap_if ";
constexpr std::string_view division_by_zero = "division_by_zero";
constexpr std::string_view integer_overflow = "integer_overflow";
constexpr std::string_view loop_header = "loop";
constexpr std::string_view loop_body = "} do {\n";
constexpr std::string_view init_local = "local ";
constexpr std::string_view read_local = "read_local ";
constexpr std::string_view set_local = "set_local ";
constexpr std::string_view bind_payload = " as ";
constexpr std::string_view project_payload = "payload ";
constexpr std::string_view block_open = " {\n";

}  // namespace ir_text

std::string_view ir_opcode(BinaryOp op, ScalarType type) {
    const auto kind = scalar_primitive(type).kind;
    const bool floating = kind == ScalarKind::Float;
    const bool signed_integer = kind == ScalarKind::Signed;
    switch (op) {
    case BinaryOp::And: return "and";
    case BinaryOp::Or: return "or";
    case BinaryOp::ShiftLeft: return "shl";
    case BinaryOp::Equal: return "eq";
    case BinaryOp::NotEqual: return "ne";
    case BinaryOp::LessThan: return floating ? "flt" : signed_integer ? "slt" : "ult";
    case BinaryOp::Add: return floating ? "fadd" : "checked_add";
    case BinaryOp::Subtract: return floating ? "fsub" : "checked_sub";
    case BinaryOp::Multiply: return floating ? "fmul" : "checked_mul";
    case BinaryOp::Divide: return floating ? "fdiv" : signed_integer ? "sdiv" : "udiv";
    case BinaryOp::Remainder: return signed_integer ? "srem" : "urem";
    }
    fail_internal(InternalErrorCode::UnknownBinaryOperation);
}

}  // namespace

std::ostream& IrWriter::write_ir_type(std::ostream& out, const ValueType& type, const IrModule& module) {
    return std::visit(Overloaded{
        [&](ScalarType scalar) -> std::ostream& { return out << scalar_primitive(scalar).name; },
        [&](VecType vec) -> std::ostream& {
            return out << builtin_name(Builtin::VecType) << ir_text::type_arguments_open
                       << scalar_primitive(vec.element).name
                       << writer_text::list_separator << vec.length << ir_text::type_arguments_close;
        },
        [&](ByteSliceType) -> std::ostream& {
            return out << builtin_name(Builtin::SliceType) << ir_text::type_arguments_open
                       << scalar_primitive(ScalarType::U8).name << ir_text::type_arguments_close;
        },
        [&](OptionalType type) -> std::ostream& {
            write_ir_type(out << builtin_name(Builtin::ResType) << ir_text::type_arguments_open,
                          optional_payload_type(type), module);
            return out << ir_text::type_arguments_close;
        },
        [&](ResultType type) -> std::ostream& {
            write_ir_type(out << builtin_name(Builtin::ResType) << ir_text::type_arguments_open,
                          aggregate_value_type(type.ok), module);
            write_ir_type(out << writer_text::list_separator, aggregate_value_type(type.error), module);
            return out << ir_text::type_arguments_close;
        },
        [&](RecordType type) -> std::ostream& { return out << module.records_.at(type.index).name; },
        [&](VariantType type) -> std::ostream& { return out << module.variants_.at(type.index).name; },
        [&](OwnedBytePtr) -> std::ostream& {
            return out << builtin_name(Builtin::OwnedPtrType) << ir_text::type_arguments_open
                       << scalar_primitive(ScalarType::U8).name << ir_text::type_arguments_close;
        },
        [&](RecordPtr type) -> std::ostream& {
            const auto builtin = type.writable ? Builtin::MutPtrType : Builtin::PtrType;
            return out << builtin_name(builtin) << ir_text::type_arguments_open
                       << module.records_.at(type.record.index).name << ir_text::type_arguments_close;
        },
        [&](UnitType) -> std::ostream& { return out << "()"; },
    }, type);
}

std::ostream& IrWriter::write_indent(std::ostream& out, std::size_t spaces) {
    static constexpr auto padding = [] {
        std::array<char, 256> block{};
        for (auto& ch : block) ch = ' ';
        return block;
    }();
    constexpr std::string_view space_block{padding.data(), padding.size()};
    while (spaces > space_block.size()) {
        out << space_block;
        spaces -= space_block.size();
    }
    return out << space_block.substr(0, spaces);
}

std::ostream& IrWriter::write_register(std::ostream& out, std::size_t id) {
    return out << register_prefix << id;
}

std::ostream& IrWriter::write_value(std::ostream& out, const IrModule::Value& value, Emit emit) {
    if (std::holds_alternative<UnitValue>(value)) return out << (emit == Emit::C ? "0" : "()");
    if (const auto* reg = std::get_if<IrModule::Reg>(&value)) {
        return write_register(out, reg->id);
    }
    if (const auto* fp = std::get_if<IrModule::FloatImmediate>(&value)) {
        std::ostringstream literal;
        literal.imbue(std::locale::classic());
        literal << std::hexfloat << fp->value;
        out << literal.str();
        if (emit == Emit::C && fp->type == ScalarType::F32) out << 'f';
        return out;
    }
    const auto& constant = std::get<IrModule::Constant>(value);
    const auto number = constant.value;
    if (constant.negative) {
        if (emit == Emit::C && number > std::numeric_limits<std::int64_t>::max()) {
            return out << "(-9223372036854775807LL - 1)";
        }
        return out << '-' << number;
    }
    out << number;
    if (emit == Emit::C && number > std::numeric_limits<std::int64_t>::max()) {
        out << c_wide_unsigned_suffix;
    }
    return out;
}

void IrWriter::write_call(std::ostream& out, const IrModule& module, const IrModule::Call& call) {
    out << ir_text::call_prefix;
    const auto* imported = std::visit(Overloaded{
        [&](FunctionId id) -> const NativeFunction* {
            write_function_name(out, module, id);
            return nullptr;
        },
        [&](NativeFunctionId id) {
            const auto& native = module.natives_.at(id.index);
            out << native.name;
            return &native;
        },
    }, call.callee);
    out << '(';
    writer_text::write_comma_list(out, call.arguments.size(), [&](std::size_t i) {
        std::visit(Overloaded{
            [&](const IrModule::Value& value) {
                write_value(out, value);
            },
            [&](IrModule::VecBufferRef buffer) {
                const bool readonly_slice = std::holds_alternative<ByteSliceType>(imported->parameters[i]);
                write_register(out << (readonly_slice ? ir_text::borrow : ir_text::mutable_argument),
                               buffer.storage.id);
            },
        }, call.arguments[i]);
    });
    out << ')';
}

std::ostream& IrWriter::write_array(std::ostream& out, const IrModule::ValueOrBuffer& array, Emit emit) {
    return std::visit(Overloaded{
        [&](const IrModule::Value& value) -> std::ostream& { return write_value(out, value, emit); },
        [&](IrModule::VecBufferRef buffer) -> std::ostream& { return write_register(out, buffer.storage.id); },
    }, array);
}

void IrWriter::write_values(std::ostream& out, const std::vector<IrModule::Value>& values, Emit emit) {
    writer_text::write_comma_list(out, values.size(), [&](std::size_t i) {
        write_value(out, values[i], emit);
    });
}

void IrWriter::write_bytes(std::ostream& out, std::string_view bytes) {
    writer_text::write_comma_list(out, bytes.size(), [&](std::size_t i) {
        out << static_cast<unsigned>(static_cast<unsigned char>(bytes[i]));
    });
}

std::ostream& IrWriter::write_function_name(std::ostream& out, const IrModule& module, FunctionId id) {
    const auto& fn = module.functions_.at(id.index);
    out << fn.name;
    if (fn.is_specialization) out << ir_text::specialization_separator << id.index;
    return out;
}

void IrWriter::write_function(std::ostream& out, const IrModule& module, FunctionId id) {
    const auto& fn = module.functions_.at(id.index);
    if (fn.entry) out << ir_text::function << ' ';
    else out << ir_text::imported;
    write_function_name(out, module, id) << '(';
    writer_text::write_comma_list(out, fn.parameters.size(), [&](std::size_t i) {
        write_ir_type(write_register(out, i) << ir_text::type_separator, fn.parameters[i], module);
    });
    write_ir_type(out << ir_text::result_arrow, fn.result_type, module);
    if (fn.entry && fn.exported) out << writer_text::list_separator << ir_text::exported;
    out << '\n';
    if (fn.entry) write_region(out, module, fn, *fn.entry, ir_text::indent_width, writer_text::return_prefix);
}

void IrWriter::write_region(std::ostream& out, const IrModule& module, const IrModule::Function& fn,
                            const IrModule::Region& region, std::size_t indent,
                            std::string_view terminator) {
    write_steps(out, module, fn, region.body, indent);
    write_value(write_indent(out, indent) << terminator, region.result) << '\n';
}

void IrWriter::write_condition(std::ostream& out, const IrModule& module, const IrModule::Condition& condition) {
    const auto* tagged = std::get_if<IrModule::TaggedCondition>(&condition);
    if (!tagged) {
        write_value(out << ir_text::if_prefix, std::get<IrModule::Value>(condition));
        return;
    }
    if (const auto* type = std::get_if<VariantType>(&tagged->subject_type)) {
        write_value(out << ir_text::if_case_prefix, tagged->subject)
            << writer_text::list_separator << module.variants_.at(type->index).cases.at(tagged->first_case).name;
    } else if (std::holds_alternative<ResultType>(tagged->subject_type)) {
        const bool ok = tagged->first_case == result_case_index(ResultCase::Ok);
        write_value(out << (ok ? ir_text::if_ok_prefix : ir_text::if_err_prefix), tagged->subject);
    } else {
        write_value(out << (tagged->first_case == 0 ? ir_text::if_some_prefix : ir_text::if_none_prefix), tagged->subject);
    }
    if (tagged->first) write_register(out << ir_text::bind_payload, tagged->first->reg.id);
}

void IrWriter::write_steps(std::ostream& out, const IrModule& module, const IrModule::Function& fn,
                           const IrModule::Steps& steps, std::size_t indent) {
    for (const auto& step : steps) {
        std::visit(Overloaded{
            [&](const IrModule::Instruction& instruction) {
                write_instruction(out, module, fn, instruction, indent);
            },
            [&](const IrModule::SetLocal& assignment) {
                write_register(write_indent(out, indent) << ir_text::set_local, assignment.local.id)
                    << writer_text::list_separator;
                write_value(out, assignment.value) << '\n';
            },
            [&](const IrModule::GuardReturn& guard) {
                write_condition(write_indent(out, indent), module, guard.condition);
                out << ir_text::block_open;
                write_region(out, module, fn, guard.when_true, indent + ir_text::indent_width,
                             writer_text::return_prefix);
                write_indent(out, indent) << "}\n";
                if (const auto* tagged = std::get_if<IrModule::TaggedCondition>(&guard.condition);
                    tagged && tagged->second) {
                    write_register(write_indent(out, indent), tagged->second->reg.id)
                        << writer_text::assignment << ir_text::project_payload;
                    write_value(out, tagged->subject) << writer_text::list_separator;
                    if (std::holds_alternative<ResultType>(tagged->subject_type)) {
                        out << result_case_name(*tagged->second_case);
                    } else {
                        out << *tagged->second_case;
                    }
                    out << '\n';
                }
            },
            [&](const IrModule::TrapIf& trap) {
                const auto reason = trap.reason == IrModule::TrapReason::DivisionByZero
                    ? ir_text::division_by_zero : ir_text::integer_overflow;
                write_value(write_indent(out, indent) << ir_text::trap_if_prefix, trap.condition)
                    << writer_text::list_separator << reason << '\n';
            },
            [&](const IrModule::Loop& loop) {
                write_indent(out, indent) << ir_text::loop_header << ir_text::block_open;
                const auto inner = indent + ir_text::indent_width;
                write_region(out, module, fn, loop.condition, inner, ir_text::yield_prefix);
                write_indent(out, indent) << ir_text::loop_body;
                write_steps(out, module, fn, loop.body, inner);
                write_indent(out, indent) << "}\n";
            },
        }, step.node);
    }
}

void IrWriter::write_instruction(std::ostream& out, const IrModule& module, const IrModule::Function& fn,
                                 const IrModule::Instruction& instruction, std::size_t indent) {
    write_register(write_indent(out, indent), instruction.dest.id) << ir_text::type_separator;
    write_ir_type(out, instruction.type, module) << writer_text::assignment;
    std::visit(Overloaded{
        [&](const IrModule::InitLocal& local) {
            write_value(out << ir_text::init_local, local.value);
        },
        [&](const IrModule::ReadLocal& local) {
            write_register(out << ir_text::read_local, local.local.id);
        },
        [&](const IrModule::Binary& op) {
            write_value(out << ir_opcode(op.op, op.operand_type) << ' ', op.left) << writer_text::list_separator;
            write_value(out, op.right);
        },
        [&](const IrModule::UnaryNegation& negate) {
            write_value(out << (is_integer(instruction.type) ? "checked_neg " : "fneg "), negate.operand);
        },
        [&](const IrModule::ZeroExtend& extend) {
            write_value(out << ir_text::zero_extend << ' ', extend.from);
        },
        [&](const IrModule::Select& select) {
            const auto& choice = fn.choices.at(select.index);
            const auto* tagged = std::get_if<IrModule::TaggedCondition>(&choice.condition);
            write_condition(out, module, choice.condition);
            out << ir_text::block_open;
            const auto branch_indent = indent + ir_text::indent_width;
            write_region(out, module, fn, choice.when_true, branch_indent, ir_text::yield_prefix);
            if (tagged && tagged->second) {
                write_register(write_indent(out, indent) << "} else as ", tagged->second->reg.id);
                out << ir_text::block_open;
            } else {
                write_indent(out, indent) << writer_text::else_branch;
            }
            write_region(out, module, fn, choice.when_false, branch_indent, ir_text::yield_prefix);
            write_indent(out, indent) << '}';
        },
        [&](const IrModule::MakeTagged& value) {
            if (const auto* type = std::get_if<VariantType>(&instruction.type)) {
                const auto& definition = module.variants_.at(type->index);
                out << ir_text::case_prefix << definition.cases.at(value.case_index).name;
                if (value.payload) write_value(out << '(', *value.payload) << ')';
            } else if (std::holds_alternative<ResultType>(instruction.type)) {
                write_value(out << ir_text::case_prefix << result_case_name(value.case_index) << '(', *value.payload) << ')';
            } else if (value.payload) {
                write_value(out << ir_text::some, *value.payload);
            } else {
                out << ir_text::none;
            }
        },
        [&](const IrModule::MakeRecord& value) {
            write_values(out << ir_text::record << '(', value.fields);
            out << ')';
        },
        [&](const IrModule::ReadField& field) {
            const auto& definition = module.records_.at(field.type.index);
            if (const auto* pointer = std::get_if<RecordPtr>(&instruction.type)) {
                out << ir_text::borrow;
                if (pointer->writable) out << ir_text::mutable_argument;
            }
            write_value(out << ir_text::field, field.receiver)
                << writer_text::list_separator << definition.fields.at(field.index).name;
        },
        [&](IrModule::ReplaceRecord replace) {
            write_value(out << ir_text::replace_record, replace.receiver) << writer_text::list_separator;
            write_value(out, replace.value);
        },
        [&](IrModule::BorrowLocal borrow) {
            out << ir_text::borrow;
            if (std::get<RecordPtr>(instruction.type).writable) out << ir_text::mutable_argument;
            write_register(out, borrow.local.id);
        },
        [&](const IrModule::MakeVec& vec) {
            write_values(out << ir_text::make_vec << '(', vec.elements);
            out << ')';
        },
        [&](const StaticBytes& literal) {
            write_bytes(out << ir_text::static_bytes, literal.bytes);
            out << ')';
        },
        [&](const IrModule::Borrow& borrow) {
            write_array(out << ir_text::borrow, borrow.array);
        },
        [&](const IrModule::MakeSlice& slice) {
            write_value(out << ir_text::make_slice, slice.address) << writer_text::list_separator;
            write_value(out, slice.length);
        },
        [&](const IrModule::StoreByte& store) {
            write_value(out << ir_text::store_byte, store.address) << writer_text::list_separator;
            write_value(out, store.offset) << writer_text::list_separator;
            write_value(out, store.byte);
        },
        [&](const IrModule::CopyBytes& copy) {
            write_value(out << ir_text::copy_bytes, copy.destination) << writer_text::list_separator;
            write_value(out, copy.offset) << writer_text::list_separator;
            write_value(out, copy.source) << writer_text::list_separator;
            write_value(out, copy.begin) << writer_text::list_separator;
            write_value(out, copy.count);
        },
        [&](IrModule::RecordBytes view) {
            write_value(out << ir_text::record_bytes, view.value);
        },
        [&](IrModule::ReadRecord read) {
            const auto op = std::holds_alternative<RecordType>(instruction.type) ? ir_text::record_at : ir_text::read_record;
            write_value(out << op, read.bytes) << writer_text::list_separator;
            write_value(out, read.index);
        },
        [&](const IrModule::SliceLen& length) {
            write_value(out << ir_text::slice_len, length.slice);
        },
        [&](const IrModule::Index& index) {
            write_array(out << ir_text::index, index.array) << writer_text::list_separator;
            write_value(out, index.index);
        },
        [&](const IrModule::Call& call) {
            write_call(out, module, call);
        },
    }, instruction.node);
    out << '\n';
}

bool IrWriter::write(std::ostream& out, const IrModule& module) {
    for (const auto& native : module.natives_) {
        out << ir_text::imported << native.name << '(';
        writer_text::write_comma_list(out, native.parameters.size(), [&](std::size_t i) {
            if (const auto* type = std::get_if<NativeValueType>(&native.parameters[i])) {
                write_ir_type(out, native_value_type(*type), module);
            } else if (std::holds_alternative<NativeReadPointer>(native.parameters[i])) {
                out << builtin_name(Builtin::ResType) << '<' << builtin_name(Builtin::PtrType)
                    << '<' << scalar_primitive(ScalarType::U8).name << ">>";
            } else {
                const auto slice = std::holds_alternative<ByteSliceType>(native.parameters[i])
                    ? Builtin::SliceType : Builtin::MutSliceType;
                out << builtin_name(slice) << '<' << scalar_primitive(ScalarType::U8).name << '>';
            }
        });
        write_ir_type(out << ir_text::result_arrow, native.result_type, module);
        out << ir_text::c_symbol << native.symbol << "\n\n";
    }
    for (const auto& record : module.records_) {
        out << ir_text::record << ' ' << record.name << ir_text::block_open;
        for (const auto& field : record.fields) {
            write_indent(out, ir_text::indent_width) << field.name << ir_text::type_separator;
            write_ir_type(out, field.type, module) << '\n';
        }
        out << "}\n\n";
    }
    for (const auto& variant : module.variants_) {
        out << ir_text::variant << variant.name << ir_text::block_open;
        for (const auto& alternative : variant.cases) {
            write_indent(out, ir_text::indent_width) << alternative.name;
            if (alternative.payload) write_ir_type(out << '(', *alternative.payload, module) << ')';
            out << '\n';
        }
        out << "}\n\n";
    }
    for (std::uint32_t i = 0; i < module.functions_.size(); ++i) {
        if (i != 0) out << '\n';
        write_function(out, module, FunctionId{i});
    }
    return static_cast<bool>(out);
}

bool IrModule::write(std::ostream& out, Emit emit) const {
    switch (emit) {
    case Emit::Ir: return IrWriter::write(out, *this);
    case Emit::C: return CEmitter::write(out, *this);
    }
    return static_cast<bool>(out);
}

}  // namespace zen
