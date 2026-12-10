#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>

namespace zen {

inline constexpr std::string_view c_symbol_prefix = "zen_";

enum class ScalarType { Bool, U8, U16, U32, U64, USize, I8, I16, I32, I64, ISize, F32, F64, Count };
enum class ScalarKind { Boolean, Unsigned, Signed, Float };
enum class Builtin { SliceType, VecType, WidenU16, BorrowSlice, SliceLen, ResType, ResSome,
                     ResNone, MutSliceType, WidenUSize, OwnedPtrType, MutPtrType, PtrType,
                     BorrowHeapSlice, StoreByte, CopyBytes, ResOk, ResErr, ReplaceRecord,
                     RecordBytes, ReadRecord, RecordAt, Count };
enum class BuiltinKind { Type, Constructor, Method, Function };

struct ScalarPrimitive {
    ScalarType type;
    std::string_view name;
    unsigned bits;
    std::string_view c_type;
    ScalarKind kind;
};

[[nodiscard]] const ScalarPrimitive& scalar_primitive(ScalarType type);
[[nodiscard]] std::optional<ScalarType> find_scalar(std::string_view name);
[[nodiscard]] std::optional<Builtin> find_builtin(BuiltinKind kind, std::string_view name);
[[nodiscard]] std::string_view builtin_name(Builtin builtin);
[[nodiscard]] bool is_ascii_identifier(std::string_view name);

[[nodiscard]] constexpr bool fits_unsigned_width(std::uint64_t value, unsigned width) {
    return width > 0 &&
           (width >= std::numeric_limits<std::uint64_t>::digits || (value >> width) == 0);
}

[[nodiscard]] inline bool fits_integer_literal(ScalarType type, std::uint64_t magnitude, bool negative) {
    const auto& primitive = scalar_primitive(type);
    const unsigned width = primitive.bits;
    if (primitive.kind == ScalarKind::Signed) {
        return negative ? magnitude <= (std::uint64_t{1} << (width - 1))
                        : fits_unsigned_width(magnitude, width - 1);
    }
    return !negative && fits_unsigned_width(magnitude, width);
}

}
