#pragma once

#include "ast.hpp"
#include "primitives.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace zen {

struct VecType {
    ScalarType element;
    std::uint32_t length;

    friend constexpr bool operator==(VecType a, VecType b) { return a.element == b.element && a.length == b.length; }
    friend constexpr bool operator!=(VecType a, VecType b) { return !(a == b); }
};

struct ByteSliceType {
    friend constexpr bool operator==(ByteSliceType, ByteSliceType) { return true; }
    friend constexpr bool operator!=(ByteSliceType, ByteSliceType) { return false; }
};

struct RecordType {
    std::uint32_t index;

    friend constexpr bool operator==(RecordType a, RecordType b) { return a.index == b.index; }
    friend constexpr bool operator!=(RecordType a, RecordType b) { return !(a == b); }
    friend constexpr bool operator<(RecordType a, RecordType b) { return a.index < b.index; }
};

struct OwnedBytePtr {
    friend constexpr bool operator==(OwnedBytePtr, OwnedBytePtr) { return true; }
    friend constexpr bool operator!=(OwnedBytePtr, OwnedBytePtr) { return false; }
};

struct RecordPtr {
    RecordType record;
    bool writable;

    friend constexpr bool operator==(RecordPtr a, RecordPtr b) {
        return a.record == b.record && a.writable == b.writable;
    }
    friend constexpr bool operator!=(RecordPtr a, RecordPtr b) { return !(a == b); }
};

constexpr bool operator==(UnitType, UnitType) { return true; }
constexpr bool operator!=(UnitType, UnitType) { return false; }

using OptionalPayload = std::variant<ScalarType, RecordType, OwnedBytePtr, UnitType>;
struct OptionalType {
    OptionalPayload payload;

    friend constexpr bool operator==(OptionalType a, OptionalType b) { return a.payload == b.payload; }
    friend constexpr bool operator!=(OptionalType a, OptionalType b) { return !(a == b); }
};

struct VariantType {
    std::uint32_t index;

    friend constexpr bool operator==(VariantType a, VariantType b) { return a.index == b.index; }
    friend constexpr bool operator!=(VariantType a, VariantType b) { return !(a == b); }
    friend constexpr bool operator<(VariantType a, VariantType b) { return a.index < b.index; }
};

using AggregateType = std::variant<RecordType, VariantType>;

struct ResultType {
    std::optional<AggregateType> ok; // A void success carries no storage.
    AggregateType error;

    friend constexpr bool operator==(ResultType a, ResultType b) { return a.ok == b.ok && a.error == b.error; }
    friend constexpr bool operator!=(ResultType a, ResultType b) { return !(a == b); }
};

using ValueType = std::variant<ScalarType, VecType, ByteSliceType, OptionalType, ResultType, RecordType,
                               VariantType, OwnedBytePtr, RecordPtr, UnitType>;

struct ReceiverPtr { bool writable; };
struct OptionalReceiver {};
struct TraitResult {
    using Payload = std::variant<TypeParameterRef, AggregateType>;
    std::optional<Payload> ok;
    Payload error;
};
using TraitType = std::variant<TypeParameterRef, ReceiverPtr, OptionalReceiver, TraitResult, ValueType>;

struct TraitMethod {
    std::string name;
    std::vector<TraitType> parameters;
    TraitType result;
};

struct FunctionId { std::uint32_t index; };
struct BoundMethod {
    std::string name;
    FunctionId function;
    bool exported;
    std::optional<std::size_t> trait = std::nullopt;
};
struct ScalarImplementation {
    ScalarType receiver;
    std::vector<BoundMethod> methods;
    bool exported;
};
struct CheckedTrait {
    std::string name;
    bool exported;
    std::vector<TraitMethod> methods;
    std::vector<ScalarImplementation> scalars;
};

struct RecordField {
    std::string name;
    ValueType type;
    bool exported;
    bool writable;
    std::size_t owner_offset;
    bool owned_integer;
};
using GenericType = std::variant<ScalarType, RecordType>;
struct GenericRecordInstance {
    std::size_t declaration;
    std::vector<GenericType> arguments;
    Span application;
};
struct StorageShape {
    std::size_t owners = 0;
    bool borrows_bytes = false;
};

struct RecordDefinition {
    std::string name;
    bool exported;
    std::vector<RecordField> fields;
    std::vector<BoundMethod> methods;
    StorageShape storage{};
    std::optional<GenericRecordInstance> instance;
    std::vector<std::size_t> traits{};
    bool checks_variant_tags = false;

    [[nodiscard]] std::optional<std::uint32_t> find_field(std::string_view name) const;
};

[[nodiscard]] bool needs_tag_validation(const std::vector<RecordDefinition>& records, const ValueType& type);

inline constexpr std::size_t binary_case_count = 2;

constexpr std::optional<std::uint32_t> guard_fallback(std::size_t count, std::uint32_t matched) {
    if (count != binary_case_count || matched >= count) return std::nullopt;
    return 1 - matched;
}

