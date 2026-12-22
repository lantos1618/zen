#include "emit_c.hpp"

#include "diagnostic.hpp"
#include "ir_write.hpp"
#include "overloaded.hpp"

#include <algorithm>
#include <ostream>
#include <set>
#include <sstream>
#include <string_view>
#include <variant>
#include <vector>

namespace zen {
namespace {

namespace c_text {

constexpr std::string_view indent = "    ";
constexpr std::size_t indent_width = indent.size();
constexpr std::string_view integer_header = "#include <stdint.h>\n";
constexpr std::string_view size_header = "#include <stddef.h>\n";
constexpr std::string_view limits_header = "#include <limits.h>\n";
constexpr std::string_view abort_header = "#include <stdlib.h>\n";
constexpr std::string_view copy_header = "#include <string.h>\n";
constexpr std::string_view include_header = "#include \"";
constexpr std::string_view external = "extern ";
constexpr std::string_view import_check = "_Static_assert(_Generic(&";
constexpr std::string_view function_pointer = " (*)(";
constexpr std::string_view opaque_pointer = "void*";
constexpr std::string_view alternative_signature = "): 1, ";
constexpr std::string_view byte_io_signature = "): 1, int (*)(int";
constexpr std::string_view digest_signature = "): 1, uint8_t* (*)(const void*, uint32_t, uint8_t*";
constexpr std::string_view import_check_end = "): 1, default: 0), \"Zen C import signature mismatch\");\n";
constexpr std::string_view value_check = "_Static_assert(_Generic((";
constexpr std::string_view value_signature = "), int32_t";
constexpr std::string_view load_signature = ", int32_t* (*)(void)";
constexpr std::string_view buffer_signature = ", ptrdiff_t (*)(int32_t, void*, size_t)";
constexpr std::string_view range_signature = ", ptrdiff_t (*)(int32_t, const void*, size_t)";
constexpr std::string_view adapter_check_end = ": 1, default: 0), \"Zen C import signature mismatch\");\n";
constexpr std::string_view address_cast = "(void*)(uintptr_t)";
constexpr std::string_view range_adapter = "zenrt_byte_range_";
constexpr std::string_view range_parameters = "(int32_t fd, const uint8_t* data, size_t size, size_t start, size_t length) {\n"
    "    if (start > size || length > size - start) abort();\n    return ";
constexpr std::string_view range_call = "(fd, start ? data + start : data, length);\n}\n";
constexpr std::string_view internal_prefix = "static inline";
constexpr std::string_view specialization_prefix = "zeninst_";
constexpr char specialization_prefix_extension = '_';
constexpr std::string_view discard = "(void)";
constexpr std::string_view abort_statement = "abort();\n";
constexpr std::string_view vec_type_prefix = "struct zen_vec_";
constexpr std::string_view vec_elements = "elements";
constexpr std::string_view slice_type = "struct zen_slice_u8";
constexpr std::string_view slice_guard = "#ifndef ZEN_SLICE_U8_DEFINED\n#define ZEN_SLICE_U8_DEFINED\n";
constexpr std::string_view endif = "#endif\n";
constexpr std::string_view void_type = "void";
constexpr std::string_view optional_record = "record_";
constexpr std::string_view variant_type_prefix = "struct zen_variant_";
constexpr std::string_view optional_type_prefix = "struct zen_res_";
constexpr std::string_view result_type_prefix = "struct zen_result_";
constexpr char result_record_kind = 'r';
constexpr char result_variant_kind = 'v';
constexpr char result_name_separator = '_';
constexpr std::string_view record_type_prefix = "struct zen_record_";
constexpr std::string_view record_field_prefix = "field_";
constexpr std::string_view present_member = "present";
constexpr std::string_view tag_member = "tag";
constexpr std::string_view case_member_prefix = "case_";
constexpr std::string_view payload_member = "value";
constexpr std::string_view ok_member = "ok";
constexpr std::string_view error_member = "error";
constexpr std::string_view result_ok = "ZEN_RESULT_OK";
constexpr std::string_view result_err = "ZEN_RESULT_ERR";
constexpr std::string_view result_status_definition = "enum { ZEN_RESULT_ERR = 0, ZEN_RESULT_OK = 1 };\n\n";
constexpr std::string_view return_void = "return;\n";
constexpr std::string_view const_prefix = "const ";
constexpr std::string_view statement_end = ";\n";
constexpr std::string_view block_open = " {\n";
constexpr std::string_view union_open = "union {\n";
constexpr std::string_view union_close = "} ";
constexpr std::string_view scope_open = "{\n";
constexpr std::string_view block_end = "}\n";
constexpr std::string_view if_prefix = "if (";
constexpr std::string_view then_open = ") {\n";
constexpr std::string_view condition_end = ") ";
constexpr std::string_view copy_call = "memcpy(";
constexpr std::string_view record_byte_address = "(const uint8_t*)&";
constexpr std::string_view zero_initializer = " = {0};\n";
constexpr std::string_view sizeof_prefix = "sizeof ";
constexpr std::string_view pointer_offset = " + ";
constexpr std::string_view loop_open = "for (;;) {\n";
constexpr std::string_view loop_guard = "if (!";
constexpr std::string_view break_statement = "break;\n";
constexpr std::string_view bounds_operator = " >= ";
constexpr std::string_view cast_operand_open = ")(";
constexpr std::string_view vec_initializer_open = " = {{";
constexpr std::string_view vec_initializer_end = "}};\n";
constexpr std::string_view aggregate_initializer_open = " = {";
constexpr std::string_view aggregate_end = "};\n";
constexpr std::string_view inline_layout_open = " { ";
constexpr std::string_view inline_field_end = "; ";
constexpr std::string_view compound_literal_open = "){";
constexpr std::string_view result_designator_open = "{.";
constexpr std::string_view unit_call_value_suffix = ", 0)";
constexpr std::string_view static_const_prefix = "static const ";
constexpr std::string_view literal_storage = "zenrt_literal";
constexpr std::string_view static_array_open = "[] = {";
constexpr std::string_view size_width_assert = "_Static_assert(sizeof(size_t) * CHAR_BIT == ";
constexpr std::string_view size_width_message = ", \"Zen usize target width mismatch\");\n\n";
constexpr std::string_view isize_width_assert = "_Static_assert(sizeof(ptrdiff_t) * CHAR_BIT == ";
constexpr std::string_view isize_width_message = ", \"Zen isize target width mismatch\");\n\n";
constexpr std::string_view equal = " == ";
constexpr std::string_view is_zero = " == 0";
constexpr std::string_view negate_open = "-(";
constexpr std::string_view pointer_member = "->";
constexpr std::string_view value_member = ".";
constexpr std::string_view less_than = " < ";
constexpr std::string_view divide = " / ";
constexpr std::string_view multiply = " * ";
constexpr std::string_view set_present = " = 1";
constexpr std::string_view include_end = "\"\n";
constexpr std::string_view float_profile = R"c(#include <float.h>
#if defined(__FAST_MATH__) || (defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__)
#error "Zen floats require strict floating-point compilation"
#endif
#if defined(__clang__)
#pragma clang fp contract(off) reassociate(off)
#elif defined(__GNUC__)
#pragma GCC optimize ("no-unsafe-math-optimizations", "fp-contract=off")
#else
#error "Zen floats require GCC or Clang"
#endif
_Static_assert(FLT_EVAL_METHOD == 0 && FLT_RADIX == 2 &&
               FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128 && FLT_HAS_SUBNORM == 1 &&
               DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024 && DBL_HAS_SUBNORM == 1,
               "Zen floats require IEEE binary32 and binary64 with gradual underflow");
#define ZENRT_USES_FLOATS 1
)c";

}  // namespace c_text

bool is_nullable_owner(const ValueType& type) {
    const auto* optional = std::get_if<OptionalType>(&type);
    return optional && std::holds_alternative<OwnedBytePtr>(optional->payload);
}

enum class NativeAbi { Exact, OpaqueStorage, ByteIO, Digest32 };

bool owns_bytes(const NativeParameter& parameter) {
    const auto* value = std::get_if<NativeValueType>(&parameter);
    return value && std::holds_alternative<OwnedBytePtr>(*value);
}

NativeAbi native_abi(const NativeFunction& native) {
    const auto& args = native.parameters;
    const auto* scalar = std::get_if<ScalarType>(&native.result_type);
    if (scalar && *scalar == ScalarType::USize && args.size() == 1 &&
        native_scalar_type(args.front()) == ScalarType::U8) return NativeAbi::ByteIO;
    const bool owner = is_nullable_owner(native.result_type);
    if (owner && args.size() == 2 && std::holds_alternative<ByteSliceType>(args.front()) &&
        owns_bytes(args.back())) return NativeAbi::Digest32;
    if (owner || std::any_of(args.begin(), args.end(), owns_bytes)) return NativeAbi::OpaqueStorage;
    return NativeAbi::Exact;
}

std::ostream& write_vec_type(std::ostream& out, VecType vec) {
    return out << c_text::vec_type_prefix << scalar_primitive(vec.element).name << '_' << vec.length;
}

std::string_view vec_member(ScalarType element) {
    return element == ScalarType::U8 ? writer_text::bytes_member : c_text::vec_elements;
}

std::ostream& write_byte_pointer(std::ostream& out) {
    return out << scalar_primitive(ScalarType::U8).c_type << '*';
}

std::string_view result_member(ResultCase tag) {
    return tag == ResultCase::Ok ? c_text::ok_member : c_text::error_member;
}

std::string_view result_status(ResultCase tag) {
    return tag == ResultCase::Ok ? c_text::result_ok : c_text::result_err;
}

}  // namespace

