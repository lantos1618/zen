#pragma once

#include "diagnostic.hpp"

#include <tree_sitter/api.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace zen {

using ExprId = std::uint32_t;
struct ArgumentRange { std::uint32_t begin; std::uint32_t count; };
struct Argument { ExprId value; std::optional<Span> name; };

enum class NameUse { Value, MethodReceiver, FieldReceiver };
struct NameExpr { NameUse use = NameUse::Value; };
struct NumberLiteral { Span magnitude; bool negative; };
struct StringLiteral {};
struct BooleanLiteral { bool value; };
struct UnitValue {};
enum class BinaryOp { And, Or, ShiftLeft, Equal, NotEqual, LessThan, Add, Subtract, Multiply, Divide, Remainder };
constexpr bool is_equality(BinaryOp op) {
    return op == BinaryOp::Equal || op == BinaryOp::NotEqual;
}

constexpr bool is_overflow_checked(BinaryOp op) {
    return op == BinaryOp::Add || op == BinaryOp::Subtract || op == BinaryOp::Multiply;
}

constexpr bool is_division(BinaryOp op) {
    return op == BinaryOp::Divide || op == BinaryOp::Remainder;
}

constexpr bool accepts_float(BinaryOp op) {
    return is_equality(op) || is_overflow_checked(op) || op == BinaryOp::Divide || op == BinaryOp::LessThan;
}

struct BinaryExpr { BinaryOp op; ExprId left; ExprId right; bool propagates = false; };
struct Negate { ExprId operand; };
struct LogicalExpr { ExprId left; ExprId right; bool short_circuit_value; bool propagates = false; };
struct LogicalNot { ExprId operand; bool propagates = false; };
struct MethodCall { ExprId receiver; Span name; ArgumentRange arguments; };
struct FieldExpr { ExprId receiver; Span name; };
struct CallExpr { Span callee; ArgumentRange arguments; };
struct QualifiedCall { Span owner; Span member; ArgumentRange arguments; };
struct OptionalValue { std::optional<ExprId> value; };
enum class ResultCase : std::uint32_t { Ok = 0, Err = 1 };
struct ResultValue { ExprId value; ResultCase tag; };
struct TryResult { ExprId operand; };
struct MatchPayload { ExprId subject; ExprId scope_end; Span tag; };
struct TaggedArm {
    Span tag;
    std::optional<ExprId> binding;
    std::uint32_t case_index = 0;
    bool ignores_payload = false;
};
struct MatchExpr {
    ExprId subject;
    ExprId when_true;
    ExprId when_false;
    bool propagates = false;
};
struct TaggedMatchArm { TaggedArm pattern; ExprId value; };
struct TaggedFallback { Span pattern; ExprId value; };
struct TaggedMatch {
    ExprId subject;
    std::vector<TaggedMatchArm> arms;
    std::optional<TaggedFallback> fallback;
    bool propagates = false;
};
struct GenericCallExpr { std::uint32_t index; };
struct IndexExpr { ExprId array; ExprId index; };
struct TypeSyntaxId { std::uint32_t index; };

struct GenericCall {
    Span callee;
    std::vector<TypeSyntaxId> generic_arguments;
    ArgumentRange arguments;
};

struct Expr {
    Span span;
    std::variant<NameExpr, NumberLiteral, StringLiteral, BooleanLiteral, UnitValue, BinaryExpr, Negate, LogicalExpr, LogicalNot,
                 MethodCall, FieldExpr, CallExpr, QualifiedCall, OptionalValue, ResultValue, TryResult, MatchPayload,
                 MatchExpr, TaggedMatch, GenericCallExpr, IndexExpr> node;
};

struct NamedType {};
struct SelfType {};
struct AppliedType {
    Span name;
    std::vector<TypeSyntaxId> arguments;
};
struct UnitType {};
struct NumericTypeArgument {};

struct TypeSyntax {
    Span span;
    std::variant<NamedType, SelfType, AppliedType, UnitType, NumericTypeArgument> node;
};

struct Parameter {
    Span name;
    TypeSyntaxId annotation;
};

struct TypeParameter {
    Span name;
    std::optional<Span> trait;
};

