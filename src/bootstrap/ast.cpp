#include "ast.hpp"

#include "package.hpp"
#include "primitives.hpp"
#include "../host/tree_sitter_error.hpp"

#include <algorithm>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace zen {
namespace {

namespace node_kind {

constexpr std::string_view array_literal = "array_literal";
constexpr std::string_view binary_expression = "binary_expression";
constexpr std::string_view block = "block";
constexpr std::string_view boolean_literal = "boolean_literal";
constexpr std::string_view braced_enum_body = "braced_enum_body";
constexpr std::string_view braced_variant = "braced_variant";
constexpr std::string_view call_expression = "call_expression";
constexpr std::string_view c_symbol = "c_symbol";
constexpr std::string_view declaration = "declaration";
constexpr std::string_view destructure_pattern = "destructure_pattern";
constexpr std::string_view enum_body = "enum_body";
constexpr std::string_view expression_statement = "expression_statement";
constexpr std::string_view ffi_binding = "ffi_binding";
constexpr std::string_view function = "function";
constexpr std::string_view function_signature = "function_signature";
constexpr std::string_view generic_type = "generic_type";
constexpr std::string_view identifier = "identifier";
constexpr std::string_view import_declaration = "import_declaration";
constexpr std::string_view import_name = "import_name";
constexpr std::string_view impl_declaration = "impl_declaration";
constexpr std::string_view impl_signature = "impl_signature";
constexpr std::string_view index_expression = "index_expression";
constexpr std::string_view let_statement = "let_statement";
constexpr std::string_view match_arm = "match_arm";
constexpr std::string_view match_expression = "match_expression";
constexpr std::string_view member_expression = "member_expression";
constexpr std::string_view named_argument = "named_argument";
constexpr std::string_view number_literal = "number_literal";
constexpr std::string_view parenthesized_expression = "parenthesized_expression";
constexpr std::string_view return_guard_statement = "return_guard_statement";
constexpr std::string_view path_pattern = "path_pattern";
constexpr std::string_view source_file = "source_file";
constexpr std::string_view self_type = "self_type";
constexpr std::string_view string_literal = "string_literal";
constexpr std::string_view struct_body = "struct_body";
constexpr std::string_view try_expression = "try_expression";
constexpr std::string_view unit = "unit";
constexpr std::string_view unary_expression = "unary_expression";
constexpr std::string_view variant_payload = "variant_payload";
constexpr std::string_view wildcard_pattern = "wildcard_pattern";
constexpr std::string_view while_statement = "while_statement";

constexpr std::string_view ampersand = "&";
constexpr std::string_view logical_and = "&&";
constexpr std::string_view logical_or = "||";
constexpr std::string_view colon = ":";
constexpr std::string_view comma = ",";
constexpr std::string_view double_colon = "::";
constexpr std::string_view dot = ".";
constexpr std::string_view equals = "=";
constexpr std::string_view exclamation = "!";
constexpr std::string_view equal_equal = "==";
constexpr std::string_view not_equal = "!=";
constexpr std::string_view less_than = "<";
constexpr std::string_view plus = "+";
constexpr std::string_view minus = "-";
constexpr std::string_view star = "*";
constexpr std::string_view slash = "/";
constexpr std::string_view percent = "%";
constexpr std::string_view mutable_equals = "::=";
constexpr std::string_view true_literal = "true";
constexpr std::string_view pipe = "|";
constexpr std::string_view shift_left = "<<";
constexpr std::string_view impl = "impl";

}  // namespace node_kind

namespace field_name {

constexpr std::string_view arguments = "arguments";
constexpr std::string_view array = "array";
constexpr std::string_view binder = "binder";
constexpr std::string_view body = "body";
constexpr std::string_view bound = "bound";
constexpr std::string_view condition = "condition";
constexpr std::string_view discriminant = "discriminant";
constexpr std::string_view error = "error";
constexpr std::string_view exported = "exported";
constexpr std::string_view function = "function";
constexpr std::string_view header = "header";
constexpr std::string_view host = "host";
constexpr std::string_view adapter = "adapter";
constexpr std::string_view index = "index";
constexpr std::string_view left = "left";
constexpr std::string_view module = "module";
constexpr std::string_view method = "method";
constexpr std::string_view mutability = "mutability";
constexpr std::string_view name = "name";
constexpr std::string_view object = "object";
constexpr std::string_view op = "operator";
constexpr std::string_view operand = "operand";
constexpr std::string_view parameters = "parameters";
constexpr std::string_view payload = "payload";
constexpr std::string_view pattern = "pattern";
constexpr std::string_view property = "property";
constexpr std::string_view return_type = "return_type";
constexpr std::string_view right = "right";
constexpr std::string_view subject = "subject";
constexpr std::string_view symbol = "symbol";
constexpr std::string_view target = "target";
constexpr std::string_view trait = "trait";
constexpr std::string_view type = "type";
constexpr std::string_view type_arguments = "type_arguments";
constexpr std::string_view type_parameters = "type_parameters";
constexpr std::string_view value = "value";

}  // namespace field_name

TSNode field(TSNode node, std::string_view name) {
    if (ts_node_is_null(node)) return {};
    return ts_node_child_by_field_name(node, name.data(),
                                      static_cast<std::uint32_t>(name.size()));
}

bool is(TSNode node, std::string_view kind) {
    return !ts_node_is_null(node) && kind == ts_node_type(node);
}

Span span(TSNode node) {
    return {ts_node_start_byte(node), ts_node_end_byte(node)};
}

void require(bool condition, TSNode node, DiagnosticCode code) {
    if (!condition) {
        throw Diagnostic{code, ts_node_is_null(node) ? Span{} : span(node)};
    }
}

void require_source_file(TSNode root) {
    require(is(root, node_kind::source_file), root, DiagnosticCode::InvalidSyntax);
    if (ts_node_has_error(root)) {
        throw Diagnostic{DiagnosticCode::InvalidSyntax, span(first_syntax_error(root))};
    }
}

Span identifier(TSNode node) {
    require(is(node, node_kind::identifier), node, DiagnosticCode::ExpectedIdentifier);
    return span(node);
}

TSNode only_child(TSNode node, DiagnosticCode code) {
    TSNode result{};
    for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) {
        const auto child = ts_node_named_child(node, i);
        if (!ts_node_is_extra(child)) {
            require(ts_node_is_null(result), child, code);
            result = child;
        }
    }
    require(!ts_node_is_null(result), node, code);
    return result;
}

template <typename Read>
auto read_children(TSNode node, Read read) {
    std::vector<decltype(read(TSNode{}))> children;
    const auto count = ts_node_named_child_count(node);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto child = ts_node_named_child(node, i);
        if (!ts_node_is_extra(child)) children.push_back(read(child));
    }
    return children;
}

ExprId append(Function& fn, Expr expr) {
    const auto id = static_cast<ExprId>(fn.expressions.size());
    fn.expressions.push_back(expr);
    return id;
}