CEmitter::CEmitter(const IrModule& module) : specialization_prefix_(c_text::specialization_prefix) {
    const auto uses_prefix = [&](const NativeFunction& native) {
        return native.symbol.compare(0, specialization_prefix_.size(), specialization_prefix_) == 0;
    };
    while (std::any_of(module.natives_.begin(), module.natives_.end(), uses_prefix)) {
        specialization_prefix_ += c_text::specialization_prefix_extension;
    }
}

std::ostream& CEmitter::write_c_type(std::ostream& out, const ValueType& type,
                                     const IrModule& module) {
    return std::visit(Overloaded{
        [&](ScalarType scalar) -> std::ostream& { return out << scalar_primitive(scalar).c_type; },
        [&](VecType vec) -> std::ostream& { return write_vec_type(out, vec); },
        [&](ByteSliceType) -> std::ostream& { return out << c_text::slice_type; },
        [&](OptionalType type) -> std::ostream& {
            if (const auto* scalar = std::get_if<ScalarType>(&type.payload)) {
                return out << c_text::optional_type_prefix << scalar_primitive(*scalar).name;
            }
            if (const auto* record = std::get_if<RecordType>(&type.payload)) {
                return out << c_text::optional_type_prefix << c_text::optional_record << module.records_.at(record->index).name;
            }
            if (std::holds_alternative<UnitType>(type.payload)) {
                return out << c_text::optional_type_prefix << c_text::void_type;
            }
            return write_byte_pointer(out);
        },
        [&](ResultType type) -> std::ostream& {
            const auto payload_name = [&](AggregateType payload) -> std::string_view {
                if (const auto* record = std::get_if<RecordType>(&payload)) {
                    return module.records_.at(record->index).name;
                }
                return module.variants_.at(std::get<VariantType>(payload).index).name;
            };
            const bool error_variant = std::holds_alternative<VariantType>(type.error);
            out << c_text::result_type_prefix;
            if (!type.ok) {
                return out << c_text::void_type << c_text::result_name_separator
                           << (error_variant ? c_text::result_variant_kind : c_text::result_record_kind)
                           << c_text::result_name_separator << payload_name(type.error);
            }
            const bool ok_variant = std::holds_alternative<VariantType>(*type.ok);
            if (ok_variant || error_variant) {
                out << (ok_variant ? c_text::result_variant_kind : c_text::result_record_kind)
                    << (error_variant ? c_text::result_variant_kind : c_text::result_record_kind)
                    << c_text::result_name_separator;
            }
            const auto ok = payload_name(*type.ok);
            return out << ok.size() << c_text::result_name_separator << ok
                       << c_text::result_name_separator << payload_name(type.error);
        },
        [&](RecordType type) -> std::ostream& {
            return out << c_text::record_type_prefix << module.records_.at(type.index).name;
        },
        [&](VariantType type) -> std::ostream& {
            return out << c_text::variant_type_prefix << module.variants_.at(type.index).name;
        },
        [&](OwnedBytePtr) -> std::ostream& { return write_byte_pointer(out); },
        [&](RecordPtr type) -> std::ostream& {
            if (!type.writable) out << c_text::const_prefix;
            return write_c_type(out, type.record, module) << '*';
        },
        [&](UnitType) -> std::ostream& { return out << scalar_primitive(ScalarType::U8).c_type; },
    }, type);
}

void CEmitter::write_return_type(std::ostream& out, const ValueType& type, const IrModule& module) {
    if (std::holds_alternative<UnitType>(type)) out << c_text::void_type;
    else write_c_type(out, type, module);
}

