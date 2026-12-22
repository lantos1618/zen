#pragma once

#include "sema_types.hpp"

#include <optional>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace zen::sema_detail {

using FunctionNames = std::unordered_map<std::string_view, FunctionId>;
using MethodNames = std::unordered_map<std::string_view, FunctionNames>;

class GenericFunctions;

inline bool propagates_error(const CheckedNode& node) {
    if (const auto* call = std::get_if<CheckedCall>(&node)) return call->propagates;
    if (const auto* binary = std::get_if<BinaryExpr>(&node)) return binary->propagates;
    if (const auto* field = std::get_if<ReadField>(&node)) return field->propagates;
    if (const auto* logical = std::get_if<LogicalExpr>(&node)) return logical->propagates;
    if (const auto* logical = std::get_if<LogicalNot>(&node)) return logical->propagates;
    if (const auto* match = std::get_if<MatchExpr>(&node)) return match->propagates;
    return std::holds_alternative<TryResult>(node);
}

void check_ownership(const Function& ast, const CheckedFunction& function, const CheckedModule& module);

class BodyChecker {
public:
    BodyChecker(const Ast& ast, const Function& function,
                const FunctionNames& names, const RecordNames& records, CheckedModule& module,
                const MethodNames& methods, std::uint32_t first_native, GenericFunctions& generics,
                const TypeBindings* types = nullptr, const GenericFunctionScope* generic_scope = nullptr);

    void check(FunctionId id);

private:
    enum class NumericHint { Default, Signed, Float };

    struct PendingExpr {
        CheckedNode node;
        std::optional<ValueType> type;
        bool borrows_local = false;
        bool requires_immediate_use = false;
        NumericHint numeric_hint = NumericHint::Default;
    };

    struct MatchResult {
        std::optional<ValueType> type;
        bool untyped = false;
        bool borrows_local = false;
        bool propagates = false;
        NumericHint hint = NumericHint::Default;

        void include(const PendingExpr& value, Span span);
    };

    enum class Deferred { Immutable, Mutable };
    struct Binding {
        std::variant<CheckedNode, Deferred> node;
        ValueType type;
        bool borrows_local = false;
        bool accepts_bool_widening = false;
    };
    using Scope = std::unordered_map<std::string_view, Binding>;

    const Ast& ast_;
    std::string_view source_;
    const Function& function_;
    const FunctionNames& names_;
    const RecordNames& records_;
    CheckedModule& module_;
    const MethodNames& methods_;
    std::uint32_t first_native_;
    GenericFunctions& generics_;
    const TypeBindings* types_;
    const GenericFunctionScope* generic_scope_;
    std::vector<Scope> scopes_;
    std::vector<PendingExpr> pending_;
    ValueType return_type_ = UnitType{};
    std::uint32_t mutable_local_count_ = 0;

    const Binding* find_binding(std::string_view name) const;
    bool owns_record(RecordType type) const;
    bool can_call_bound_method(RecordType type, const BoundMethod& method) const;
    bool needs_ownership_check(const ValueType& type) const;
    bool bind_parameters(const std::vector<ValueType>& types);
    std::vector<CheckedStmt> check_statements(const Block& block, const ValueType& result,
                                              ScalarType default_integer);
    ValueType check_initializer(ExprId id, ScalarType default_integer);
    void constrain_local_value(ExprId value, const ValueType& type, bool accepts_bool_widening);
    static ScalarType default_numeric_type(NumericHint hint, ScalarType fallback);
    CheckedStmt check_let(const LetStmt& local, const ValueType& inferred);
    ValueType local_type(TypeSyntaxId annotation, bool allow_vector) const;
    CheckedStmt check_loop(const LoopStmt& loop, const ValueType& result, ScalarType default_integer);
    void check_return(ExprId value, const ValueType& result);
    Span slice_origin(ExprId value) const;

    void check_through(ExprId root);
    PendingExpr check_expr(const Expr& expr);
    PendingExpr check_name(Span name, NameUse use) const;
    PendingExpr trait_implementations(Span name) const;
    PendingExpr check_binary(const BinaryExpr& binary, Span span);
    PendingExpr check_tagged_value(TaggedValue value);
    PendingExpr check_try(TryResult attempt, Span span) const;
    PendingExpr check_qualified_call(const QualifiedCall& call, Span span);
    FunctionId infer_call(std::size_t generic, ArgumentRange arguments, Span use);
    PendingExpr check_function_call(FunctionId target, ArgumentRange arguments, Span span);
    struct ArgumentEffects { bool borrows_local = false; bool propagates = false; };
    ArgumentEffects check_call_arguments(ArgumentRange arguments, const CheckedFunction& callee, Span span);
    bool check_native_arguments(ArgumentRange arguments, const NativeFunction& function, Span span);
    void check_borrowed_pointer(ExprId id) const;
    bool check_argument(const Argument& argument, const ValueType& expected);
    void check_stored_slice(ExprId value) const;
    PendingExpr check_payload(const MatchPayload& payload);
    PendingExpr check_match(MatchExpr match, Span span);
    void constrain_match(const MatchExpr& match, const ValueType& type);
    std::uint32_t variant_tag(VariantType variant, Span tag) const;
    std::uint32_t tag_index(const ValueType& subject, Span tag, bool has_payload) const;
    PendingExpr check_call(const CallExpr& call, Span span);
    PendingExpr check_record(const CallExpr& call, RecordType type, Span span);
    PendingExpr check_field(const FieldExpr& field);
    std::uint32_t resolve_field(RecordType type, Span name) const;
    PendingExpr borrow_receiver(const PendingExpr& receiver, RecordPtr pointer, Span span) const;
    PendingExpr check_method(const MethodCall& call, Span span);
    PendingExpr check_generic_call(const GenericCall& call, Span span);
    PendingExpr check_record_storage(const GenericCall& call, Builtin operation, Span span);
    PendingExpr check_index(const IndexExpr& index);
    void constrain(ExprId id, const ValueType& type);
    void expect_unsigned_integer(ExprId id, const std::optional<ValueType>& type) const;
    void check_numeric_operand(ExprId id, const std::optional<ValueType>& type, BinaryOp op) const;
    void check_negate(ExprId operand, const ValueType& type) const;
};

}