struct VariantCase { std::string name; std::optional<ValueType> payload; };
struct VariantDefinition {
    std::string name;
    std::vector<VariantCase> cases;
    bool exported;
    StorageShape storage{};

    [[nodiscard]] std::optional<std::uint32_t> compact_payload() const {
        if (cases.size() != binary_case_count || cases[0].payload.has_value() == cases[1].payload.has_value()) {
            return std::nullopt;
        }
        return cases[0].payload ? 0u : 1u;
    }
};
[[nodiscard]] std::optional<ValueType> tagged_payload(
    const ValueType& type, const std::vector<VariantDefinition>& variants, std::uint32_t case_index);
[[nodiscard]] std::size_t tagged_case_count(const ValueType& type, const std::vector<VariantDefinition>& variants);

[[nodiscard]] bool can_infer_from(const ValueType& type);
[[nodiscard]] bool can_store_mutable_local(const ValueType& type);

[[nodiscard]] inline ValueType optional_payload_type(OptionalType type) {
    return std::visit([](auto value) -> ValueType { return value; }, type.payload);
}

[[nodiscard]] inline ValueType aggregate_value_type(AggregateType type) {
    return std::visit([](auto value) -> ValueType { return value; }, type);
}

[[nodiscard]] inline ValueType success_type(const ResultType& type) {
    return type.ok ? aggregate_value_type(*type.ok) : ValueType{UnitType{}};
}

constexpr bool operator==(const ValueType& type, ScalarType scalar) {
    const auto* value = std::get_if<ScalarType>(&type);
    return value && *value == scalar;
}

constexpr bool operator!=(const ValueType& type, ScalarType scalar) {
    return !(type == scalar);
}

inline bool is_integer(const ValueType& type) {
    const auto* scalar = std::get_if<ScalarType>(&type);
    if (!scalar) return false;
    const auto kind = scalar_primitive(*scalar).kind;
    return kind == ScalarKind::Unsigned || kind == ScalarKind::Signed;
}

inline bool is_unsigned_integer(const ValueType& type) {
    const auto* scalar = std::get_if<ScalarType>(&type);
    return scalar && scalar_primitive(*scalar).kind == ScalarKind::Unsigned;
}

inline bool is_number(const ValueType& type) {
    const auto* scalar = std::get_if<ScalarType>(&type);
    return scalar && *scalar != ScalarType::Bool;
}

struct ParameterRef { std::uint32_t index; };
struct LocalRef { ExprId definition; };
struct MutableLocalRef { std::uint32_t index; ExprId initializer; };
struct BorrowRecord { std::variant<ParameterRef, LocalRef, MutableLocalRef> source; };
struct IntegerConstant { std::uint64_t value; bool negative = false; };
struct FloatConstant { double value; };
struct StaticBytes { std::string bytes; };
struct TypedIntegerConstant { ScalarType type; IntegerConstant literal; };
using ConstantValue = std::variant<StaticBytes, TypedIntegerConstant>;
using CheckedConstantGroup = std::vector<std::pair<std::string, ConstantValue>>;
struct CheckedConstant {
    std::string name;
    bool exported;
    std::variant<StaticBytes, CheckedConstantGroup> value;
};
struct Widen { ExprId value; };
struct NativeFunctionId { std::uint32_t index; };
using CallTarget = std::variant<FunctionId, NativeFunctionId>;
struct CheckedCall { CallTarget callee; ArgumentRange arguments; bool propagates; };
struct MakeFixedVec { ArgumentRange elements; };
struct BorrowByteVec {
    std::variant<ExprId, MutableLocalRef> owner;
    std::uint32_t length;
};
struct BorrowHeapSlice { ExprId address; ExprId length; };
struct StoreByte { ExprId address; ExprId offset; ExprId byte; };
struct CopyBytes { ExprId destination; ExprId offset; ExprId source; ExprId begin; ExprId count; };
struct RecordBytes { ExprId value; };
struct ReadRecord { ExprId bytes; ExprId index; };
struct SliceLength { ExprId slice; };
struct FieldInit { std::uint32_t index; ExprId value; };
struct MakeRecord { std::vector<FieldInit> fields; };  // Source evaluation order.
struct ReadField { ExprId receiver; RecordType record; std::uint32_t index; bool propagates; };
struct ReplaceRecord { ExprId receiver; ExprId value; };

using CheckedNode = std::variant<
    ParameterRef,
    LocalRef,
    MutableLocalRef,
    BorrowRecord,
    IntegerConstant,
    FloatConstant,
    StaticBytes,
    BooleanLiteral,
    UnitValue,
    BinaryExpr,
    Negate,
    LogicalExpr,
    LogicalNot,
    Widen,
    CheckedCall,
    TaggedValue,
    TryResult,
    MatchExpr,
    MakeFixedVec,
    BorrowByteVec,
    BorrowHeapSlice,
    StoreByte,
    CopyBytes,
    RecordBytes,
    ReadRecord,
    SliceLength,
    MakeRecord,
    ReadField,
    ReplaceRecord,
    IndexExpr