struct CEmitter::FunctionOutput {
    explicit FunctionOutput(std::size_t register_count) : used(register_count) {}

    std::ostringstream text;

    std::ostream& write_use(std::ostream& out, IrModule::Reg reg) {
        used[reg.id] = true;
        return IrWriter::write_register(out, reg.id);
    }

    std::ostream& write_value(std::ostream& out, const IrModule::Value& value) {
        if (const auto* reg = std::get_if<IrModule::Reg>(&value)) return write_use(out, *reg);
        return IrWriter::write_value(out, value, Emit::C);
    }

    std::ostream& write_array(std::ostream& out, const IrModule::ValueOrBuffer& array) {
        if (const auto* buffer = std::get_if<IrModule::VecBufferRef>(&array)) {
            return write_use(out, buffer->storage);
        }
        return write_value(out, std::get<IrModule::Value>(array));
    }

    void write_values(std::ostream& out, const std::vector<IrModule::Value>& values) {
        writer_text::write_comma_list(out, values.size(), [&](std::size_t i) {
            write_value(out, values[i]);
        });
    }

    void defer_discard(std::size_t indent, std::size_t id) {
        discards.push_back({static_cast<std::size_t>(text.tellp()), indent, id});
    }

    void flush_to(std::ostream& out) const {
        const auto source = text.str();
        const std::string_view contents = source;
        std::size_t start = 0;
        for (const auto& discard : discards) {
            if (used[discard.id]) continue;
            out << contents.substr(start, discard.offset - start);
            IrWriter::write_register(IrWriter::write_indent(out, discard.indent) << c_text::discard, discard.id)
                << c_text::statement_end;
            start = discard.offset;
        }
        out << contents.substr(start);
    }

private:
    struct PendingDiscard { std::size_t offset; std::size_t indent; std::size_t id; };
    std::vector<bool> used;
    std::vector<PendingDiscard> discards;
};

std::ostream& CEmitter::write_function_symbol(std::ostream& out, const IrModule& module, FunctionId id) const {
    const auto& fn = module.functions_.at(id.index);
    if (fn.is_specialization) return out << specialization_prefix_ << id.index;
    return out << c_symbol_prefix << fn.name;
}

void CEmitter::write_signature(std::ostream& out, const IrModule& module, FunctionId id) const {
    const auto& fn = module.functions_.at(id.index);
    if (!fn.exported) out << c_text::internal_prefix << ' ';
    write_return_type(out, fn.result_type, module);
    write_function_symbol(out << ' ', module, id) << '(';
    if (fn.parameters.empty()) out << c_text::void_type;
    writer_text::write_comma_list(out, fn.parameters.size(), [&](std::size_t i) {
        IrWriter::write_register(write_c_type(out, fn.parameters[i], module) << ' ', i);
    });
    out << ')';
}

void CEmitter::write_function(std::ostream& out, const IrModule& module, FunctionId id) const {
    const auto& fn = module.functions_.at(id.index);
    write_signature(out, module, id);
    out << c_text::block_open;
    FunctionOutput body(fn.register_count);
    body.text.copyfmt(out);
    for (std::size_t i = 0; i < fn.parameters.size(); ++i) {
        body.defer_discard(c_text::indent_width, i);
    }
    write_region(body, module, fn, fn.entry.value(), c_text::indent_width, std::nullopt);
    body.flush_to(out);
    out << c_text::block_end;
}

bool CEmitter::write_bounds_check(FunctionOutput& body, std::size_t indent,
                                  const IrModule::Value& value, std::uint32_t bound) {
    auto& out = body.text;
    const auto* constant = std::get_if<IrModule::Constant>(&value);
    if (bound == 0 || (constant && constant->value >= bound)) {
        IrWriter::write_indent(out, indent) << c_text::abort_statement;
        return false;
    }
    if (!constant) {
        body.write_value(IrWriter::write_indent(out, indent) << c_text::if_prefix, value)
            << c_text::bounds_operator << bound << c_text::condition_end << c_text::abort_statement;
    }
    return true;
}

void CEmitter::write_condition(FunctionOutput& body, const IrModule& module,
                               const IrModule::Condition& condition, std::size_t indent) {
    auto& out = body.text;
    const auto* tagged = std::get_if<IrModule::TaggedCondition>(&condition);
    const auto& subject = tagged ? tagged->subject : std::get<IrModule::Value>(condition);
    body.write_value(IrWriter::write_indent(out, indent) << c_text::if_prefix, subject);
    if (tagged && std::holds_alternative<ResultType>(tagged->subject_type)) {
        out << '.' << c_text::present_member << c_text::equal
            << result_status(static_cast<ResultCase>(tagged->first_case));
    } else if (tagged) {
        const auto* variant = std::get_if<VariantType>(&tagged->subject_type);
        const auto present = variant ? module.variants_.at(variant->index).compact_payload()
                                     : std::optional{optional_case_index(OptionalCase::Some)};
        if (present) {
            if (!is_nullable_owner(tagged->subject_type)) out << '.' << c_text::present_member;
            if (tagged->first_case != *present) out << c_text::is_zero;
        } else {
            out << '.' << c_text::tag_member << c_text::equal << tagged->first_case;
        }
    }
    out << c_text::then_open;
}

void CEmitter::write_tagged_binding(FunctionOutput& body, const IrModule& module,
                                      const IrModule::TaggedCondition& condition, bool first_case, std::size_t indent) {
    auto& out = body.text;
    const auto& binding = first_case ? condition.first : condition.second;
    if (!binding) return;
    write_c_type(IrWriter::write_indent(out, indent), binding->type, module);
    IrWriter::write_register(out << ' ', binding->reg.id) << writer_text::assignment;
    if (std::holds_alternative<UnitType>(binding->type)) {
        out << '0' << c_text::statement_end;
        body.defer_discard(indent, binding->reg.id);
        return;
    }
    body.write_value(out, condition.subject);
    if (!is_nullable_owner(condition.subject_type)) out << '.' << c_text::payload_member;
    const auto case_index = first_case ? condition.first_case : *condition.second_case;
    if (std::holds_alternative<ResultType>(condition.subject_type)) {
        out << '.' << result_member(static_cast<ResultCase>(case_index));
    } else if (const auto* variant = std::get_if<VariantType>(&condition.subject_type);
               variant && !module.variants_.at(variant->index).compact_payload()) {
        out << '.' << c_text::case_member_prefix << case_index;
    }
    out << c_text::statement_end;
    body.defer_discard(indent, binding->reg.id);
}

