#include "primitives.hpp"

#include "diagnostic.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace zen {
namespace {

constexpr unsigned linux_arm64_pointer_bits = 64;

constexpr std::array scalar_primitives{
    ScalarPrimitive{ScalarType::Bool, "bool", 1, "_Bool", ScalarKind::Boolean},
    ScalarPrimitive{ScalarType::U8, "u8", 8, "uint8_t", ScalarKind::Unsigned},
    ScalarPrimitive{ScalarType::U16, "u16", 16, "uint16_t", ScalarKind::Unsigned},
    ScalarPrimitive{ScalarType::U32, "u32", 32, "uint32_t", ScalarKind::Unsigned},
    ScalarPrimitive{ScalarType::U64, "u64", 64, "uint64_t", ScalarKind::Unsigned},
    ScalarPrimitive{ScalarType::USize, "usize", linux_arm64_pointer_bits, "size_t", ScalarKind::Unsigned},
    ScalarPrimitive{ScalarType::I8, "i8", 8, "int8_t", ScalarKind::Signed},
    ScalarPrimitive{ScalarType::I16, "i16", 16, "int16_t", ScalarKind::Signed},
    ScalarPrimitive{ScalarType::I32, "i32", 32, "int32_t", ScalarKind::Signed},
    ScalarPrimitive{ScalarType::I64, "i64", 64, "int64_t", ScalarKind::Signed},
    ScalarPrimitive{ScalarType::ISize, "isize", linux_arm64_pointer_bits, "ptrdiff_t", ScalarKind::Signed},
    ScalarPrimitive{ScalarType::F32, "f32", 32, "float", ScalarKind::Float},
    ScalarPrimitive{ScalarType::F64, "f64", 64, "double", ScalarKind::Float},
};

constexpr std::array binary_primitives{
    BinaryPrimitive{BinaryOp::And, "&", "and"},
    BinaryPrimitive{BinaryOp::Or, "|", "or"},
    BinaryPrimitive{BinaryOp::ShiftLeft, "<<", "shl"},
    BinaryPrimitive{BinaryOp::Equal, "==", "eq", {}, "eq"},
    BinaryPrimitive{BinaryOp::NotEqual, "!=", "ne", {}, "ne"},
    BinaryPrimitive{BinaryOp::LessThan, "<", "ult", "slt", "flt"},
    BinaryPrimitive{BinaryOp::Add, "+", "checked_add", {}, "fadd", "__builtin_add_overflow"},
    BinaryPrimitive{BinaryOp::Subtract, "-", "checked_sub", {}, "fsub", "__builtin_sub_overflow"},
    BinaryPrimitive{BinaryOp::Multiply, "*", "checked_mul", {}, "fmul", "__builtin_mul_overflow"},
    BinaryPrimitive{BinaryOp::Divide, "/", "udiv", "sdiv", "fdiv"},
    BinaryPrimitive{BinaryOp::Remainder, "%", "urem", "srem"},
};

struct BuiltinPrimitive {
    BuiltinKind kind;
    Builtin id;
    std::string_view name;
};

constexpr std::array builtin_primitives{
    BuiltinPrimitive{BuiltinKind::Type, Builtin::SliceType, "Slice"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::VecType, "Vec"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::WidenU16, "as_u16"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::BorrowSlice, "slice"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::SliceLen, "len"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::ResType, "Res"},
    BuiltinPrimitive{BuiltinKind::Constructor, Builtin::ResSome, "Some"},
    BuiltinPrimitive{BuiltinKind::Constructor, Builtin::ResNone, "None"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::MutSliceType, "MutSlice"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::WidenUSize, "as_usize"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::OwnedPtrType, "OwnedPtr"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::OwnedType, "Owned"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::MutPtrType, "MutPtr"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::PtrType, "Ptr"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::BorrowHeapSlice, "slice_unchecked"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::StoreByte, "store_byte_unchecked"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::CopyBytes, "copy_from_unchecked"},
    BuiltinPrimitive{BuiltinKind::Constructor, Builtin::ResOk, "Ok"},
    BuiltinPrimitive{BuiltinKind::Constructor, Builtin::ResErr, "Err"},
    BuiltinPrimitive{BuiltinKind::Method, Builtin::ReplaceRecord, "replace"},
    BuiltinPrimitive{BuiltinKind::Function, Builtin::RecordBytes, "record_bytes"},
    BuiltinPrimitive{BuiltinKind::Function, Builtin::ReadRecord, "read_record"},
    BuiltinPrimitive{BuiltinKind::Function, Builtin::RecordAt, "record_at"},
    BuiltinPrimitive{BuiltinKind::MetaMethod, Builtin::Implementations, "implementations"},
    BuiltinPrimitive{BuiltinKind::Type, Builtin::UnitType, "void"},
};

constexpr bool is_identifier_start(char ch) {
    return ch == '_' || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

template <typename Entries, typename Key>
constexpr bool ordered_ids(const Entries& entries, Key id) {
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (static_cast<std::size_t>(id(entries[i])) != i) return false;
    }
    return true;
}

template <typename Entries, typename Key>
constexpr bool unique_keys(const Entries& entries, Key key) {
    for (std::size_t i = 0; i < entries.size(); ++i) {
        for (std::size_t j = i + 1; j < entries.size(); ++j) {
            if (key(entries[i]) == key(entries[j])) return false;
        }
    }
    return true;
}

static_assert(scalar_primitives.size() == static_cast<std::size_t>(ScalarType::Count));
static_assert(ordered_ids(scalar_primitives, [](const ScalarPrimitive& item) { return item.type; }));
static_assert(unique_keys(scalar_primitives, [](const ScalarPrimitive& item) { return item.name; }));
static_assert(binary_primitives.size() == static_cast<std::size_t>(BinaryOp::Count));
static_assert(ordered_ids(binary_primitives, [](const BinaryPrimitive& item) { return item.op; }));
static_assert(unique_keys(binary_primitives, [](const BinaryPrimitive& item) { return item.symbol; }));
static_assert(builtin_primitives.size() == static_cast<std::size_t>(Builtin::Count));
static_assert(ordered_ids(builtin_primitives, [](const BuiltinPrimitive& item) { return item.id; }));
static_assert(unique_keys(builtin_primitives, [](const BuiltinPrimitive& item) {
    return std::pair{item.kind, item.name};
}));

static_assert(fits_unsigned_width(0xffffffff, 32));
static_assert(!fits_unsigned_width(0x100000000, 32));
static_assert(fits_unsigned_width(0x100000000, 64));
static_assert(fits_unsigned_width(std::numeric_limits<std::uint64_t>::max(), 64));

}  // namespace