BinaryOp read_binary_op(TSNode node) {
    if (is(node, node_kind::ampersand)) return BinaryOp::And;
    if (is(node, node_kind::pipe)) return BinaryOp::Or;
    if (is(node, node_kind::shift_left)) return BinaryOp::ShiftLeft;
    if (is(node, node_kind::equal_equal)) return BinaryOp::Equal;
    if (is(node, node_kind::not_equal)) return BinaryOp::NotEqual;
    if (is(node, node_kind::less_than)) return BinaryOp::LessThan;
    if (is(node, node_kind::plus)) return BinaryOp::Add;
    if (is(node, node_kind::minus)) return BinaryOp::Subtract;
    if (is(node, node_kind::star)) return BinaryOp::Multiply;
    if (is(node, node_kind::slash)) return BinaryOp::Divide;
    if (is(node, node_kind::percent)) return BinaryOp::Remainder;
    throw Diagnostic{DiagnosticCode::UnsupportedOperator, span(node)};
}

struct ReadContext {
    std::string_view source;
    Ast& ast;
};

enum class TryPlacement { Nested, LocalValue, StatementCall, CallArgument };

ExprId read_expr(Function& fn, const ReadContext& context, TSNode node, TryPlacement placement = TryPlacement::Nested);
TypeSyntaxId read_type(Ast& ast, TSNode node);
std::vector<TypeParameter> read_type_parameters(TSNode declaration, bool exported);

std::vector<TypeSyntaxId> read_type_arguments(Ast& ast, TSNode node) {
    return read_children(node, [&](TSNode argument) { return read_type(ast, argument); });
}

ArgumentRange read_arguments(Function& fn, const ReadContext& context, TSNode args,
                             bool accept_names = false, std::optional<ExprId> receiver = {}, bool allow_try = false) {
    // Stage these arguments so nested calls cannot split the parent's contiguous range.
    const auto call_arguments = read_children(args, [&](TSNode arg) {
        std::optional<Span> name;
        if (accept_names && is(arg, node_kind::named_argument)) {
            name = identifier(field(arg, field_name::name));
            arg = field(arg, field_name::value);
        }
        const auto placement = allow_try && !name ? TryPlacement::CallArgument : TryPlacement::Nested;
        return Argument{read_expr(fn, context, arg, placement), name};
    });
    const ArgumentRange range{static_cast<std::uint32_t>(fn.arguments.size()),
                              static_cast<std::uint32_t>(call_arguments.size() + receiver.has_value())};
    if (receiver) fn.arguments.push_back({*receiver, std::nullopt});
    fn.arguments.insert(fn.arguments.end(), call_arguments.begin(), call_arguments.end());
    return range;
}

struct ArmBody { ExprId value; std::optional<ExprId> payload; };

ArmBody read_arm_body(Function& fn, const ReadContext& context, ExprId subject, Span tag,
                      std::optional<Span> binding, TSNode value, TryPlacement placement = TryPlacement::Nested) {
    std::optional<ExprId> payload;
    if (binding) payload = append(fn, {*binding, MatchPayload{subject, 0, tag}});
    const auto expression = read_expr(fn, context, value, placement);
    if (payload) std::get<MatchPayload>(fn.expressions.at(*payload).node).scope_end = expression;
    return {expression, payload};
}

Expr read_match(Function& fn, const ReadContext& context, TSNode node, TryPlacement placement) {
    const auto subject = field(node, field_name::subject);
    const auto subject_id = read_expr(fn, context, subject);
    const auto arm_placement = placement == TryPlacement::Nested ? placement : TryPlacement::CallArgument;
    std::optional<ExprId> when_true;
    std::optional<ExprId> when_false;
    TaggedMatch tagged{subject_id, {}, std::nullopt};
    std::unordered_set<std::string_view> tags;
    std::optional<bool> boolean_match;
    for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) {
        const auto branch = ts_node_named_child(node, i);
        if (ts_node_is_extra(branch) || ts_node_eq(branch, subject)) continue;
        const auto arm = only_child(branch, DiagnosticCode::ExpectedMatchArms);
        const auto pattern = field(arm, field_name::pattern);
        require(is(arm, node_kind::match_arm), arm, DiagnosticCode::ExpectedMatchArms);
        require(!tagged.fallback, pattern, DiagnosticCode::UnreachableMatchArm);
        auto value = field(arm, field_name::value);
        if (is(value, node_kind::block)) {
            const auto tail = field(value, field_name::value);
            require(ts_node_eq(only_child(value, DiagnosticCode::ExpectedArmExpression), tail),
                    value, DiagnosticCode::ExpectedArmExpression);
            value = tail;
        }
        if (is(pattern, node_kind::wildcard_pattern)) {
            tagged.fallback = TaggedFallback{span(pattern), read_expr(fn, context, value, arm_placement)};
            continue;
        }
        const bool boolean = is(pattern, node_kind::boolean_literal);
        require(!boolean_match || *boolean_match == boolean, pattern, DiagnosticCode::ExpectedMatchArms);
        boolean_match = boolean;
        std::optional<Span> binding;
        Span tag{};
        bool ignores_payload = false;
        if (!boolean) {
            const bool destructure = is(pattern, node_kind::destructure_pattern);
            const auto path = destructure ? field(pattern, field_name::name) : pattern;
            require(is(path, node_kind::path_pattern) && is(ts_node_child(path, 0), node_kind::dot),
                    pattern, DiagnosticCode::ExpectedTaggedArms);
            tag = identifier(only_child(path, DiagnosticCode::ExpectedTaggedArms));
            require(tags.insert(source_text(context.source, tag)).second, pattern, DiagnosticCode::DuplicateTaggedArm);
            if (destructure) {
                const auto binder = field(pattern, field_name::binder);
                ignores_payload = is(binder, node_kind::wildcard_pattern);
                if (!ignores_payload) {
                    require(is(binder, node_kind::path_pattern), binder, DiagnosticCode::ExpectedIdentifier);
                    const auto name_node = only_child(binder, DiagnosticCode::ExpectedIdentifier);
                    require(ts_node_eq(ts_node_child(binder, 0), name_node), binder, DiagnosticCode::ExpectedIdentifier);
                    binding = identifier(name_node);
                }
            }
        }
        const auto [expression, payload] = read_arm_body(fn, context, subject_id, tag, binding, value, arm_placement);
        if (boolean) {
            auto& target = is(ts_node_child(pattern, 0), node_kind::true_literal) ? when_true : when_false;
            require(!target, pattern, DiagnosticCode::DuplicateBooleanArm);
            target = expression;
        } else {
            tagged.arms.push_back({TaggedArm{tag, payload, 0, ignores_payload}, expression});
        }
    }
    if (!boolean_match.value_or(true)) return {span(node), std::move(tagged)};
    if (tagged.fallback) {
        if (when_true && when_false) throw Diagnostic{DiagnosticCode::UnreachableMatchArm, tagged.fallback->pattern};
        (when_true ? when_false : when_true) = tagged.fallback->value;
    }
    require(when_true && when_false, node, DiagnosticCode::ExpectedBooleanArms);
    return {span(node), MatchExpr{subject_id, *when_true, *when_false}};
}