bool CEmitter::write_instruction(FunctionOutput& body, const IrModule& module,
                                 const IrModule::Function& fn, const IrModule::Instruction& instruction,
                                 std::size_t indent) const {
    auto& out = body.text;
    const auto declare = [&] {
        write_c_type(IrWriter::write_indent(out, indent), instruction.type, module);
        IrWriter::write_register(out << ' ', instruction.dest.id);
    };
    const auto initialize = [&](const auto& expression) {
        declare();
        out << writer_text::assignment;
        const bool scalar = std::holds_alternative<ScalarType>(instruction.type);
        if (scalar) write_c_type(out << '(', instruction.type, module) << c_text::cast_operand_open;
        expression();
        if (scalar) out << ')';
        out << c_text::statement_end;
    };
    const auto checked = [&](BinaryOp op, const IrModule::Value& left, const IrModule::Value& right) {
        declare();
        out << c_text::statement_end;
        IrWriter::write_indent(out, indent) << c_text::if_prefix << binary_primitive(op).overflow_builtin << '(';
        body.write_value(out, left) << writer_text::list_separator;
        body.write_value(out, right) << writer_text::list_separator << '&';
        body.write_use(out, instruction.dest) << ')' << c_text::condition_end << c_text::abort_statement;
    };
    return std::visit(Overloaded{
        [&](const IrModule::InitLocal& local) {
            initialize([&] { body.write_value(out, local.value); });
            return true;
        },
        [&](const IrModule::ReadLocal& local) {
            initialize([&] { body.write_use(out, local.local); });
            return true;
        },
        [&](IrModule::BorrowLocal borrow) {
            initialize([&] { body.write_use(out << '&', borrow.local); });
            return true;
        },
        [&](const IrModule::Binary& op) {
            const bool integer = is_integer(instruction.type);
            if (integer && is_overflow_checked(op.op)) {
                checked(op.op, op.left, op.right);
                return true;
            }
            const bool shift = op.op == BinaryOp::ShiftLeft;
            const auto width = shift ? scalar_primitive(std::get<ScalarType>(instruction.type)).bits : 0u;
            if (shift && !write_bounds_check(body, indent, op.right, width)) return false;
            initialize([&] {
                if (shift) {
                    const auto carrier = width <= scalar_primitive(ScalarType::U32).bits
                        ? ScalarType::U32 : ScalarType::U64;
                    out << '(' << scalar_primitive(carrier).c_type << ')';
                }
                body.write_value(out, op.left) << ' ' << binary_primitive(op.op).symbol << ' ';
                body.write_value(out, op.right);
            });
            return true;
        },
        [&](const IrModule::UnaryNegation& negate) {
            if (is_integer(instruction.type)) {
                checked(BinaryOp::Subtract, IrModule::Constant{std::get<ScalarType>(instruction.type), 0},
                        negate.operand);
            } else {
                initialize([&] { body.write_value(out << c_text::negate_open, negate.operand) << ')'; });
            }
            return true;
        },
        [&](const IrModule::ZeroExtend& extend) {
            initialize([&] { body.write_value(out, extend.from); });
            return true;
        },
        [&](const IrModule::Select& select) {
            const auto& choice = fn.choices.at(select.index);
            const auto* tagged = std::get_if<IrModule::TaggedCondition>(&choice.condition);
            declare();
            out << c_text::statement_end;
            write_condition(body, module, choice.condition, indent);
            const auto branch_indent = indent + c_text::indent_width;
            if (tagged) write_tagged_binding(body, module, *tagged, true, branch_indent);
            write_region(body, module, fn, choice.when_true, branch_indent, instruction.dest);
            IrWriter::write_indent(out, indent) << writer_text::else_branch;
            if (tagged) write_tagged_binding(body, module, *tagged, false, branch_indent);
            write_region(body, module, fn, choice.when_false, branch_indent, instruction.dest);
            IrWriter::write_indent(out, indent) << c_text::block_end;
            return true;
        },
        [&](const IrModule::MakeTagged& value) {
            if (is_nullable_owner(instruction.type)) {
                initialize([&] {
                    if (value.payload) body.write_value(out, *value.payload);
                    else out << '0';
                });
                return true;
            }
            declare();
            out << c_text::aggregate_initializer_open;
            if (const auto* variant = std::get_if<VariantType>(&instruction.type);
                variant && !module.variants_.at(variant->index).compact_payload()) {
                out << '.' << c_text::tag_member << writer_text::assignment << value.case_index;
                if (value.payload) {
                    out << writer_text::list_separator << '.' << c_text::payload_member << writer_text::assignment
                        << c_text::result_designator_open << c_text::case_member_prefix << value.case_index
                        << writer_text::assignment;
                    body.write_value(out, *value.payload) << '}';
                }
            } else if (const auto* result = std::get_if<ResultType>(&instruction.type)) {
                const auto tag = static_cast<ResultCase>(value.case_index);
                out << '.' << c_text::present_member << writer_text::assignment << result_status(tag);
                if (tag != ResultCase::Ok || result->ok) {
                    out << writer_text::list_separator << '.' << c_text::payload_member << '.'
                        << result_member(tag) << writer_text::assignment;
                    body.write_value(out, *value.payload);
                }
            } else if (const auto* optional = std::get_if<OptionalType>(&instruction.type);
                       optional && std::holds_alternative<UnitType>(optional->payload)) {
                out << (value.payload ? '1' : '0');
            } else if (value.payload) {
                body.write_value(out << '1' << writer_text::list_separator, *value.payload);
            } else {
                out << '0';
            }
            out << c_text::aggregate_end;
            return true;
        },
        [&](const IrModule::MakeRecord& value) {
            declare();
            body.write_values(out << c_text::aggregate_initializer_open, value.fields);
            out << c_text::aggregate_end;
            return true;
        },
        [&](const IrModule::ReadField& field) {
            const auto& definition = module.records_.at(field.type.index);
            initialize([&] {
                if (std::holds_alternative<RecordPtr>(instruction.type)) out << '&';
                body.write_value(out, field.receiver)
                    << (field.indirect ? c_text::pointer_member : c_text::value_member)
                    << c_text::record_field_prefix << definition.fields.at(field.index).name;
            });
            return true;
        },
        [&](IrModule::ReplaceRecord replace) {
            initialize([&] { body.write_value(out << '*', replace.receiver); });
            body.write_value(IrWriter::write_indent(out, indent) << '*', replace.receiver)
                << writer_text::assignment;
            body.write_value(out, replace.value) << c_text::statement_end;
            return true;
        },
        [&](const IrModule::MakeVec& vec) {
            declare();
            out << c_text::vec_initializer_open;
            if (vec.elements.empty()) out << '0';
            body.write_values(out, vec.elements);
            out << c_text::vec_initializer_end;
            return true;
        },
        [&](const StaticBytes& literal) {
            declare();
            out << c_text::statement_end;
            IrWriter::write_indent(out, indent) << c_text::scope_open;
            const auto inner = indent + c_text::indent_width;
            write_c_type(IrWriter::write_indent(out, inner) << c_text::static_const_prefix,
                         ScalarType::U8, module)
                << ' ' << c_text::literal_storage << c_text::static_array_open;
            if (literal.bytes.empty()) out << '0';
            IrWriter::write_bytes(out, literal.bytes);
            out << c_text::aggregate_end;
            IrWriter::write_register(IrWriter::write_indent(out, inner), instruction.dest.id)
                << writer_text::assignment << '(';
            write_c_type(out, instruction.type, module)
                << c_text::compound_literal_open << c_text::literal_storage << writer_text::list_separator
                << literal.bytes.size() << c_text::aggregate_end;
            IrWriter::write_indent(out, indent) << c_text::block_end;
            return true;
        },
        [&](const IrModule::Borrow& borrow) {
            declare();
            body.write_array(out << c_text::aggregate_initializer_open, borrow.array)
                << '.' << writer_text::bytes_member
                << writer_text::list_separator << borrow.length << c_text::aggregate_end;
            return true;
        },
        [&](const IrModule::MakeSlice& slice) {
            declare();
            body.write_value(out << c_text::aggregate_initializer_open, slice.address)
                << writer_text::list_separator;
            body.write_value(out, slice.length) << c_text::aggregate_end;
            return true;
        },
        [&](const IrModule::StoreByte& store) {
            initialize([&] { body.write_value(out, store.address); });
            body.write_use(IrWriter::write_indent(out, indent), instruction.dest) << '[';
            body.write_value(out, store.offset) << ']' << writer_text::assignment;
            body.write_value(out, store.byte) << c_text::statement_end;
            return true;
        },
        [&](const IrModule::CopyBytes& copy) {
            initialize([&] { body.write_value(out, copy.destination); });
            body.write_value(IrWriter::write_indent(out, indent) << c_text::if_prefix, copy.count)
                << c_text::condition_end << c_text::copy_call;
            body.write_use(out, instruction.dest);
            body.write_value(out << c_text::pointer_offset, copy.offset) << writer_text::list_separator;
            body.write_value(out, copy.source) << '.' << writer_text::bytes_member;
            body.write_value(out << c_text::pointer_offset, copy.begin) << writer_text::list_separator;
            body.write_value(out, copy.count) << ')' << c_text::statement_end;
            return true;
        },
        [&](IrModule::RecordBytes view) {
            declare();
            body.write_value(out << c_text::aggregate_initializer_open << c_text::record_byte_address, view.value);
            body.write_value(out << writer_text::list_separator << c_text::sizeof_prefix, view.value)
                << c_text::aggregate_end;
            return true;
        },
        [&](IrModule::ReadRecord read) {
            const bool optional = std::holds_alternative<OptionalType>(instruction.type);
            const auto write_item = [&](std::ostream& destination) -> std::ostream& {
                body.write_use(destination, instruction.dest);
                if (optional) destination << '.' << c_text::payload_member;
                return destination;
            };
            declare();
            out << (optional ? c_text::zero_initializer : c_text::statement_end);
            body.write_value(IrWriter::write_indent(out, indent) << c_text::if_prefix, read.index)
                << (optional ? c_text::less_than : c_text::bounds_operator);
            body.write_value(out, read.bytes) << '.' << writer_text::length_member << c_text::divide;
            write_item(out << c_text::sizeof_prefix);
            if (optional) out << c_text::then_open;
            else out << c_text::condition_end << c_text::abort_statement;
            const auto inner = optional ? indent + c_text::indent_width : indent;
            IrWriter::write_indent(out, inner) << c_text::copy_call << '&';
            write_item(out) << writer_text::list_separator;
            body.write_value(out, read.bytes) << '.' << writer_text::bytes_member << c_text::pointer_offset;
            body.write_value(out, read.index) << c_text::multiply;
            write_item(out << c_text::sizeof_prefix) << writer_text::list_separator;
            write_item(out << c_text::sizeof_prefix) << ')' << c_text::statement_end;
            const auto check_tags = [&](const auto& self, const ValueType& type, const std::string& item,
                                        std::size_t depth) -> void {
                if (const auto* record = std::get_if<RecordType>(&type)) {
                    for (const auto& field : module.records_[record->index].fields) {
                        if (needs_tag_validation(module.records_, field.type)) {
                            self(self, field.type, item + '.' + std::string(c_text::record_field_prefix) + field.name, depth);
                        }
                    }
                    return;
                }
                const auto& cases = module.variants_[std::get<VariantType>(type).index].cases;
                const auto tag = item + '.' + std::string(c_text::tag_member);
                IrWriter::write_indent(out, depth) << c_text::if_prefix << tag << c_text::bounds_operator
                    << cases.size() << c_text::condition_end << c_text::abort_statement;
                for (std::size_t i = 0; i < cases.size(); ++i) {
                    const auto& payload = cases[i].payload;
                    if (!payload || !needs_tag_validation(module.records_, *payload)) continue;
                    const auto slot = item + '.' + std::string(c_text::payload_member) + '.' +
                        std::string(c_text::case_member_prefix) + std::to_string(i);
                    IrWriter::write_indent(out, depth)
                        << c_text::if_prefix << tag << c_text::equal << i << c_text::then_open;
                    self(self, *payload, slot, depth + c_text::indent_width);
                    IrWriter::write_indent(out, depth) << c_text::block_end;
                }
            };
            const auto type = optional ? optional_payload_type(std::get<OptionalType>(instruction.type)) : instruction.type;
            if (needs_tag_validation(module.records_, type)) {
                std::ostringstream item;
                IrWriter::write_register(item, instruction.dest.id);
                if (optional) item << '.' << c_text::payload_member;
                check_tags(check_tags, type, item.str(), inner);
            }
            if (optional) {
                body.write_use(IrWriter::write_indent(out, inner), instruction.dest)
                    << '.' << c_text::present_member << c_text::set_present << c_text::statement_end;
                IrWriter::write_indent(out, indent) << c_text::block_end;
            }
            return true;
        },
        [&](const IrModule::SliceLen& length) {
            initialize([&] { body.write_value(out, length.slice) << '.' << writer_text::length_member; });
            return true;
        },
        [&](const IrModule::Index& index) {
            if (!index.length) {
                body.write_value(IrWriter::write_indent(out, indent) << c_text::if_prefix, index.index)
                    << c_text::bounds_operator;
                body.write_array(out, index.array) << '.' << writer_text::length_member
                    << c_text::condition_end << c_text::abort_statement;
            } else if (fits_unsigned_width(*index.length, scalar_primitive(index.index_type).bits) &&
                       !write_bounds_check(body, indent, index.index, *index.length)) {
                return false;
            }
            initialize([&] {
                body.write_array(out, index.array)
                    << '.' << vec_member(std::get<ScalarType>(instruction.type)) << '[';
                body.write_value(out, index.index) << ']';
            });
            return true;
        },
        [&](const IrModule::Call& call) {
            initialize([&] {
                const bool unit = std::holds_alternative<UnitType>(instruction.type);
                if (unit) out << '(';
                write_call(body, module, call);
                if (unit) out << c_text::unit_call_value_suffix;
            });
            return true;
        },
    }, instruction.node);
}