const BinaryPrimitive& binary_primitive(BinaryOp op) {
    const auto index = static_cast<std::size_t>(op);
    if (index >= binary_primitives.size()) fail_internal(InternalErrorCode::UnknownBinaryOperation);
    return binary_primitives[index];
}

std::optional<BinaryOp> find_binary_op(std::string_view symbol) {
    for (const auto& primitive : binary_primitives) {
        if (primitive.symbol == symbol) return primitive.op;
    }
    return std::nullopt;
}

std::string_view binary_ir_opcode(BinaryOp op, ScalarType type) {
    const auto& entry = binary_primitive(op);
    const auto kind = scalar_primitive(type).kind;
    if (kind == ScalarKind::Float && !entry.ir_float.empty()) return entry.ir_float;
    if (kind == ScalarKind::Signed && !entry.ir_signed.empty()) return entry.ir_signed;
    return entry.ir;
}

bool is_ascii_identifier(std::string_view name) {
    return !name.empty() && is_identifier_start(name.front()) &&
           std::all_of(name.begin() + 1, name.end(), [](char ch) {
               return is_identifier_start(ch) || (ch >= '0' && ch <= '9');
           });
}

const ScalarPrimitive& scalar_primitive(ScalarType type) {
    const auto index = static_cast<std::size_t>(type);
    if (index >= scalar_primitives.size()) fail_internal(InternalErrorCode::UnknownScalarType);
    return scalar_primitives[index];
}

std::optional<ScalarType> find_scalar(std::string_view name) {
    for (const auto& scalar : scalar_primitives) {
        if (scalar.name == name) return scalar.type;
    }
    return std::nullopt;
}

std::optional<Builtin> find_builtin(BuiltinKind kind, std::string_view name) {
    for (const auto& builtin : builtin_primitives) {
        if (builtin.kind == kind && builtin.name == name) return builtin.id;
    }
    return std::nullopt;
}

std::string_view builtin_name(Builtin id) {
    const auto index = static_cast<std::size_t>(id);
    if (index >= builtin_primitives.size()) fail_internal(InternalErrorCode::UnknownBuiltin);
    return builtin_primitives[index].name;
}

}  // namespace zen