ExprId read_expr(Function& fn, const ReadContext& context, TSNode node, TryPlacement placement) {
    const auto range = span(node);
    if (is(node, node_kind::identifier)) {
        return append(fn, {range, NameExpr{}});
    }
    if (is(node, node_kind::number_literal)) {
        return append(fn, {range, NumberLiteral{range, false}});
    }
    if (is(node, node_kind::string_literal)) {
        return append(fn, {range, StringLiteral{}});
    }
    if (is(node, node_kind::boolean_literal)) {
        return append(fn, {range, BooleanLiteral{is(ts_node_child(node, 0), node_kind::true_literal)}});
    }
    if (is(node, node_kind::unit)) return append(fn, {range, UnitValue{}});
    if (is(node, node_kind::match_expression)) {
        return append(fn, read_match(fn, context, node, placement));
    }
    if (is(node, node_kind::parenthesized_expression)) {
        return read_expr(fn, context, only_child(node, DiagnosticCode::UnsupportedExpression), placement);
    }
    if (is(node, node_kind::try_expression)) {
        require(placement == TryPlacement::LocalValue || placement == TryPlacement::CallArgument,
                node, DiagnosticCode::TryPlacement);
        require(ts_node_is_null(field(node, field_name::error)), node, DiagnosticCode::TryErrorArgument);
        const auto operand = read_expr(fn, context, field(node, field_name::operand), TryPlacement::StatementCall);
        return append(fn, {range, TryResult{operand}});
    }
    if (is(node, node_kind::index_expression)) {
        const auto array = read_expr(fn, context, field(node, field_name::array));
        const auto index = read_expr(fn, context, field(node, field_name::index));
        return append(fn, {range, IndexExpr{array, index}});
    }
    if (is(node, node_kind::member_expression)) {
        const auto qualifier = field(node, field_name::object);
        const auto name = identifier(field(node, field_name::property));
        const auto operand_placement = placement == TryPlacement::Nested ? placement : TryPlacement::CallArgument;
        const auto object = is(qualifier, node_kind::identifier)
            ? append(fn, {span(qualifier), NameExpr{NameUse::FieldReceiver}})
            : read_expr(fn, context, qualifier, operand_placement);
        return append(fn, {range, FieldExpr{object, name}});
    }
    if (is(node, node_kind::call_expression)) {
        const auto callee = field(node, field_name::function);
        const auto args = field(node, field_name::arguments);
        const auto types = field(node, field_name::type_arguments);
        if (!ts_node_is_null(types)) {
            const auto name = identifier(callee);
            auto generic_arguments = read_type_arguments(context.ast, types);
            const auto arguments = read_arguments(fn, context, args, true);
            const auto index = static_cast<std::uint32_t>(fn.generic_calls.size());
            fn.generic_calls.push_back({name, std::move(generic_arguments), arguments});
            return append(fn, {range, GenericCallExpr{index}});
        }
        const bool allow_try = placement != TryPlacement::Nested;
        if (is(callee, node_kind::identifier)) {
            const auto arguments = read_arguments(fn, context, args, true, std::nullopt, allow_try);
            return append(fn, {range, CallExpr{span(callee), arguments}});
        }
        require(is(callee, node_kind::member_expression), node, DiagnosticCode::UnsupportedExpression);
        const auto object = field(callee, field_name::object);
        const auto property = identifier(field(callee, field_name::property));
        const auto tag = find_builtin(BuiltinKind::Constructor, source_text(context.source, property));
        const bool result_case = tag == Builtin::ResOk || tag == Builtin::ResErr;
        if ((result_case || tag == Builtin::ResSome || tag == Builtin::ResNone) && is(object, node_kind::identifier) &&
            find_builtin(BuiltinKind::Type, source_text(context.source, span(object))) == Builtin::ResType) {
            const auto arguments = read_arguments(fn, context, args);
            require(arguments.count == (tag == Builtin::ResNone ? 0u : 1u),
                    node, DiagnosticCode::ArgumentCountMismatch);
            const auto value = arguments.count ? std::optional{fn.arguments.at(arguments.begin).value}
                                               : std::nullopt;
            if (result_case) {
                const auto result_tag = tag == Builtin::ResOk ? ResultCase::Ok : ResultCase::Err;
                return append(fn, {range, ResultValue{*value, result_tag}});
            }
            return append(fn, {range, OptionalValue{value}});
        }
        if (is(object, node_kind::identifier)) {
            const auto owner = span(object);
            const auto name = source_text(context.source, owner);
            const auto names_owner = [&](const auto& decl) {
                return source_text(context.source, decl.name) == name;
            };
            const auto& ast = context.ast;
            if (std::any_of(ast.variants.begin(), ast.variants.end(), names_owner) ||
                std::any_of(ast.implementations.begin(), ast.implementations.end(), [&](const ImplDecl& impl) {
                    return source_text(context.source, impl.target) == name;
                })) {
                const auto arguments = read_arguments(fn, context, args);
                return append(fn, {range, QualifiedCall{owner, property, arguments}});
            }
        }
        const auto receiver_placement = allow_try ? TryPlacement::CallArgument : TryPlacement::Nested;
        const auto receiver = is(object, node_kind::identifier)
            ? append(fn, {span(object), NameExpr{NameUse::MethodReceiver}})
            : read_expr(fn, context, object, receiver_placement);
        const auto arguments = read_arguments(fn, context, args, true, receiver, allow_try);
        return append(fn, {range, MethodCall{receiver, property, arguments}});
    }
    if (is(node, node_kind::unary_expression)) {
        const auto op = field(node, field_name::op);
        const auto operand = field(node, field_name::operand);
        if (is(op, node_kind::minus)) {
            if (is(operand, node_kind::number_literal)) {
                return append(fn, {range, NumberLiteral{span(operand), true}});
            }
            return append(fn, {range, Negate{read_expr(fn, context, operand)}});
        }
        require(is(op, node_kind::exclamation), op, DiagnosticCode::UnsupportedExpression);
        const auto operand_placement = placement == TryPlacement::Nested ? placement : TryPlacement::CallArgument;
        return append(fn, {range, LogicalNot{read_expr(fn, context, operand, operand_placement)}});
    }
    require(is(node, node_kind::binary_expression), node, DiagnosticCode::UnsupportedExpression);
    const auto op = field(node, field_name::op);
    const bool is_or = is(op, node_kind::logical_or);
    const bool logical = is_or || is(op, node_kind::logical_and);
    const auto operand_placement = placement == TryPlacement::Nested ? placement : TryPlacement::CallArgument;
    const auto left = read_expr(fn, context, field(node, field_name::left), operand_placement);
    const auto right = read_expr(fn, context, field(node, field_name::right), operand_placement);
    if (logical) {
        return append(fn, {range, LogicalExpr{left, right, is_or}});
    }
    return append(fn, {range, BinaryExpr{read_binary_op(op), left, right}});
}