void CEmitter::write_region(FunctionOutput& body, const IrModule& module, const IrModule::Function& fn,
                            const IrModule::Region& region, std::size_t indent,
                            std::optional<IrModule::Reg> into) const {
    auto& out = body.text;
    if (!write_steps(body, module, fn, region.body, indent)) return;
    IrWriter::write_indent(out, indent);
    if (into) {
        IrWriter::write_register(out, into->id) << writer_text::assignment;
    } else if (std::holds_alternative<UnitType>(fn.result_type)) {
        out << c_text::return_void;
        return;
    } else {
        out << writer_text::return_prefix;
    }
    body.write_value(out, region.result) << c_text::statement_end;
}

bool CEmitter::write_steps(FunctionOutput& body, const IrModule& module, const IrModule::Function& fn,
                           const IrModule::Steps& steps, std::size_t indent) const {
    auto& out = body.text;
    for (const auto& step : steps) {
        const bool continues = std::visit(Overloaded{
            [&](const IrModule::Instruction& instruction) {
                if (!write_instruction(body, module, fn, instruction, indent)) return false;
                body.defer_discard(indent, instruction.dest.id);
                return true;
            },
            [&](const IrModule::SetLocal& assignment) {
                IrWriter::write_register(IrWriter::write_indent(out, indent), assignment.local.id)
                    << writer_text::assignment;
                body.write_value(out, assignment.value) << c_text::statement_end;
                return true;
            },
            [&](const IrModule::GuardReturn& guard) {
                write_condition(body, module, guard.condition, indent);
                const auto inner = indent + c_text::indent_width;
                const auto* tagged = std::get_if<IrModule::TaggedCondition>(&guard.condition);
                if (tagged) write_tagged_binding(body, module, *tagged, true, inner);
                write_region(body, module, fn, guard.when_true, inner, std::nullopt);
                IrWriter::write_indent(out, indent) << c_text::block_end;
                if (tagged) write_tagged_binding(body, module, *tagged, false, indent);
                return true;
            },
            [&](const IrModule::TrapIf& trap) {
                if (const auto* known = std::get_if<IrModule::Constant>(&trap.condition)) {
                    if (!known->value) return true;
                    IrWriter::write_indent(out, indent) << c_text::abort_statement;
                    return false;
                }
                body.write_value(IrWriter::write_indent(out, indent) << c_text::if_prefix, trap.condition)
                    << c_text::condition_end << c_text::abort_statement;
                return true;
            },
            [&](const IrModule::Loop& loop) {
                write_loop(body, module, fn, loop, indent);
                return true;
            },
        }, step.node);
        if (!continues) return false;
    }
    return true;
}