>;

struct CheckedExpr {
    Span span;
    ValueType type;
    CheckedNode node;
};

struct CheckedLet { ExprId value; };
struct CheckedAssignment { MutableLocalRef local; ExprId value; ValueType type; bool initializes; };
struct CheckedStmt;
struct CheckedGuard {
    ExprId condition;
    ExprId value;
    std::optional<TaggedArm> pattern;
    std::vector<CheckedStmt> body;
};
struct CheckedLoop { ExprId condition; std::vector<CheckedStmt> body; };
struct CheckedStmt {
    std::variant<ExprId, CheckedLet, CheckedAssignment, CheckedGuard, CheckedLoop> node;
};

struct CheckedFunction {
    std::string name;
    bool exported;
    std::vector<ValueType> parameters;
    ValueType result_type;

    // Expression IDs are local to this function and keep their AST indices.
    std::optional<ExprId> tail;
    std::vector<CheckedExpr> expressions;
    std::vector<ExprId> arguments;  // Indexed by CheckedCall::arguments.
    std::vector<CheckedStmt> statements;
    std::uint32_t mutable_local_count = 0;
    bool is_specialization = false;
};

struct NativeWriteBuffer {};
struct NativeReadPointer {};
using NativeValueType = std::variant<ScalarType, OwnedBytePtr, OptionalType>;
using NativeParameter =
    std::variant<NativeValueType, ByteSliceType, NativeWriteBuffer, NativeReadPointer>;

[[nodiscard]] inline ValueType native_value_type(const NativeValueType& type) {
    return std::visit([](auto value) -> ValueType { return value; }, type);
}

[[nodiscard]] inline std::optional<ScalarType> native_scalar_type(const NativeParameter& parameter) {
    if (const auto* value = std::get_if<NativeValueType>(&parameter)) {
        if (const auto* scalar = std::get_if<ScalarType>(value)) return *scalar;
    }
    return std::nullopt;
}

struct NativeFunction {
    std::string name;
    std::string header;
    std::string symbol;
    std::vector<NativeParameter> parameters;
    ValueType result_type;
    CAdapter adapter;
};

namespace sema_detail { struct RecordNames; struct GenericFunctionScope; }

struct GenericRecordDefinition {
    std::shared_ptr<const Ast> source;
    const RecordDecl* declaration;
    std::shared_ptr<const sema_detail::RecordNames> scope;
};

struct GenericFunctionDefinition {
    std::shared_ptr<const Ast> source;
    const Function* declaration;
    std::shared_ptr<const sema_detail::GenericFunctionScope> scope;
    std::vector<std::pair<std::size_t, std::size_t>> trait_bounds{};
};

struct ModuleIndex {
    std::size_t records;
    std::size_t traits;
    std::size_t functions;
    std::size_t templates;
    std::size_t generic_functions;
    std::size_t variants;
    std::size_t constants;
};
struct ModuleRange { ModuleIndex begin; ModuleIndex end; };

struct CheckedModule {
    std::vector<CheckedFunction> functions;
    std::uint32_t first_local_function = 0;
    std::vector<RecordDefinition> records;
    std::uint32_t first_local_record = 0;
    std::vector<CheckedTrait> traits;
    std::vector<AggregateType> layout_order;  // By-value dependencies first.
    std::vector<VariantDefinition> variants;
    std::vector<CheckedConstant> constants;
    std::size_t first_local_variant = 0;
    std::vector<NativeFunction> natives;
    std::vector<GenericRecordDefinition> templates;
    std::vector<GenericFunctionDefinition> generic_functions;
    std::size_t first_local_template = 0;
    std::vector<ModuleRange> imports;

    [[nodiscard]] bool owns_record_declaration(RecordType type) const {
        const auto& instance = records.at(type.index).instance;
        return type.index >= first_local_record &&
            (!instance || instance->declaration >= first_local_template);
    }

    [[nodiscard]] std::optional<RecordType> find_record(std::string_view name) const;
    [[nodiscard]] bool implements_trait(RecordType record, std::size_t trait) const;
    [[nodiscard]] bool implements_trait(ScalarType scalar, std::size_t trait) const;
    [[nodiscard]] std::optional<VariantType> find_variant(std::string_view name) const;
    [[nodiscard]] std::optional<std::size_t> find_trait(std::string_view name) const;
    [[nodiscard]] std::optional<NativeFunctionId> find_native(
        std::string_view name, std::uint32_t first_native) const;
};

[[nodiscard]] std::variant<CheckedModule, Diagnostic> check(
    const std::shared_ptr<const Ast>& source, CheckedModule siblings = {},
    const std::vector<ModuleRange>& imports = {});

}