Block read_block(Function& fn, const ReadContext& context, TSNode node);

Stmt read_stmt(Function& fn, const ReadContext& context, TSNode node) {
    const auto range = span(node);
    if (is(node, node_kind::return_guard_statement)) {
        const auto value = field(node, field_name::value);
        const auto pattern = field(node, field_name::pattern);
        const auto placement = ts_node_is_null(pattern) ? TryPlacement::StatementCall : TryPlacement::Nested;
        const auto condition = read_expr(fn, context, field(node, field_name::condition), placement);
        if (ts_node_is_null(pattern)) {
            return {range, ReturnGuard{condition, read_expr(fn, context, value), std::nullopt}};
        }
        const auto tag = identifier(field(pattern, field_name::name));
        const auto binder = identifier(field(pattern, field_name::binder));
        const auto arm = read_arm_body(fn, context, condition, tag, binder, value);
        return {range, ReturnGuard{condition, arm.value, TaggedArm{tag, arm.payload}}};
    }
    if (is(node, node_kind::while_statement)) {
        const auto condition = read_expr(fn, context, field(node, field_name::condition), TryPlacement::StatementCall);
        auto body = read_block(fn, context, field(node, field_name::body));
        if (body.tail) {
            throw Diagnostic{DiagnosticCode::ExpectedLoopStatements, fn.expressions.at(*body.tail).span};
        }
        return {range, LoopStmt{condition, std::move(body)}};
    }
    if (is(node, node_kind::let_statement)) {
        const auto target = field(node, field_name::target);
        const auto name = identifier(target);
        auto marker = ts_node_next_sibling(target);
        while (!ts_node_is_null(marker) && ts_node_is_extra(marker)) {
            marker = ts_node_next_sibling(marker);
        }
        const auto op = field(node, field_name::op);
        const auto type = field(node, field_name::type);
        const auto value = field(node, field_name::value);
        if (is(op, node_kind::mutable_equals) || is(marker, node_kind::double_colon)) {
            std::optional<TypeSyntaxId> annotation;
            if (!ts_node_is_null(type)) annotation = read_type(context.ast, type);
            return {range, MutableLetStmt{name, read_expr(fn, context, value, TryPlacement::LocalValue), annotation}};
        }
        require(is(marker, node_kind::equals), marker, DiagnosticCode::ExpectedPlainBinding);
        return {range, LetStmt{name, read_expr(fn, context, value, TryPlacement::LocalValue)}};
    }
    require(is(node, node_kind::expression_statement), node, DiagnosticCode::UnsupportedStatement);
    const auto expression = only_child(node, DiagnosticCode::ExpectedStatementExpression);
    return {range, ExprStmt{read_expr(fn, context, expression, TryPlacement::StatementCall)}};
}

Block read_block(Function& fn, const ReadContext& context, TSNode node) {
    Block block{span(node), {}, std::nullopt};
    const auto tail = field(node, field_name::value);
    for (std::uint32_t i = 0; i < ts_node_named_child_count(node); ++i) {
        const auto child = ts_node_named_child(node, i);
        if (!ts_node_is_extra(child) && !ts_node_eq(child, tail)) {
            block.statements.push_back(read_stmt(fn, context, child));
        }
    }
    if (!ts_node_is_null(tail)) {
        block.tail = read_expr(fn, context, tail, TryPlacement::StatementCall);
    }
    return block;
}

TypeSyntaxId append_type(Ast& ast, TypeSyntax type) {
    const auto index = static_cast<std::uint32_t>(ast.type_syntax.size());
    ast.type_syntax.push_back(std::move(type));
    return {index};
}

TypeSyntaxId read_type(Ast& ast, TSNode node) {
    const auto range = span(node);
    if (is(node, node_kind::identifier)) {
        return append_type(ast, {range, NamedType{}});
    }
    if (is(node, node_kind::self_type)) return append_type(ast, {range, SelfType{}});
    if (is(node, node_kind::unit)) {
        return append_type(ast, {range, UnitType{}});
    }
    if (is(node, node_kind::number_literal)) {
        return append_type(ast, {range, NumericTypeArgument{}});
    }
    require(is(node, node_kind::generic_type), node, DiagnosticCode::UnsupportedTypeSyntax);
    AppliedType applied{identifier(field(node, field_name::name)),
                        read_type_arguments(ast, field(node, field_name::arguments))};
    return append_type(ast, {range, std::move(applied)});
}

RecordDecl read_record(Ast& ast, TSNode decl, TSNode body) {
    const auto name = field(decl, field_name::name);
    require(is(field(decl, field_name::op), node_kind::equals) &&
                ts_node_is_null(field(decl, field_name::type)),
            decl, DiagnosticCode::ExpectedPlainRecord);
    const bool exported = !ts_node_is_null(field(name, field_name::exported));
    RecordDecl record{identifier(field(name, field_name::name)),
                      exported, {}, read_type_parameters(name, false)};
    record.fields = read_children(body, [&](TSNode member) {
        const auto field_name_node = field(member, field_name::name);
        const auto marker = field(member, field_name::mutability);
        const bool writable = is(marker, node_kind::double_colon);
        require((is(marker, node_kind::colon) || writable) &&
                    ts_node_is_null(field(member, field_name::value)) &&
                    ts_node_is_null(field(field_name_node, field_name::type_parameters)),
                member, DiagnosticCode::ExpectedPlainRecordField);
        return RecordFieldDecl{identifier(field(field_name_node, field_name::name)),
                               read_type(ast, field(member, field_name::type)),
                               !ts_node_is_null(field(field_name_node, field_name::exported)), writable};
    });
    require(!record.fields.empty(), body, DiagnosticCode::ExpectedRecordFields);
    return record;
}

VariantDecl read_variant(Ast& ast, TSNode decl, TSNode body) {
    const auto name = field(decl, field_name::name);
    require(is(field(decl, field_name::op), node_kind::equals) &&
                ts_node_is_null(field(decl, field_name::type)) &&
                ts_node_is_null(field(name, field_name::type_parameters)),
            decl, DiagnosticCode::ExpectedPlainVariant);
    VariantDecl variant{identifier(field(name, field_name::name)),
                        !ts_node_is_null(field(name, field_name::exported)), {}};
    variant.cases = read_children(body, [&](TSNode child) {
        require(ts_node_is_null(field(child, field_name::discriminant)),
                child, DiagnosticCode::ExpectedPlainVariant);
        const auto payload = field(child, field_name::payload);
        std::optional<TypeSyntaxId> annotation;
        if (!ts_node_is_null(payload)) {
            annotation = read_type(ast, field(payload, field_name::type));
        }
        return VariantCaseDecl{identifier(field(child, field_name::name)), annotation};
    });
    return variant;
}