void CEmitter::write_loop(FunctionOutput& body, const IrModule& module, const IrModule::Function& fn,
                          const IrModule::Loop& loop, std::size_t indent) const {
    auto& out = body.text;
    IrWriter::write_indent(out, indent) << c_text::loop_open;
    const auto inner = indent + c_text::indent_width;
    const auto guard_indent = inner + c_text::indent_width;
    IrWriter::write_indent(out, inner) << c_text::scope_open;
    const bool has_condition = write_steps(body, module, fn, loop.condition.body, guard_indent);
    if (has_condition) {
        body.write_value(IrWriter::write_indent(out, guard_indent) << c_text::loop_guard, loop.condition.result)
            << c_text::condition_end << c_text::break_statement;
    }
    IrWriter::write_indent(out, inner) << c_text::block_end;
    if (has_condition) write_steps(body, module, fn, loop.body, inner);
    IrWriter::write_indent(out, indent) << c_text::block_end;
}

void CEmitter::write_call(FunctionOutput& body, const IrModule& module, const IrModule::Call& call) const {
    auto& out = body.text;
    const auto* native = std::get_if<NativeFunctionId>(&call.callee);
    const auto* imported = native ? &module.natives_.at(native->index) : nullptr;
    if (!imported) write_function_symbol(out, module, std::get<FunctionId>(call.callee));
    else if (imported->adapter == CAdapter::Value) {
        out << imported->symbol;
        return;
    } else if (imported->adapter == CAdapter::ByteRange) out << c_text::range_adapter << native->index;
    else {
        if (imported->adapter == CAdapter::Load) out << '*';
        out << imported->symbol;
    }
    out << '(';
    writer_text::write_comma_list(out, call.arguments.size(), [&](std::size_t i) {
        std::visit(Overloaded{
            [&](const IrModule::Value& value) {
                if (imported && imported->adapter == CAdapter::Buffer && i == 1) out << c_text::address_cast;
                body.write_value(out, value);
                if (imported && std::holds_alternative<ByteSliceType>(imported->parameters[i])) {
                    out << '.' << writer_text::bytes_member << writer_text::list_separator;
                    body.write_value(out, value) << '.' << writer_text::length_member;
                }
            },
            [&](IrModule::VecBufferRef buffer) {
                body.write_use(out, buffer.storage)
                    << '.' << writer_text::bytes_member << writer_text::list_separator << buffer.type.length;
            },
        }, call.arguments[i]);
    });
    out << ')';
}

