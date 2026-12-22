#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace zen {

inline constexpr std::string_view c_symbol_prefix = "zen_";

enum class ScalarType { Bool, U8, U16, U32, U64, USize, I8, I16, I32, I64, ISize, F32, F64, Count };
enum class ScalarKind { Boolean, Unsigned, Signed, Float };
enum class BinaryOp { And, Or, ShiftLeft, Equal, NotEqual, LessThan, Add, Subtract, Multiply, Divide, Remainder, Count };
enum class Builtin { SliceType, VecType, WidenU16, BorrowSlice, SliceLen, ResType, ResSome,
                     ResNone, MutSliceType, WidenUSize, OwnedPtrType, OwnedType, MutPtrType, PtrType,
                     BorrowHeapSlice, StoreByte, CopyBytes, ResOk, ResErr, ReplaceRecord,
                     RecordBytes, ReadRecord, RecordAt, Implementations, UnitType, Count };
enum class BuiltinKind { Type, Constructor, Method, Function, MetaMethod };

struct ScalarPrimitive {
    ScalarType type;
    std::string_view name;
    unsigned bits;
    std::string_view c_type;
    ScalarKind kind;
};

struct BinaryPrimitive {
    BinaryOp op;
    std::string_view symbol;
    std::string_view ir;
    std::string_view ir_signed = {};
    std::string_view ir_float = {};
    std::string_view overflow_builtin = {};
};

[[nodiscard]] const BinaryPrimitive& binary_primitive(BinaryOp op);
[[nodiscard]] std::optional<BinaryOp> find_binary_op(std::string_view symbol);
[[nodiscard]] std::string_view binary_ir_opcode(BinaryOp op, ScalarType type);

constexpr bool is_equality(BinaryOp op) { return op == BinaryOp::Equal || op == BinaryOp::NotEqual; }
constexpr bool is_division(BinaryOp op) { return op == BinaryOp::Divide || op == BinaryOp::Remainder; }
inline bool is_overflow_checked(BinaryOp op) { return !binary_primitive(op).overflow_builtin.empty(); }
inline bool accepts_float(BinaryOp op) { return !binary_primitive(op).ir_float.empty(); }

[[nodiscard]] const ScalarPrimitive& scalar_primitive(ScalarType type);
[[nodiscard]] std::optional<ScalarType> find_scalar(std::string_view name);
[[nodiscard]] std::optional<Builtin> find_builtin(BuiltinKind kind, std::string_view name);
[[nodiscard]] std::string_view builtin_name(Builtin builtin);
[[nodiscard]] bool is_ascii_identifier(std::string_view name);

[[nodiscard]] constexpr bool fits_unsigned_width(std::uint64_t value, unsigned width) {
    return width > 0 &&
           (width >= std::numeric_limits<std::uint64_t>::digits || (value >> width) == 0);
}

[[nodiscard]] constexpr std::uint64_t signed_min_magnitude(unsigned width) {
    return std::uint64_t{1} << (width - 1);
}

[[nodiscard]] inline bool fits_integer_literal(ScalarType type, std::uint64_t magnitude, bool negative) {
    const auto& primitive = scalar_primitive(type);
    const unsigned width = primitive.bits;
    if (primitive.kind == ScalarKind::Signed) {
        const auto limit = signed_min_magnitude(width);
        return negative ? magnitude <= limit : magnitude < limit;
    }
    return !negative && fits_unsigned_width(magnitude, width);
}

}