ConstantGroup read_constant_group(const ReadContext& context, TSNode decl, TSNode body, SourceKind kind) {
    const auto name = field(decl, field_name::name);
    const bool exported = !ts_node_is_null(field(name, field_name::exported));
    require((kind == SourceKind::Implementation || exported) &&
                is(field(decl, field_name::op), node_kind::equals) &&
                ts_node_is_null(field(decl, field_name::type)) &&
                ts_node_is_null(field(name, field_name::type_parameters)),
            decl, DiagnosticCode::ExpectedConstantGroup);
    ConstantGroup group{identifier(field(name, field_name::name)), span(decl), exported, {}};

    std::unordered_set<std::string_view> members;
    group.members = read_children(body, [&](TSNode entry) {
        const auto value = field(entry, field_name::discriminant);
        const auto type = field(entry, field_name::payload);
        const bool string = ts_node_is_null(type) && is(value, node_kind::string_literal);
        const bool integer = !ts_node_is_null(type) && is(value, node_kind::number_literal);
        require(is(entry, node_kind::braced_variant) && (string || integer),
                entry, DiagnosticCode::ExpectedConstantLiteral);
        const auto member = identifier(field(entry, field_name::name));
        if (!members.insert(source_text(context.source, member)).second) {
            throw Diagnostic{DiagnosticCode::DuplicateConstantMember, member};
        }
        std::optional<TypeSyntaxId> integer_type;
        if (integer) integer_type = read_type(context.ast, type);
        return ConstantMember{member, span(value), integer_type};
    });
    return group;
}

std::vector<Parameter> read_parameters(Ast& ast, TSNode fn) {
    return read_children(field(fn, field_name::parameters), [&](TSNode param) {
        require(is(field(param, field_name::mutability), node_kind::colon),
                param, DiagnosticCode::ExpectedImmutableParameter);
        return Parameter{identifier(field(param, field_name::name)), read_type(ast, field(param, field_name::type))};
    });
}

bool has_method_signature(TSNode body) {
    for (std::uint32_t i = 0; i < ts_node_named_child_count(body); ++i) {
        const auto member = ts_node_named_child(body, i);
        if (is(field(member, field_name::type), node_kind::function_signature)) return true;
    }
    return false;
}

TraitDecl read_trait(Ast& ast, TSNode decl, TSNode body) {
    const auto name = field(decl, field_name::name);
    require(is(field(decl, field_name::op), node_kind::equals) &&
                ts_node_is_null(field(decl, field_name::type)) &&
                ts_node_is_null(field(name, field_name::type_parameters)),
            decl, DiagnosticCode::ExpectedTraitSignature);
    TraitDecl trait{identifier(field(name, field_name::name)), !ts_node_is_null(field(name, field_name::exported)), {}};
    trait.methods = read_children(body, [&](TSNode member) {
        const auto method = field(member, field_name::name);
        const auto signature = field(member, field_name::type);
        require(is(signature, node_kind::function_signature) &&
                    is(field(member, field_name::mutability), node_kind::colon) &&
                    ts_node_is_null(field(member, field_name::value)) &&
                    ts_node_is_null(field(method, field_name::exported)) &&
                    ts_node_is_null(field(method, field_name::type_parameters)) &&
                    ts_node_is_null(field(signature, field_name::type_parameters)),
                member, DiagnosticCode::ExpectedTraitSignature);
        return TraitMethodDecl{identifier(field(method, field_name::name)), read_parameters(ast, signature),
                               read_type(ast, field(signature, field_name::return_type))};
    });
    return trait;
}

NativeDecl read_foreign_signature(Ast& ast, TSNode decl, TSNode signature) {
    const auto name = field(decl, field_name::name);
    require(ts_node_is_null(field(name, field_name::exported)) &&
                ts_node_is_null(field(name, field_name::type_parameters)) &&
                ts_node_is_null(field(signature, field_name::type_parameters)),
            decl, DiagnosticCode::ExpectedForeignSignature);
    return {identifier(field(name, field_name::name)), read_parameters(ast, signature),
            read_type(ast, field(signature, field_name::return_type))};
}

ForeignBinding read_foreign_binding(TSNode node) {
    const auto adapter = field(node, field_name::adapter);
    const auto function = identifier(field(node, field_name::function));
    const auto host = identifier(field(node, field_name::host));
    const auto symbol = span(field(adapter, field_name::symbol));
    if (is(adapter, node_kind::c_symbol)) {
        return {function, host, CImport{span(field(adapter, field_name::header)), symbol}};
    }
    return {function, host, JavaScriptImport{span(field(adapter, field_name::module)), symbol}};
}

TSNode function_value(TSNode decl, SourceKind kind) {
    const auto name = field(decl, field_name::name);
    const auto fn = field(decl, field_name::value);
    const bool exported = !ts_node_is_null(field(name, field_name::exported));
    const bool template_body = kind == SourceKind::Interface && is(fn, node_kind::function) &&
                               !ts_node_is_null(field(fn, field_name::type_parameters));
    const bool signature_only = kind == SourceKind::Interface && !template_body;
    const auto op = signature_only ? node_kind::colon : node_kind::equals;
    require(is(decl, node_kind::declaration) && is(field(decl, field_name::op), op) &&
                ts_node_is_null(field(decl, field_name::type)) &&
                is(fn, signature_only ? node_kind::function_signature : node_kind::function) &&
                (!signature_only || exported) &&
                ts_node_is_null(field(name, field_name::type_parameters)),
            decl, signature_only ? DiagnosticCode::ExpectedInterfaceSignature : DiagnosticCode::ExpectedPlainFunction);
    return fn;
}

std::vector<TypeParameter> read_type_parameters(TSNode fn, bool exported) {
    const auto list = field(fn, field_name::type_parameters);
    if (ts_node_is_null(list)) return {};
    require(!exported, list, DiagnosticCode::UnsupportedGenericDeclaration);

    return read_children(list, [](TSNode parameter) {
        const auto bound = field(parameter, field_name::bound);
        std::optional<Span> trait;
        if (!ts_node_is_null(bound)) {
            const auto type = ts_node_named_child(bound, 0);
            require(is(type, node_kind::identifier) &&
                        ts_node_is_null(ts_node_next_named_sibling(type)),
                    bound, DiagnosticCode::UnsupportedGenericDeclaration);
            trait = span(type);
        }
        return TypeParameter{identifier(field(parameter, field_name::name)), trait};
    });
}

Function read_function(const ReadContext& context, TSNode decl, SourceKind kind) {
    const auto name = field(decl, field_name::name);
    const auto fn = function_value(decl, kind);
    const auto return_type = field(fn, field_name::return_type);
    std::optional<TypeSyntaxId> return_annotation;
    if (!ts_node_is_null(return_type)) {
        return_annotation = read_type(context.ast, return_type);
    }
    const bool exported = !ts_node_is_null(field(name, field_name::exported));
    Function function{
        identifier(field(name, field_name::name)),
        exported,
        read_type_parameters(fn, exported && kind == SourceKind::Implementation),
        read_parameters(context.ast, fn),
        return_annotation,
        {}, {}, {}, {}, {},
    };
    if (is(fn, node_kind::function)) {
        function.body = read_block(function, context, field(fn, field_name::body));
        if (kind == SourceKind::Interface) function.interface_definition = span(decl);
    } else if (!function.type_parameters.empty()) {
        throw Diagnostic{DiagnosticCode::UnsupportedGenericDeclaration, function.name};
    }
    return function;
}