struct RecordFieldDecl { Span name; TypeSyntaxId annotation; bool exported; bool writable; };
struct RecordDecl {
    Span name;
    bool exported;
    std::vector<RecordFieldDecl> fields;
    std::vector<TypeParameter> type_parameters;
};
struct TraitMethodDecl {
    Span name;
    std::vector<Parameter> parameters;
    TypeSyntaxId result;
};
struct TraitDecl {
    Span name;
    bool exported;
    std::vector<TraitMethodDecl> methods;
};
struct MethodBinding { Span method; std::variant<Span, std::size_t> target; };
struct ImplDecl {
    Span target;
    std::optional<Span> trait;
    std::vector<MethodBinding> methods;
};
struct VariantCaseDecl { Span name; std::optional<TypeSyntaxId> payload; };
struct VariantDecl {
    Span name;
    bool exported;
    std::vector<VariantCaseDecl> cases;
};
struct ConstantMember { Span name; Span literal; std::optional<TypeSyntaxId> integer_type; };
struct ConstantGroup { Span name; Span declaration; bool exported; std::vector<ConstantMember> members; };
struct CImport { Span header; Span symbol; };
struct JavaScriptImport { Span module; Span symbol; };
struct ForeignBinding { Span function; Span host; std::variant<CImport, JavaScriptImport> adapter; };
struct NativeDecl {
    Span name;
    std::vector<Parameter> parameters;
    TypeSyntaxId result;
};
struct ImportDecl { Span module; std::vector<Span> names; };

struct LetStmt { Span name; ExprId value; };
struct MutableLetStmt { Span name; ExprId value; std::optional<TypeSyntaxId> annotation; };
struct ExprStmt { ExprId value; };
struct ReturnGuard { ExprId condition; ExprId value; std::optional<TaggedArm> pattern; };

struct Stmt;
struct Block {
    Span span;
    std::vector<Stmt> statements;
    std::optional<ExprId> tail;
};

struct LoopStmt { ExprId condition; Block body; };

struct Stmt {
    Span span;
    std::variant<LetStmt, MutableLetStmt, ExprStmt, ReturnGuard, LoopStmt> node;
};

struct Function {
    Span name;
    bool exported;
    std::vector<TypeParameter> type_parameters;
    std::vector<Parameter> parameters;
    std::optional<TypeSyntaxId> return_annotation;
    std::optional<Block> body;
    // Statements in source order, then the tail. Each subtree is in postorder.
    std::vector<Expr> expressions;
    std::vector<Argument> arguments;
    std::vector<GenericCall> generic_calls;
    std::optional<Span> interface_definition;
    std::optional<std::string> derived_name = std::nullopt;

    [[nodiscard]] std::string_view symbol(std::string_view source) const {
        return derived_name ? std::string_view(*derived_name) : source_text(source, name);
    }
};

struct Ast {
    std::string source;
    std::vector<Function> functions;
    std::vector<TypeSyntax> type_syntax;
    std::vector<RecordDecl> records;
    std::vector<RecordDecl> generic_records;
    std::vector<TraitDecl> traits;
    std::vector<ImplDecl> implementations;
    std::vector<VariantDecl> variants;
    std::vector<ConstantGroup> constant_groups;
    std::vector<NativeDecl> natives;
    std::vector<ForeignBinding> foreign_bindings;
    std::vector<ImportDecl> imports;
    std::optional<Span> interface_source;
};

enum class SourceKind { Implementation, Interface };

[[nodiscard]] std::string decode_string_literal(std::string_view source, Span literal);

// Keep the Tree-sitter tree alive until this returns. The AST owns the source on success.
[[nodiscard]] std::variant<Ast, Diagnostic> read_ast(std::string&& source, TSNode root, SourceKind kind);

// Both roots use byte offsets in the same source buffer.
[[nodiscard]] std::variant<Ast, Diagnostic> read_module_ast(
    std::string&& source, TSNode implementation, TSNode interface);

// Token views borrow the source. Sorting declarations makes interface comparison order-independent.
using InterfaceDeclarations = std::vector<std::vector<std::string_view>>;
[[nodiscard]] std::variant<InterfaceDeclarations, Diagnostic> read_interface_declarations(
    std::string_view source, TSNode root);

}
