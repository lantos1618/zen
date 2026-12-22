#pragma once

#include "diagnostic.hpp"
#include "primitives.hpp"

#include <tree_sitter/api.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace zen {

enum class TargetOs { Posix, MacOS, Linux, Web, Windows };

struct TargetOsName {
    TargetOs os;
    std::string_view tag;
    std::string_view option;
};

inline constexpr TargetOsName target_os_names[] = {
    {TargetOs::Posix, "Posix", {}},  // Default when no target is specified.
    {TargetOs::Linux, "Linux", "linux"},
    {TargetOs::MacOS, "MacOS", "macos"},
    {TargetOs::Web, "Web", "web"},
    {TargetOs::Windows, "Windows", "windows"},
};

using ExprId = std::uint32_t;
struct ArgumentRange { std::uint32_t begin; std::uint32_t count; };
struct Argument { ExprId value; std::optional<Span> name; };

enum class NameUse { Value, MethodReceiver, FieldReceiver };
struct NameExpr { NameUse use = NameUse::Value; };
struct NumberLiteral { Span magnitude; bool negative; };
struct ByteLiteral {};
struct StringLiteral {};
struct TraitImplementations { Span trait; };
struct BooleanLiteral { bool value; };
struct UnitValue {};
struct BinaryExpr { BinaryOp op; ExprId left; ExprId right; bool propagates = false; };
struct Negate { ExprId operand; };
struct LogicalExpr { ExprId left; ExprId right; bool short_circuit_value; bool propagates = false; };
struct LogicalNot { ExprId operand; bool propagates = false; };
struct MethodCall { ExprId receiver; Span name; ArgumentRange arguments; };
struct FieldExpr { ExprId receiver; Span name; };
struct CallExpr { Span callee; ArgumentRange arguments; };
struct QualifiedCall { Span owner; Span member; ArgumentRange arguments; };
enum class ResultCase : std::uint32_t { Ok = 0, Err = 1 };
enum class OptionalCase : std::uint32_t { Some = 0, None = 1 };

constexpr std::uint32_t result_case_index(ResultCase tag) { return static_cast<std::uint32_t>(tag); }
constexpr std::uint32_t optional_case_index(OptionalCase tag) { return static_cast<std::uint32_t>(tag); }

enum class TaggedFamily { Optional, Result, Variant };
struct TaggedValue { std::optional<ExprId> payload; std::uint32_t case_index; TaggedFamily family; };
struct TryResult { ExprId operand; };
// A statement block owns its lexical scope. Expression arms end at scope_end.
struct MatchPayload { ExprId subject; std::optional<ExprId> scope_end; Span tag; };
struct TaggedArm {
    Span tag;
    std::optional<ExprId> binding;
    std::uint32_t case_index = 0;
    bool ignores_payload = false;
};
enum class MatchKind { Boolean, Tagged };
enum class BooleanCase : std::uint32_t { True, False };
struct MatchArm {
    ExprId value;
    std::optional<TaggedArm> pattern;
    Span span;
};
struct MatchExpr {
    ExprId subject;
    std::vector<MatchArm> arms;
    MatchKind kind = MatchKind::Boolean;
    bool propagates = false;

    bool has_fallback() const { return !arms.empty() && !arms.back().pattern; }
};
struct IndexExpr { ExprId array; ExprId index; };
struct TypeSyntaxId { std::uint32_t index; };

struct GenericCall {
    Span callee;
    std::vector<TypeSyntaxId> generic_arguments;
    ArgumentRange arguments;
};

struct Expr {
    Span span;
    std::variant<NameExpr, NumberLiteral, ByteLiteral, StringLiteral, BooleanLiteral, UnitValue, BinaryExpr, Negate, LogicalExpr, LogicalNot,
                 MethodCall, FieldExpr, CallExpr, QualifiedCall, TaggedValue, TryResult, MatchPayload,
                 MatchExpr, GenericCall, IndexExpr, TraitImplementations> node;
};

struct NamedType {};
struct TypeParameterRef {};
struct AppliedType {
    Span name;
    std::vector<TypeSyntaxId> arguments;
};
struct UnitType {};
struct NumericTypeArgument {};

struct TypeSyntax {
    Span span;
    std::variant<NamedType, TypeParameterRef, AppliedType, UnitType, NumericTypeArgument> node;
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
    Span receiver;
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
struct ConstantMember { Span name; Span literal; std::optional<TypeSyntaxId> integer_type; Span discriminant; };
using ConstantGroup = std::vector<ConstantMember>;
struct ConstantDecl {
    Span name;
    Span declaration;
    bool exported;
    std::variant<Span, ConstantGroup> value;
};
enum class CAdapter { Direct, Buffer, ByteRange, Load, Value };
struct CImport { std::optional<Span> header; Span symbol; CAdapter adapter; };
struct NativeDecl {
    Span name;
    std::vector<Parameter> parameters;
    TypeSyntaxId result;
    CImport binding;
};
enum class ImportScope { Local, Aggregate, Remote, Standard };
struct ImportDecl {
    Span module;
    std::vector<Span> names;
    ImportScope scope;
    Span path;
};

struct LetStmt { Span name; ExprId value; bool writable; std::optional<TypeSyntaxId> annotation; };
struct DeferredStmt { Span name; TypeSyntaxId type; bool writable; };
struct ExprStmt { ExprId value; };

struct Stmt;
struct Block {
    Span span;
    std::vector<Stmt> statements;
    std::optional<ExprId> tail;
};

struct ReturnGuard { ExprId condition; Block body; std::optional<TaggedArm> pattern; };
struct LoopStmt { ExprId condition; Block body; };

struct Stmt {
    Span span;
    std::variant<LetStmt, DeferredStmt, ExprStmt, ReturnGuard, LoopStmt> node;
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
    std::vector<ExprId> generic_calls;
    std::optional<Span> interface_definition;
    std::optional<std::string> derived_name = std::nullopt;
    std::optional<CImport> foreign = std::nullopt;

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
    std::vector<ConstantDecl> constants;
    std::vector<NativeDecl> natives;
    std::vector<ImportDecl> imports;
    std::optional<Span> interface_source;
};

enum class SourceKind { Implementation, Interface, PackageModule };
[[nodiscard]] std::vector<std::string> exported_names(std::string_view source, TSNode root);
[[nodiscard]] std::string decode_string_literal(std::string_view source, Span literal);

// Both trees use byte offsets in the same source buffer. The AST owns the source on success.
[[nodiscard]] std::variant<Ast, Diagnostic> read_ast(
    std::string&& source, TSNode root, SourceKind kind, TargetOs target_os, TSNode contract = {});

// Token views borrow the source. Sorting declarations makes interface comparison order-independent.
using InterfaceDeclarations = std::vector<std::vector<std::string_view>>;
[[nodiscard]] std::variant<InterfaceDeclarations, Diagnostic> read_interface_declarations(
    std::string_view source, TSNode root, TargetOs target_os);

}