bool matching_type_annotation(const ReadContext& context, TypeSyntaxId contract, TypeSyntaxId definition) {
    const auto& expected = context.ast.type_syntax.at(contract.index);
    const auto& actual = context.ast.type_syntax.at(definition.index);
    if (expected.node.index() != actual.node.index()) return false;
    if (std::holds_alternative<UnitType>(expected.node)) return true;
    if (const auto* applied = std::get_if<AppliedType>(&expected.node)) {
        const auto& other = std::get<AppliedType>(actual.node);
        return source_text(context.source, applied->name) == source_text(context.source, other.name) &&
               std::equal(applied->arguments.begin(), applied->arguments.end(),
                          other.arguments.begin(), other.arguments.end(),
                          [&](TypeSyntaxId left, TypeSyntaxId right) {
                              return matching_type_annotation(context, left, right);
                          });
    }
    return source_text(context.source, expected.span) == source_text(context.source, actual.span);
}

void read_interface_body(const ReadContext& context, TSNode decl, TSNode fn, Function& function) {
    require(!function.body, decl, DiagnosticCode::DuplicateFunction);
    const auto type_parameters = field(fn, field_name::type_parameters);
    require(ts_node_is_null(type_parameters), type_parameters, DiagnosticCode::UnsupportedGenericDeclaration);
    const auto return_type = field(fn, field_name::return_type);
    require(!ts_node_is_null(return_type), fn, DiagnosticCode::MissingReturnAnnotation);

    const auto type_start = context.ast.type_syntax.size();
    const auto parameters = read_parameters(context.ast, fn);
    require(parameters.size() == function.parameters.size(), field(fn, field_name::parameters),
            DiagnosticCode::InterfaceParameterMismatch);
    for (std::size_t index = 0; index < parameters.size(); ++index) {
        const auto& expected = function.parameters[index];
        const auto& actual = parameters[index];
        if (source_text(context.source, expected.name) != source_text(context.source, actual.name) ||
            !matching_type_annotation(context, expected.annotation, actual.annotation)) {
            throw Diagnostic{DiagnosticCode::InterfaceParameterMismatch, actual.name};
        }
    }
    const auto result = read_type(context.ast, return_type);
    require(matching_type_annotation(context, function.return_annotation.value(), result), return_type,
            DiagnosticCode::InterfaceResultMismatch);
    context.ast.type_syntax.resize(type_start);
    function.body = read_block(function, context, field(fn, field_name::body));
}

ImportDecl read_import(TSNode decl) {
    const auto module = only_child(field(decl, field_name::module), DiagnosticCode::ExpectedSiblingModule);
    ImportDecl import{identifier(module), {}};
    for (std::uint32_t i = 0; i < ts_node_named_child_count(decl); ++i) {
        const auto child = ts_node_named_child(decl, i);
        if (!is(child, node_kind::import_name)) continue;
        require(ts_node_is_null(field(child, field_name::exported)), child,
                DiagnosticCode::UnsupportedImportReexport);
        import.names.push_back(identifier(field(child, field_name::name)));
    }
    return import;
}

namespace package_syntax {

constexpr std::string_view library = "StaticLibrary";
constexpr std::string_view executable = "Executable";
constexpr std::string_view test = "Test";
constexpr std::string_view source = "source";
constexpr std::string_view header = "header";
constexpr std::string_view dependencies = "dependencies";
constexpr std::string_view harness = "harness";
constexpr std::string_view native_sources = "native_sources";
constexpr std::string_view include_dirs = "include_dirs";

}  // namespace package_syntax

Span package_path(std::string_view source, TSNode value) {
    require(is(value, node_kind::string_literal), value, DiagnosticCode::InvalidPackagePath);
    const auto spelling = source_text(source, span(value));
    const auto path = spelling.substr(1, spelling.size() - 2);
    require(!path.empty() && path.front() != '/' &&
                path.find_first_of("\"\\\r\n") == std::string_view::npos &&
                path.find('\0') == std::string_view::npos,
            value, DiagnosticCode::InvalidPackagePath);
    return {span(value).begin + 1, span(value).end - 1};
}

std::vector<Span> package_paths(std::string_view source, TSNode value) {
    require(is(value, node_kind::array_literal), value, DiagnosticCode::InvalidPackagePathList);
    return read_children(value, [&](TSNode element) { return package_path(source, element); });
}

PackageTarget read_target(std::string_view source, TSNode decl) {
    const auto name = field(decl, field_name::name);
    const auto call = field(decl, field_name::value);
    const auto constructor = field(call, field_name::function);
    require(is(decl, node_kind::declaration) && is(field(decl, field_name::op), node_kind::equals) &&
                ts_node_is_null(field(decl, field_name::type)) &&
                ts_node_is_null(field(name, field_name::exported)) &&
                ts_node_is_null(field(name, field_name::type_parameters)) &&
                is(call, node_kind::call_expression) && is(constructor, node_kind::identifier) &&
                ts_node_is_null(field(call, field_name::type_arguments)),
            decl, DiagnosticCode::ExpectedPackageTarget);
    const auto kind = source_text(source, span(constructor));
    const bool test = kind == package_syntax::test;
    const bool executable = kind == package_syntax::executable;
    require(test || executable || kind == package_syntax::library, constructor, DiagnosticCode::ExpectedPackageTarget);

    std::optional<Span> input;
    std::optional<std::vector<Span>> dependencies;
    std::optional<Span> harness;
    std::optional<Span> header;
    std::optional<std::vector<Span>> native_sources;
    std::optional<std::vector<Span>> include_dirs;
    const auto args = field(call, field_name::arguments);
    for (std::uint32_t i = 0; i < ts_node_named_child_count(args); ++i) {
        const auto arg = ts_node_named_child(args, i);
        if (ts_node_is_extra(arg)) continue;
        require(is(arg, node_kind::named_argument), arg, DiagnosticCode::InvalidPackageArgument);
        const auto key = field(arg, field_name::name);
        const auto value = field(arg, field_name::value);
        const auto label = source_text(source, span(key));
        if (label == package_syntax::source && !input) input = package_path(source, value);
        else if (label == package_syntax::header && !test && !header) header = package_path(source, value);
        else if (label == package_syntax::dependencies && !dependencies) {
            require(is(value, node_kind::array_literal), value, DiagnosticCode::InvalidPackageDependencyList);
            dependencies = read_children(value, identifier);
        } else if (label == package_syntax::harness && test && !harness) harness = package_path(source, value);
        else if (label == package_syntax::native_sources && !test && !native_sources) {
            native_sources = package_paths(source, value);
        } else if (label == package_syntax::include_dirs && !test && !include_dirs) {
            include_dirs = package_paths(source, value);
        } else require(false, key, DiagnosticCode::InvalidPackageArgument);
    }
    auto required = std::move(dependencies).value_or(std::vector<Span>{});
    require(input && (!test || (!required.empty() && harness)), decl, DiagnosticCode::MissingPackageArgument);
    const auto target_name = identifier(field(name, field_name::name));
    if (test) return {target_name, *input, std::move(required), TestTarget{*harness}, {}};
    NativeInputs native{header, std::move(native_sources).value_or(std::vector<Span>{}),
                        std::move(include_dirs).value_or(std::vector<Span>{})};
    if (executable) return {target_name, *input, std::move(required), Executable{}, std::move(native)};
    return {target_name, *input, std::move(required), StaticLibrary{}, std::move(native)};
}