void CEmitter::write_native_imports(std::ostream& out, const IrModule& module) {
    std::set<std::string_view> headers;
    for (const auto& native : module.natives_) {
        if (!native.header.empty() && headers.insert(native.header).second)
            out << c_text::include_header << native.header << c_text::include_end;
    }
    for (std::size_t index = 0; index < module.natives_.size(); ++index) {
        const auto& native = module.natives_[index];
        if (native.adapter != CAdapter::Direct) {
            const bool variable = native.adapter == CAdapter::Value;
            out << (variable ? c_text::value_check : c_text::import_check) << native.symbol;
            switch (native.adapter) {
            case CAdapter::Buffer: out << c_text::buffer_signature; break;
            case CAdapter::ByteRange: out << c_text::range_signature; break;
            case CAdapter::Load: out << c_text::load_signature; break;
            case CAdapter::Value: out << c_text::value_signature; break;
            case CAdapter::Direct: break;
            }
            out << c_text::adapter_check_end;
            if (native.adapter == CAdapter::ByteRange)
                out << c_text::internal_prefix << ' ' << scalar_primitive(ScalarType::USize).c_type << ' '
                    << c_text::range_adapter << index << c_text::range_parameters << native.symbol << c_text::range_call;
            continue;
        }
        const bool headerless = native.header.empty();
        if (headerless) out << c_text::external;
        else out << c_text::import_check << native.symbol << writer_text::list_separator;
        auto signature = [&](bool opaque) {
            if (opaque && is_nullable_owner(native.result_type)) out << c_text::opaque_pointer;
            else write_return_type(out, native.result_type, module);
            if (headerless) out << ' ' << native.symbol << '(';
            else out << c_text::function_pointer;
            if (native.parameters.empty()) out << c_text::void_type;
            writer_text::write_comma_list(out, native.parameters.size(), [&](std::size_t i) {
                if (const auto* type = std::get_if<NativeValueType>(&native.parameters[i])) {
                    if (opaque && std::holds_alternative<OwnedBytePtr>(*type)) out << c_text::opaque_pointer;
                    else write_c_type(out, native_value_type(*type), module);
                } else if (std::holds_alternative<NativeReadPointer>(native.parameters[i])) {
                    write_c_type(out << c_text::const_prefix, OwnedBytePtr{}, module);
                } else {
                    if (std::holds_alternative<ByteSliceType>(native.parameters[i])) out << c_text::const_prefix;
                    write_byte_pointer(out) << writer_text::list_separator;
                    write_c_type(out, ScalarType::USize, module);
                }
            });
        };
        signature(false);
        if (headerless) {
            out << ')' << c_text::statement_end;
            continue;
        }
        switch (native_abi(native)) {
        case NativeAbi::Exact: break;
        case NativeAbi::ByteIO: out << c_text::byte_io_signature; break;
        case NativeAbi::Digest32: out << c_text::digest_signature; break;
        case NativeAbi::OpaqueStorage:
            out << c_text::alternative_signature;
            signature(true);
            break;
        }
        out << c_text::import_check_end;
    }
}

struct CEmitter::PreludeRequirements {
    std::set<std::pair<ScalarType, std::uint32_t>> vector_layouts;
    std::set<ScalarType> optional_scalars;
    std::set<std::uint32_t> optional_records;
    std::set<std::pair<std::optional<AggregateType>, AggregateType>> result_layouts;
    bool uses_optional_void = false;
    bool uses_byte_slice = false;
    bool uses_usize = false;
    bool uses_isize = false;
    bool uses_floats = false;
    bool needs_abort = false;
    bool needs_memcpy = false;

    void collect(const IrModule& module) {
        for (const auto& record : module.records_) {
            for (const auto& field : record.fields) collect_type(field.type);
        }
        for (const auto& variant : module.variants_) {
            for (const auto& alternative : variant.cases) {
                if (alternative.payload) collect_type(*alternative.payload);
            }
        }
        for (const auto& native : module.natives_) {
            collect_type(native.result_type);
            for (const auto& parameter : native.parameters) {
                collect_scalar(native_scalar_type(parameter).value_or(ScalarType::USize));
            }
        }
        for (const auto& function : module.functions_) {
            collect_type(function.result_type);
            for (const auto& parameter : function.parameters) collect_type(parameter);
            if (function.entry) collect_steps(function.entry->body);
            for (const auto& choice : function.choices) {
                collect_steps(choice.when_true.body);
                collect_steps(choice.when_false.body);
            }
        }
    }

private:
    void collect_scalar(ScalarType scalar) {
        if (scalar == ScalarType::USize) uses_usize = true;
        if (scalar == ScalarType::ISize) uses_isize = true;
        if (scalar_primitive(scalar).kind == ScalarKind::Float) uses_floats = true;
    }

    void collect_type(const ValueType& type) {
        std::visit(Overloaded{
            [&](ScalarType scalar) { collect_scalar(scalar); },
            [&](VecType vec) {
                vector_layouts.emplace(vec.element, vec.length);
                collect_scalar(vec.element);
            },
            [&](ByteSliceType) { uses_byte_slice = true; },
            [&](OptionalType optional) {
                if (const auto* scalar = std::get_if<ScalarType>(&optional.payload)) {
                    optional_scalars.insert(*scalar);
                    collect_scalar(*scalar);
                } else if (const auto* record = std::get_if<RecordType>(&optional.payload)) {
                    optional_records.insert(record->index);
                } else if (std::holds_alternative<UnitType>(optional.payload)) {
                    uses_optional_void = true;
                }
            },
            [&](ResultType result) { result_layouts.emplace(result.ok, result.error); },
            [](RecordType) {},
            [](VariantType) {},
            [](OwnedBytePtr) {}, [](RecordPtr) {}, [](UnitType) {},
        }, type);
    }

    void collect_steps(const IrModule::Steps& steps) {
        for (const auto& step : steps) {
            std::visit(Overloaded{
                [&](const IrModule::Instruction& instruction) { collect_instruction(instruction); },
                [](const IrModule::SetLocal&) {},
                [&](const IrModule::GuardReturn& guard) { collect_steps(guard.when_true.body); },
                [&](const IrModule::TrapIf&) { needs_abort = true; },
                [&](const IrModule::Loop& loop) {
                    collect_steps(loop.condition.body);
                    collect_steps(loop.body);
                },
            }, step.node);
        }
    }

    void collect_instruction(const IrModule::Instruction& instruction) {
        collect_type(instruction.type);
        const bool integer_result = is_integer(instruction.type);
        if (const auto* binary = std::get_if<IrModule::Binary>(&instruction.node)) {
            collect_scalar(binary->operand_type);
            if (binary->op == BinaryOp::ShiftLeft || (integer_result && is_overflow_checked(binary->op))) {
                needs_abort = true;
            }
            return;
        }
        if (std::holds_alternative<IrModule::Index>(instruction.node) ||
            (integer_result && std::holds_alternative<IrModule::UnaryNegation>(instruction.node))) {
            needs_abort = true;
        }
        if (std::holds_alternative<IrModule::CopyBytes>(instruction.node) ||
            std::holds_alternative<IrModule::ReadRecord>(instruction.node)) needs_memcpy = true;
        if (std::holds_alternative<IrModule::ReadRecord>(instruction.node)) needs_abort = true;
    }
};