void append_declaration_tokens(std::vector<std::string_view>& tokens, std::string_view source, TSNode node) {
    if (ts_node_is_extra(node) || is(node, node_kind::comma)) return;
    if (is(node, node_kind::variant_payload)) {
        tokens.push_back(node_kind::colon);
        append_declaration_tokens(tokens, source, field(node, field_name::type));
        return;
    }
    const auto count = ts_node_child_count(node);
    if (count == 0) tokens.push_back(source_text(source, span(node)));
    for (std::uint32_t i = 0; i < count; ++i) {
        append_declaration_tokens(tokens, source, ts_node_child(node, i));
    }
}

std::string impl_symbol(std::string_view receiver, std::string_view method) {
    const auto upper = [](char ch) { return ch >= 'A' && ch <= 'Z'; };
    const auto lower = [](char ch) { return ch >= 'a' && ch <= 'z'; };
    std::string symbol;
    symbol.reserve(receiver.size() + 1 + method.size());
    for (std::size_t i = 0; i < receiver.size(); ++i) {
        const auto ch = receiver[i];
        if (upper(ch)) {
            const bool starts_word = i > 0 && receiver[i - 1] != '_' &&
                (!upper(receiver[i - 1]) || (i + 1 < receiver.size() && lower(receiver[i + 1])));
            if (starts_word) symbol += '_';
            symbol += static_cast<char>(ch + ('a' - 'A'));
        } else {
            symbol += ch;
        }
    }
    symbol += '_';
    symbol += method;
    return symbol;
}

struct FunctionDeclaration {
    TSNode node;
    std::optional<std::size_t> method_signature;
};

std::optional<std::size_t> find_method_signature(std::string_view source, const std::vector<ImplDecl>& implementations,
                                                 std::size_t interface_count, const ImplDecl& implementation, Span method) {
    const auto owner = source_text(source, implementation.target);
    const auto name = source_text(source, method);
    const auto trait_name = [&](const ImplDecl& impl) {
        return impl.trait ? source_text(source, *impl.trait) : std::string_view{};
    };
    const auto trait = trait_name(implementation);
    for (std::size_t index = 0; index < interface_count; ++index) {
        const auto& interface = implementations[index];
        if (source_text(source, interface.target) != owner || trait_name(interface) != trait) continue;
        for (const auto& member : interface.methods) {
            if (source_text(source, member.method) != name) continue;
            if (const auto* signature = std::get_if<std::size_t>(&member.target)) return *signature;
        }
    }
    return std::nullopt;
}

void read_impl(const ReadContext& context, TSNode decl, SourceKind kind, std::size_t interface_count,
               std::vector<FunctionDeclaration>& functions) {
    auto& ast = context.ast;
    const auto source = context.source;
    const auto method = field(decl, field_name::method);
    require(source_text(source, span(method)) == node_kind::impl, method, DiagnosticCode::ExpectedImpl);
    ImplDecl impl{identifier(field(decl, field_name::target)), std::nullopt, {}};
    const auto trait = field(decl, field_name::trait);
    if (!ts_node_is_null(trait)) impl.trait = identifier(trait);
    const auto body = field(decl, field_name::body);
    bool defines_header_method = false;
    for (std::uint32_t i = 0; i < ts_node_named_child_count(body); ++i) {
        const auto member = ts_node_named_child(body, i);
        if (ts_node_is_extra(member)) continue;
        const auto name = field(member, field_name::name);
        const auto value = field(member, field_name::value);
        const auto slot = identifier(field(name, field_name::name));
        if (is(member, node_kind::impl_signature)) {
            require(kind == SourceKind::Interface && !ts_node_is_null(field(name, field_name::exported)) &&
                        ts_node_is_null(field(name, field_name::type_parameters)),
                    member, DiagnosticCode::ExpectedImplSignature);
            require(ts_node_is_null(field(value, field_name::type_parameters)),
                    value, DiagnosticCode::UnsupportedGenericDeclaration);
            impl.methods.push_back({slot, ast.functions.size()});
            ast.functions.push_back({slot, true, {}, read_parameters(ast, value),
                                     read_type(ast, field(value, field_name::return_type)),
                                     {}, {}, {}, {}, {}, impl_symbol(source_text(source, impl.target),
                                                                      source_text(source, slot))});
            continue;
        }
        require(is(field(member, field_name::op), node_kind::equals) &&
                    ts_node_is_null(field(name, field_name::exported)) &&
                    ts_node_is_null(field(name, field_name::type_parameters)),
                member, DiagnosticCode::ExpectedMethodBinding);
        if (kind == SourceKind::Implementation && is(value, node_kind::function)) {
            const auto signature = find_method_signature(source, ast.implementations, interface_count, impl, slot);
            require(signature.has_value(), name, DiagnosticCode::ExpectedImplSignature);
            functions.push_back({member, signature});
            defines_header_method = true;
            continue;
        }
        require(is(value, node_kind::identifier), member, DiagnosticCode::ExpectedMethodBinding);
        impl.methods.push_back({slot, span(value)});
    }
    if (!defines_header_method || !impl.methods.empty()) ast.implementations.push_back(std::move(impl));
}


std::vector<FunctionDeclaration> read_declarations(const ReadContext& context, TSNode root, SourceKind kind) {
    require_source_file(root);
    auto& ast = context.ast;
    std::vector<FunctionDeclaration> functions;
    const auto interface_impl_count = kind == SourceKind::Implementation ? ast.implementations.size() : 0;
    std::unordered_set<std::string_view> imported_modules;
    for (std::uint32_t i = 0; i < ts_node_named_child_count(root); ++i) {
        const auto child = ts_node_named_child(root, i);
        if (ts_node_is_extra(child)) continue;
        const auto value = field(child, field_name::value);
        if (is(child, node_kind::import_declaration)) {
            auto imported = read_import(child);
            const auto module = source_text(context.source, imported.module);
            const auto existing = std::find_if(ast.imports.begin(), ast.imports.end(), [&](const ImportDecl& entry) {
                return source_text(context.source, entry.module) == module;
            });
            if (!imported_modules.insert(module).second) {
                throw Diagnostic{DiagnosticCode::DuplicateImportedModule, imported.module};
            }
            if (existing == ast.imports.end()) {
                ast.imports.push_back(std::move(imported));
            } else {
                existing->names.insert(existing->names.end(), imported.names.begin(), imported.names.end());
            }
        } else if (is(child, node_kind::impl_declaration)) {
            read_impl(context, child, kind, interface_impl_count, functions);
        } else if (kind == SourceKind::Implementation && is(child, node_kind::ffi_binding)) {
            ast.foreign_bindings.push_back(read_foreign_binding(child));
        } else if (kind == SourceKind::Implementation && is(child, node_kind::declaration) &&
                   is(field(child, field_name::op), node_kind::colon) && is(value, node_kind::function_signature)) {
            ast.natives.push_back(read_foreign_signature(ast, child, value));
        } else if (is(child, node_kind::declaration) && is(value, node_kind::struct_body)) {
            if (has_method_signature(value)) ast.traits.push_back(read_trait(ast, child, value));
            else {
                auto record = read_record(ast, child, value);
                auto& records = record.type_parameters.empty() ? ast.records : ast.generic_records;
                records.push_back(std::move(record));
            }
        } else if (is(child, node_kind::declaration) && is(value, node_kind::enum_body)) {
            ast.variants.push_back(read_variant(ast, child, value));
        } else if (is(child, node_kind::declaration) && is(value, node_kind::braced_enum_body)) {
            ast.constant_groups.push_back(read_constant_group(context, child, value, kind));
        } else {
            functions.push_back({child, std::nullopt});
        }
    }
    return functions;
}

bool declares_exports(TSNode root) {
    for (std::uint32_t i = 0; i < ts_node_named_child_count(root); ++i) {
        const auto decl = ts_node_named_child(root, i);
        if (!ts_node_is_null(field(field(decl, field_name::name), field_name::exported))) return true;
    }
    return false;
}

}  // namespace

std::string decode_string_literal(std::string_view source, Span span) {
    constexpr std::string_view triple_quote = "\"\"\"";
    const auto spelling = source_text(source, span);
    const std::size_t quotes = spelling.substr(0, triple_quote.size()) == triple_quote
        ? triple_quote.size() : 1;
    const auto end = spelling.size() - quotes;
    std::string bytes;
    bytes.reserve(end - quotes);
    for (std::size_t i = quotes; i < end; ++i) {
        if (spelling[i] != '\\') {
            bytes.push_back(spelling[i]);
            continue;
        }
        const auto begin = span.begin + static_cast<std::uint32_t>(i);
        switch (spelling[++i]) {
        case '\\': bytes.push_back('\\'); break;
        case '"': bytes.push_back('"'); break;
        case 'n': bytes.push_back('\n'); break;
        case 'r': bytes.push_back('\r'); break;
        case 't': bytes.push_back('\t'); break;
        case '0': bytes.push_back('\0'); break;
        default: {
            constexpr auto utf8_prefix_mask = 0xc0u;
            constexpr auto utf8_continuation = 0x80u;
            auto escape_end = i + 1;
            while (escape_end < end &&
                   (static_cast<unsigned char>(spelling[escape_end]) & utf8_prefix_mask) == utf8_continuation) {
                ++escape_end;
            }
            throw Diagnostic{DiagnosticCode::InvalidStringEscape,
                             {begin, span.begin + static_cast<std::uint32_t>(escape_end)}};
        }
        }
    }
    return bytes;
}

std::variant<Ast, Diagnostic> read_ast(std::string&& source, TSNode root, SourceKind kind) try {
    Ast ast;
    if (kind == SourceKind::Interface) ast.interface_source = span(root);
    const ReadContext context{source, ast};
    for (const auto& declaration : read_declarations(context, root, kind)) {
        ast.functions.push_back(read_function(context, declaration.node, kind));
    }
    if (kind == SourceKind::Implementation) {
        require(!ast.functions.empty(), root, DiagnosticCode::ExpectedFunction);
    }
    ast.source = std::move(source);
    return ast;
} catch (const Diagnostic& error) {
    return error;
}

std::variant<Ast, Diagnostic> read_module_ast(std::string&& source, TSNode implementation, TSNode interface) try {
    // Inline exports supply their own signatures. The driver verifies the authored header against them.
    if (declares_exports(implementation)) {
        return read_ast(std::move(source), implementation, SourceKind::Implementation);
    }

    Ast ast;
    ast.interface_source = span(interface);
    const ReadContext context{source, ast};
    for (const auto& declaration : read_declarations(context, interface, SourceKind::Interface)) {
        ast.functions.push_back(read_function(context, declaration.node, SourceKind::Interface));
    }
    std::unordered_map<std::string, std::size_t> signatures;
    for (std::size_t i = 0; i < ast.functions.size(); ++i) {
        const auto& function = ast.functions[i];
        if (!signatures.emplace(function.symbol(source), i).second) {
            throw Diagnostic{DiagnosticCode::DuplicateFunction, function.name};
        }
    }
    const auto public_count = ast.functions.size();
    for (const auto& [decl, method_signature] : read_declarations(context, implementation, SourceKind::Implementation)) {
        if (method_signature) {
            read_interface_body(context, decl, field(decl, field_name::value), ast.functions[*method_signature]);
            continue;
        }
        const auto name = field(field(decl, field_name::name), field_name::name);
        const auto signature = ts_node_is_null(name) ? signatures.end()
                                                     : signatures.find(std::string(source_text(source, span(name))));
        if (signature == signatures.end()) {
            ast.functions.push_back(read_function(context, decl, SourceKind::Implementation));
        } else {
            read_interface_body(context, decl, function_value(decl, SourceKind::Implementation),
                                ast.functions[signature->second]);
        }
    }
    for (std::size_t i = 0; i < public_count; ++i) {
        const auto& function = ast.functions[i];
        if (!function.body) throw Diagnostic{DiagnosticCode::MissingFunctionBody, function.name};
    }
    require(!ast.functions.empty(), implementation, DiagnosticCode::ExpectedFunction);
    ast.source = std::move(source);
    return ast;
} catch (const Diagnostic& error) {
    return error;
}

std::variant<PackageTargets, Diagnostic> read_package(std::string_view source, TSNode root) try {
    require_source_file(root);
    auto targets = read_children(root, [&](TSNode target) { return read_target(source, target); });
    require(!targets.empty(), root, DiagnosticCode::ExpectedPackageTarget);
    return targets;
} catch (const Diagnostic& error) {
    return error;
}

std::variant<InterfaceDeclarations, Diagnostic> read_interface_declarations(std::string_view source, TSNode root) try {
    require_source_file(root);
    InterfaceDeclarations declarations;
    for (std::uint32_t i = 0; i < ts_node_named_child_count(root); ++i) {
        const auto child = ts_node_named_child(root, i);
        if (ts_node_is_extra(child)) continue;
        append_declaration_tokens(declarations.emplace_back(), source, child);
    }
    std::sort(declarations.begin(), declarations.end());
    return declarations;
} catch (const Diagnostic& error) {
    return error;
}

}  // namespace zen