void CEmitter::write_prelude_headers(std::ostream& out, const PreludeRequirements& requirements) {
    const bool checks_pointer_width = requirements.uses_usize || requirements.uses_isize;
    out << c_text::integer_header;
    if (requirements.uses_byte_slice || checks_pointer_width) out << c_text::size_header;
    if (checks_pointer_width) out << c_text::limits_header;
    if (requirements.needs_abort) out << c_text::abort_header;
    if (requirements.uses_floats) out << c_text::float_profile;
    if (requirements.needs_memcpy) out << c_text::copy_header;
}

void CEmitter::write_type_layouts(std::ostream& out, const IrModule& module,
                                  const PreludeRequirements& requirements) {
    if (!requirements.result_layouts.empty()) out << c_text::result_status_definition;
    if (requirements.uses_byte_slice) {
        out << c_text::slice_guard << c_text::slice_type << c_text::inline_layout_open << c_text::const_prefix;
        write_byte_pointer(out) << ' ' << writer_text::bytes_member << c_text::inline_field_end;
        write_c_type(out, ScalarType::USize, module) << ' ' << writer_text::length_member << c_text::inline_field_end;
        out << c_text::aggregate_end << c_text::endif;
    }
    if (requirements.uses_usize) {
        out << c_text::size_width_assert << scalar_primitive(ScalarType::USize).bits << c_text::size_width_message;
    }
    if (requirements.uses_isize) {
        out << c_text::isize_width_assert << scalar_primitive(ScalarType::ISize).bits << c_text::isize_width_message;
    }
    for (const auto& [element, length] : requirements.vector_layouts) {
        // C11 needs at least one storage member even when the Zen vector is empty.
        write_vec_type(out, {element, length}) << c_text::inline_layout_open << scalar_primitive(element).c_type << ' '
            << vec_member(element) << '[' << std::max(std::uint32_t{1}, length) << ']'
            << c_text::inline_field_end << c_text::aggregate_end;
    }
    const auto write_layout_field = [&](const ValueType& type, std::string_view name,
                                        std::size_t indent = c_text::indent_width) {
        write_c_type(IrWriter::write_indent(out, indent), type, module) << ' ' << name << c_text::statement_end;
    };
    const auto write_tagged_layout = [&](const ValueType& type, const ValueType& payload) {
        write_c_type(out, type, module) << c_text::block_open;
        write_layout_field(ScalarType::Bool, c_text::present_member);
        if (!std::holds_alternative<UnitType>(payload)) write_layout_field(payload, c_text::payload_member);
        out << c_text::aggregate_end;
    };
    for (const auto payload : requirements.optional_scalars) write_tagged_layout(OptionalType{payload}, payload);
    if (requirements.uses_optional_void) write_tagged_layout(OptionalType{UnitType{}}, UnitType{});
    constexpr auto union_member_indent = 2 * c_text::indent_width;
    const auto write_record_layout = [&](RecordType type) {
        const auto& record = module.records_.at(type.index);
        out << c_text::record_type_prefix << record.name << c_text::block_open;
        for (const auto& field : record.fields) {
            write_c_type(out << c_text::indent, field.type, module)
                << ' ' << c_text::record_field_prefix << field.name << c_text::statement_end;
        }
        out << c_text::aggregate_end;
    };
    const auto write_variant_layout = [&](VariantType type) {
        const auto& variant = module.variants_[type.index];
        const auto& cases = variant.cases;
        if (const auto payload = variant.compact_payload()) {
            write_tagged_layout(type, *cases[*payload].payload);
            return;
        }
        write_c_type(out, type, module) << c_text::block_open;
        write_layout_field(ScalarType::U32, c_text::tag_member);
        if (std::any_of(cases.begin(), cases.end(), [](const auto& item) { return item.payload.has_value(); })) {
            out << c_text::indent << c_text::union_open;
            for (std::size_t index = 0; index < cases.size(); ++index) {
                if (const auto& payload = cases[index].payload) {
                    write_layout_field(*payload, std::string(c_text::case_member_prefix) + std::to_string(index),
                                       union_member_indent);
                }
            }
            out << c_text::indent << c_text::union_close << c_text::payload_member << c_text::statement_end;
        }
        out << c_text::aggregate_end;
    };
    for (const auto& type : module.layout_order_) {
        std::visit(Overloaded{write_record_layout, write_variant_layout}, type);
    }
    for (const auto id : requirements.optional_records) write_tagged_layout(OptionalType{RecordType{id}}, RecordType{id});
    for (const auto& [ok, error] : requirements.result_layouts) {
        const ResultType type{ok, error};
        write_c_type(out, type, module) << c_text::block_open;
        write_layout_field(ScalarType::Bool, c_text::present_member);
        out << c_text::indent << c_text::union_open;
        if (ok) write_layout_field(aggregate_value_type(*ok), c_text::ok_member, union_member_indent);
        write_layout_field(aggregate_value_type(error), c_text::error_member, union_member_indent);
        out << c_text::indent << c_text::union_close << c_text::payload_member << c_text::statement_end;
        out << c_text::aggregate_end;
    }
    if (requirements.uses_byte_slice || !requirements.vector_layouts.empty() || !requirements.optional_scalars.empty() ||
        !module.records_.empty() || !module.variants_.empty()) {
        out << '\n';
    }
}

void CEmitter::write_prelude(std::ostream& out, const IrModule& module) {
    PreludeRequirements requirements;
    requirements.collect(module);
    for (const auto& native : module.natives_)
        requirements.needs_abort |= native.adapter == CAdapter::ByteRange;

    write_prelude_headers(out, requirements);
    write_native_imports(out, module);
    out << '\n';
    write_type_layouts(out, module, requirements);
}

bool CEmitter::write(std::ostream& out, const IrModule& module) {
    const CEmitter emitter(module);
    write_prelude(out, module);
    if (module.functions_.size() > 1) {
        for (std::uint32_t i = 0; i < module.functions_.size(); ++i) {
            emitter.write_signature(out, module, FunctionId{i});
            out << c_text::statement_end;
        }
        out << '\n';
    }
    bool first_body = true;
    for (std::uint32_t i = 0; i < module.functions_.size(); ++i) {
        if (!module.functions_[i].entry) continue;
        if (!first_body) out << '\n';
        emitter.write_function(out, module, FunctionId{i});
        first_body = false;
    }
    return static_cast<bool>(out);
}

}  // namespace zen
