#include "ast.hpp"

#include "package.hpp"
#include "primitives.hpp"
#include "../host/tree_sitter_error.h"

#include <algorithm>
#include <map>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace zen {
namespace {

constexpr std::pair<std::string_view, CAdapter> c_adapters[] = {
    {"Buffer", CAdapter::Buffer}, {"ByteRange", CAdapter::ByteRange},
    {"Load", CAdapter::Load}, {"Value", CAdapter::Value},
};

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
constexpr std::string_view declaration_statement = "declaration_statement";
constexpr std::string_view deferred_statement = "deferred_statement";
constexpr std::string_view parameter = "parameter";
constexpr std::string_view type_parameter = "type_parameter";
constexpr std::string_view builtin_path = "builtin_path";
constexpr std::string_view local_path = "local_path";
constexpr std::string_view local_root = "local_root";
constexpr std::string_view remote_path = "remote_path";
constexpr std::string_view std_path = "std_path";
constexpr std::string_view destructure_pattern = "destructure_pattern";
constexpr std::string_view enum_body = "enum_body";
constexpr std::string_view expression_statement = "expression_statement";
constexpr std::string_view ffi_expression = "ffi_expression";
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
constexpr std::string_view meta_expression = "meta_expression";
constexpr std::string_view member_declaration = "member_declaration";
constexpr std::string_view named_argument = "named_argument";
constexpr std::string_view number_literal = "number_literal";
constexpr std::string_view char_literal = "char_literal";
constexpr std::string_view parenthesized_expression = "parenthesized_expression";
constexpr std::string_view return_guard_statement = "return_guard_statement";
constexpr std::string_view path_pattern = "path_pattern";
constexpr std::string_view source_file = "source_file";
constexpr std::string_view string_literal = "string_literal";
constexpr std::string_view struct_body = "struct_body";
constexpr std::string_view try_expression = "try_expression";
constexpr std::string_view unit = "unit";
constexpr std::string_view unary_expression = "unary_expression";
constexpr std::string_view variant_payload = "variant_payload";
constexpr std::string_view wildcard_pattern = "wildcard_pattern";
constexpr std::string_view while_statement = "while_statement";

constexpr std::string_view logical_and = "&&";
constexpr std::string_view logical_or = "||";
constexpr std::string_view colon = ":";
constexpr std::string_view comma = ",";
constexpr std::string_view double_colon = "::";
constexpr std::string_view dot = ".";
constexpr std::string_view equals = "=";
constexpr std::string_view exclamation = "!";
constexpr std::string_view minus = "-";
constexpr std::string_view mutable_equals = "::=";
constexpr std::string_view true_literal = "true";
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
constexpr std::string_view initializer = "initializer";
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

namespace builtin_name {
constexpr std::string_view target = "target";
constexpr std::string_view module_type = "Module";
constexpr std::string_view os = "os";
}

namespace package_syntax {

constexpr std::string_view library = "StaticLibrary";
constexpr std::string_view executable = "Executable";
constexpr std::string_view test = "Test";
constexpr std::string_view source = "source";
constexpr std::string_view header = "header";
constexpr std::string_view dependencies = "dependencies";
constexpr std::string_view local = "local";
constexpr std::string_view packages = "packages";
constexpr std::string_view fetch = "fetch";
constexpr std::string_view git = "Git";
constexpr std::string_view url = "url";
constexpr std::string_view commit = "commit";
constexpr std::string_view harness = "harness";
constexpr std::string_view native_sources = "native_sources";
constexpr std::string_view include_dirs = "include_dirs";
constexpr std::string_view libraries = "libraries";
constexpr std::string_view invalid_path_characters = "\"\\\r\n";

}  // namespace package_syntax

constexpr std::string_view triple_quote = "\"\"\"";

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
        const auto error = zen_first_syntax_error(root);
        throw Diagnostic{DiagnosticCode::InvalidSyntax, {error.begin, error.end}};
    }
}

Span identifier(TSNode node) {
    require(is(node, node_kind::identifier), node, DiagnosticCode::ExpectedIdentifier);
    return span(node);
}

struct NamedChildren {
    struct End {};

    struct Iterator {
        TSNode node;

        TSNode operator*() const { return node; }
        bool operator!=(End) const { return !ts_node_is_null(node); }
        void operator++() { node = skip_extras(ts_node_next_named_sibling(node)); }
    };

    TSNode parent;
    Iterator begin() const { return {skip_extras(ts_node_named_child(parent, 0))}; }
    End end() const { return {}; }
    bool empty() const { return ts_node_is_null(begin().node); }

    static TSNode skip_extras(TSNode node) {
        while (!ts_node_is_null(node) && ts_node_is_extra(node)) node = ts_node_next_named_sibling(node);
        return node;
    }
};

TSNode only_child(TSNode node, DiagnosticCode code) {
    const NamedChildren children{node};
    auto cursor = children.begin();
    require(cursor != children.end(), node, code);
    const auto result = *cursor;
    ++cursor;
    if (cursor != children.end()) throw Diagnostic{code, span(*cursor)};
    return result;
}

template <typename Read>
auto read_children(TSNode node, Read read) {
    std::vector<decltype(read(TSNode{}))> children;
    for (const auto child : NamedChildren{node}) children.push_back(read(child));
    return children;
}

ExprId append(Function& fn, Expr expr) {
    const auto id = static_cast<ExprId>(fn.expressions.size());
    fn.expressions.push_back(std::move(expr));
    return id;
}

BinaryOp read_binary_op(TSNode node) {
    if (!ts_node_is_null(node)) {
        if (const auto op = find_binary_op(ts_node_type(node))) return *op;
    }
    throw Diagnostic{DiagnosticCode::UnsupportedOperator, span(node)};
}

struct TargetScope {
    TargetOs os;
    bool has_target = false;
    bool has_module_type = false;
    std::unordered_map<std::string_view, TSNode> functions{};

    static TargetScope read(std::string_view source, TSNode root, TargetOs os);
    bool is_provider(std::string_view source, TSNode decl) const;
    TSNode module(std::string_view source, TSNode path) const;
    TSNode value(std::string_view source, TSNode node, bool required = false) const;
};

struct ReadContext {
    std::string_view source;
    Ast& ast;
    TargetScope target;
    std::unordered_set<std::string_view> qualifiers{};
    std::map<std::tuple<std::string_view, std::string_view, std::string_view>, std::size_t> method_signatures{};
    std::unordered_map<std::string_view, std::pair<std::size_t, SourceKind>> imports{};
};

bool is_builtin_import(TSNode node) {
    return is(node, node_kind::import_declaration) && is(field(node, field_name::module), node_kind::builtin_path);
}

bool plain_definition(TSNode decl);

bool TargetScope::is_provider(std::string_view source, TSNode decl) const {
    if (!has_module_type || !is(decl, node_kind::declaration)) return false;
    const auto fn = field(decl, field_name::value);
    const auto result = field(fn, field_name::return_type);
    return is(fn, node_kind::function) && is(result, node_kind::identifier) &&
           source_text(source, span(result)) == builtin_name::module_type;
}

// Never silently fold a user's target.os field as the builtin.
void check_builtin_names(std::string_view source, TSNode node, const TargetScope& scope) {
    TSNode name{};
    if (is(node, node_kind::declaration) || is(node, node_kind::declaration_statement))
        name = field(field(node, field_name::name), field_name::name);
    else if (is(node, node_kind::parameter) || is(node, node_kind::type_parameter) ||
             is(node, node_kind::deferred_statement) || is(node, node_kind::import_name))
        name = field(node, field_name::name);
    else if (is(node, node_kind::let_statement)) name = field(node, field_name::target);
    else if (is(node, node_kind::destructure_pattern)) name = field(node, field_name::binder);
    if (!ts_node_is_null(name)) {
        const auto binding = source_text(source, span(name));
        require(!(scope.has_target && binding == builtin_name::target) &&
                !(scope.has_module_type && binding == builtin_name::module_type),
                name, DiagnosticCode::ShadowedBuiltin);
    }
    for (const auto child : NamedChildren{node}) check_builtin_names(source, child, scope);
}

TSNode ungroup(TSNode node) {
    while (is(node, node_kind::parenthesized_expression))
        node = only_child(node, DiagnosticCode::UnsupportedExpression);
    return node;
}

bool named_module(TSNode node) {
    return is(node, node_kind::local_path) || is(node, node_kind::remote_path) || is(node, node_kind::std_path);
}

TSNode match_arm(TSNode branch) {
    const auto arm = only_child(branch, DiagnosticCode::ExpectedMatchArms);
    require(is(arm, node_kind::match_arm), arm, DiagnosticCode::ExpectedMatchArms);
    return arm;
}

// Check every leaf's syntax. Only the selected arm resolves a path or calls a provider.
void check_module_expression(TSNode expression) {
    const auto node = ungroup(expression);
    if (named_module(node) || is(node, node_kind::call_expression)) return;
    require(is(node, node_kind::match_expression), node, DiagnosticCode::ExpectedModulePath);
    const auto subject = field(node, field_name::subject);
    for (const auto branch : NamedChildren{node}) {
        if (!ts_node_eq(branch, subject)) check_module_expression(field(match_arm(branch), field_name::value));
    }
}

TargetScope TargetScope::read(std::string_view source, TSNode root, TargetOs os) {
    TargetScope scope{os};
    for (const auto child : NamedChildren{root}) {
        if (!is_builtin_import(child)) continue;
        require(!scope.has_target && !scope.has_module_type, child, DiagnosticCode::DuplicateImportedModule);
        for (const auto entry : NamedChildren{child}) {
            if (!is(entry, node_kind::import_name)) continue;
            const auto name = field(entry, field_name::name);
            const auto text = source_text(source, span(name));
            require(text == builtin_name::target || text == builtin_name::module_type,
                    name, DiagnosticCode::UnknownImportedName);
            require(ts_node_is_null(field(entry, field_name::exported)), entry, DiagnosticCode::UnsupportedImportReexport);
            auto& imported = text == builtin_name::target ? scope.has_target : scope.has_module_type;
            require(!imported, entry, DiagnosticCode::DuplicateImportedName);
            imported = true;
        }
    }
    if (!scope.has_target && !scope.has_module_type) return scope;
    // Collect providers before evaluating imports so declaration order is irrelevant.
    for (const auto child : NamedChildren{root}) {
        if (is_builtin_import(child)) continue;
        check_builtin_names(source, child, scope);
        if (!scope.is_provider(source, child)) continue;
        const auto name = field(child, field_name::name);
        const auto fn = field(child, field_name::value);
        const auto body = field(fn, field_name::body);
        const auto tail = field(body, field_name::value);
        constexpr auto invalid = DiagnosticCode::InvalidModuleFunction;
        require(plain_definition(child) && ts_node_is_null(field(name, field_name::exported)) &&
                ts_node_is_null(field(name, field_name::type_parameters)) &&
                ts_node_is_null(field(fn, field_name::type_parameters)) &&
                NamedChildren{field(fn, field_name::parameters)}.empty() &&
                !ts_node_is_null(tail) && ts_node_eq(only_child(body, invalid), tail), child, invalid);
        check_module_expression(tail);
        const auto key = source_text(source, identifier(field(name, field_name::name)));
        require(scope.functions.emplace(key, tail).second, name, DiagnosticCode::DuplicateFunction);
    }
    return scope;
}

TSNode TargetScope::module(std::string_view source, TSNode path) const {
    if (is(path, node_kind::local_root) || named_module(path)) return path;
    check_module_expression(path);
    // Each call tail-selects one expression. Crossing more functions than
    // declared proves a cycle without recursion or a second lookup table.
    auto remaining = functions.size();
    for (;;) {
        path = ungroup(path);
        if (named_module(path)) return path;
        if (is(path, node_kind::match_expression)) {
            path = value(source, path, true);
            continue;
        }
        const auto name = field(path, field_name::function);
        require(is(name, node_kind::identifier) &&
                ts_node_is_null(field(path, field_name::type_arguments)) &&
                NamedChildren{field(path, field_name::arguments)}.empty(), path, DiagnosticCode::InvalidModuleFunction);
        const auto found = functions.find(source_text(source, span(name)));
        require(found != functions.end(), name, DiagnosticCode::InvalidModuleFunction);
        require(remaining != 0, name, DiagnosticCode::ModuleCycle);
        --remaining;
        path = found->second;
    }
}

bool is_target_os(std::string_view source, TSNode subject) {
    if (!is(subject, node_kind::member_expression)) return false;
    const auto object = field(subject, field_name::object);
    return is(object, node_kind::identifier) && source_text(source, span(object)) == builtin_name::target &&
           source_text(source, span(field(subject, field_name::property))) == builtin_name::os;
}

TargetOs target_os_tag(std::string_view name, TSNode pattern) {
    for (const auto& entry : target_os_names)
        if (entry.tag == name) return entry.os;
    throw Diagnostic{DiagnosticCode::UnknownTargetOs, span(pattern)};
}

// Validate every pattern, but only put the chosen expression or import into the AST.
TSNode TargetScope::value(std::string_view source, TSNode match, bool required) const {
    const auto subject = field(match, field_name::subject);
    if (!has_target || !is_target_os(source, subject)) {
        require(!required, match, DiagnosticCode::ExpectedTargetMatch);
        return match;
    }
    TSNode selected{};
    bool fallback = false;
    std::unordered_set<TargetOs> tags;
    for (const auto branch : NamedChildren{match}) {
        if (ts_node_eq(branch, subject)) continue;
        const auto arm = match_arm(branch);
        const auto pattern = field(arm, field_name::pattern);
        require(!fallback, pattern, DiagnosticCode::UnreachableMatchArm);
        const auto value = field(arm, field_name::value);
        if (is(pattern, node_kind::wildcard_pattern)) {
            fallback = true;
            if (ts_node_is_null(selected)) selected = value;
            continue;
        }
        require(is(pattern, node_kind::path_pattern) && is(ts_node_child(pattern, 0), node_kind::dot),
                pattern, DiagnosticCode::UnknownTargetOs);
        const auto name = source_text(source, identifier(only_child(pattern, DiagnosticCode::UnknownTargetOs)));
        const auto tag = target_os_tag(name, pattern);
        require(tags.insert(tag).second, pattern, DiagnosticCode::DuplicateTaggedArm);
        if (tag == os) selected = value;
    }
    require(!ts_node_is_null(selected), match, DiagnosticCode::MissingTargetOs);
    return selected;
}

struct TraitBinder {
    std::string_view source;
    std::string_view name;

    bool matches(Span span) const { return !name.empty() && source_text(source, span) == name; }
};

enum class TryPlacement { Nested, WholeValue, StatementCall, CallArgument };

TryPlacement call_operand_placement(TryPlacement placement) {
    return placement == TryPlacement::Nested ? placement : TryPlacement::CallArgument;
}

ExprId read_expr(Function& fn, const ReadContext& context, TSNode node, TryPlacement placement = TryPlacement::Nested);
TypeSyntaxId read_type(Ast& ast, TSNode node, TraitBinder binder = {});

ExprId read_receiver(Function& fn, const ReadContext& context, TSNode receiver, NameUse use, TryPlacement placement) {
    return is(receiver, node_kind::identifier) ? append(fn, {span(receiver), NameExpr{use}})
                                               : read_expr(fn, context, receiver, call_operand_placement(placement));
}

std::vector<TypeSyntaxId> read_type_arguments(Ast& ast, TSNode node, TraitBinder binder = {}) {
    return read_children(node, [&](TSNode argument) { return read_type(ast, argument, binder); });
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
    if (binding) payload = append(fn, {*binding, MatchPayload{subject, std::nullopt, tag}});
    const auto expression = read_expr(fn, context, value, placement);
    if (payload) std::get<MatchPayload>(fn.expressions.at(*payload).node).scope_end = expression;
    return {expression, payload};
}

Expr read_match(Function& fn, const ReadContext& context, TSNode node, TryPlacement placement) {
    const auto subject = field(node, field_name::subject);
    const auto subject_id = read_expr(fn, context, subject);
    const auto arm_placement = call_operand_placement(placement);
    MatchExpr match{subject_id, {}};
    const auto true_case = static_cast<std::uint32_t>(BooleanCase::True);
    const auto false_case = static_cast<std::uint32_t>(BooleanCase::False);
    std::unordered_set<std::string_view> tags;
    std::optional<bool> boolean_match;
    for (const auto branch : NamedChildren{node}) {
        if (ts_node_eq(branch, subject)) continue;
        const auto arm = only_child(branch, DiagnosticCode::ExpectedMatchArms);
        const auto pattern = field(arm, field_name::pattern);
        require(is(arm, node_kind::match_arm), arm, DiagnosticCode::ExpectedMatchArms);
        require(!match.has_fallback(), pattern, DiagnosticCode::UnreachableMatchArm);
        auto value = field(arm, field_name::value);
        if (is(value, node_kind::block)) {
            const auto tail = field(value, field_name::value);
            require(ts_node_eq(only_child(value, DiagnosticCode::ExpectedArmExpression), tail),
                    value, DiagnosticCode::ExpectedArmExpression);
            value = tail;
        }
        if (is(pattern, node_kind::wildcard_pattern)) {
            match.arms.push_back({read_expr(fn, context, value, arm_placement), std::nullopt, span(pattern)});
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
        std::uint32_t index = 0;
        if (boolean) {
            index = is(ts_node_child(pattern, 0), node_kind::true_literal) ? true_case : false_case;
            require(match.arms.empty() || (match.arms.size() == 1 && match.arms.front().pattern->case_index != index),
                    pattern, DiagnosticCode::DuplicateBooleanArm);
        }
        match.arms.push_back({expression, TaggedArm{tag, payload, index, ignores_payload}, span(pattern)});
    }
    if (!boolean_match.value_or(true)) {
        match.kind = MatchKind::Tagged;
        return {span(node), std::move(match)};
    }
    if (match.has_fallback() && match.arms.size() == 3) {
        throw Diagnostic{DiagnosticCode::UnreachableMatchArm, match.arms.back().span};
    }
    require(match.arms.size() == 2, node, DiagnosticCode::ExpectedBooleanArms);
    const bool true_first = match.arms.front().pattern->case_index == true_case;
    if (match.has_fallback()) match.arms.back().pattern = TaggedArm{{}, std::nullopt, true_first ? false_case : true_case};
    if (!true_first) std::swap(match.arms[0], match.arms[1]);
    return {span(node), std::move(match)};
}

ExprId read_expr(Function& fn, const ReadContext& context, TSNode node, TryPlacement placement) {
    const auto range = span(node);
    if (is(node, node_kind::identifier)) {
        return append(fn, {range, NameExpr{}});
    }
    if (is(node, node_kind::number_literal)) {
        return append(fn, {range, NumberLiteral{range, false}});
    }
    if (is(node, node_kind::char_literal)) return append(fn, {range, ByteLiteral{}});
    if (is(node, node_kind::string_literal)) {
        return append(fn, {range, StringLiteral{}});
    }
    if (is(node, node_kind::boolean_literal)) {
        return append(fn, {range, BooleanLiteral{is(ts_node_child(node, 0), node_kind::true_literal)}});
    }
    if (is(node, node_kind::unit)) return append(fn, {range, UnitValue{}});
    if (is(node, node_kind::match_expression)) {
        const auto value = context.target.value(context.source, node);
        if (!ts_node_eq(value, node)) return read_expr(fn, context, value, placement);
        return append(fn, read_match(fn, context, node, placement));
    }
    if (is(node, node_kind::parenthesized_expression)) {
        return read_expr(fn, context, only_child(node, DiagnosticCode::UnsupportedExpression), placement);
    }
    if (is(node, node_kind::try_expression)) {
        require(placement == TryPlacement::WholeValue || placement == TryPlacement::CallArgument,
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
        const auto object = read_receiver(fn, context, qualifier, NameUse::FieldReceiver, placement);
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
            const auto id = append(fn, {range, GenericCall{name, std::move(generic_arguments), arguments}});
            fn.generic_calls.push_back(id);
            return id;
        }
        const bool allow_try = placement != TryPlacement::Nested;
        if (is(callee, node_kind::identifier)) {
            const auto arguments = read_arguments(fn, context, args, true, std::nullopt, allow_try);
            return append(fn, {range, CallExpr{span(callee), arguments}});
        }
        require(is(callee, node_kind::member_expression), node, DiagnosticCode::UnsupportedExpression);
        const auto object = field(callee, field_name::object);
        const auto property = identifier(field(callee, field_name::property));
        if (is(object, node_kind::meta_expression)) {
            const auto method = find_builtin(BuiltinKind::MetaMethod, source_text(context.source, property));
            require(method == Builtin::Implementations, callee, DiagnosticCode::UnsupportedExpression);
            require(NamedChildren{args}.empty(), args, DiagnosticCode::ArgumentCountMismatch);
            const auto trait = identifier(only_child(object, DiagnosticCode::ExpectedIdentifier));
            return append(fn, {range, TraitImplementations{trait}});
        }
        const auto tag = find_builtin(BuiltinKind::Constructor, source_text(context.source, property));
        const bool result_case = tag == Builtin::ResOk || tag == Builtin::ResErr;
        if ((result_case || tag == Builtin::ResSome || tag == Builtin::ResNone) && is(object, node_kind::identifier) &&
            find_builtin(BuiltinKind::Type, source_text(context.source, span(object))) == Builtin::ResType) {
            const auto arguments = read_arguments(fn, context, args);
            require(arguments.count == (tag == Builtin::ResNone ? 0u : 1u),
                    node, DiagnosticCode::ArgumentCountMismatch);
            const auto value = arguments.count ? std::optional{fn.arguments.at(arguments.begin).value}
                                               : std::nullopt;
            const auto index = result_case
                ? result_case_index(tag == Builtin::ResOk ? ResultCase::Ok : ResultCase::Err)
                : optional_case_index(tag == Builtin::ResSome ? OptionalCase::Some : OptionalCase::None);
            return append(fn, {range, TaggedValue{value, index, result_case ? TaggedFamily::Result : TaggedFamily::Optional}});
        }
        if (is(object, node_kind::identifier)) {
            const auto owner = span(object);
            if (context.qualifiers.count(source_text(context.source, owner))) {
                const auto arguments = read_arguments(fn, context, args);
                return append(fn, {range, QualifiedCall{owner, property, arguments}});
            }
        }
        const auto receiver = read_receiver(fn, context, object, NameUse::MethodReceiver, placement);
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
        return append(fn, {range, LogicalNot{read_expr(fn, context, operand, call_operand_placement(placement))}});
    }
    require(is(node, node_kind::binary_expression), node, DiagnosticCode::UnsupportedExpression);
    const auto op = field(node, field_name::op);
    const bool is_or = is(op, node_kind::logical_or);
    const bool logical = is_or || is(op, node_kind::logical_and);
    const auto operand_placement = call_operand_placement(placement);
    const auto left = read_expr(fn, context, field(node, field_name::left), operand_placement);
    const auto right = read_expr(fn, context, field(node, field_name::right), operand_placement);
    if (logical) {
        return append(fn, {range, LogicalExpr{left, right, is_or}});
    }
    return append(fn, {range, BinaryExpr{read_binary_op(op), left, right}});
}

Block read_block(Function& fn, const ReadContext& context, TSNode node);

// Only a function or a returning guard can complete with an implicit unit value.
Block read_return_block(Function& fn, const ReadContext& context, TSNode node) {
    auto block = read_block(fn, context, node);
    if (!block.tail && fn.return_annotation &&
        std::holds_alternative<UnitType>(context.ast.type_syntax.at(fn.return_annotation->index).node)) {
        block.tail = append(fn, {{block.span.end, block.span.end}, UnitValue{}});
    }
    return block;
}

Stmt read_stmt(Function& fn, const ReadContext& context, TSNode node) {
    const auto range = span(node);
    if (is(node, node_kind::return_guard_statement)) {
        const auto value = field(node, field_name::value);
        const auto pattern = field(node, field_name::pattern);
        const auto placement = ts_node_is_null(pattern) ? TryPlacement::StatementCall : TryPlacement::Nested;
        const auto condition = read_expr(fn, context, field(node, field_name::condition), placement);
        std::optional<TaggedArm> arm;
        if (!ts_node_is_null(pattern)) {
            const auto tag = identifier(field(pattern, field_name::name));
            const auto binder = identifier(field(pattern, field_name::binder));
            arm = TaggedArm{tag, append(fn, {binder, MatchPayload{condition, std::nullopt, tag}})};
        }
        auto body = is(value, node_kind::block) ? read_return_block(fn, context, value)
                                                : Block{span(value), {}, read_expr(fn, context, value)};
        require(body.tail.has_value(), value, DiagnosticCode::MissingGuardValue);
        return {range, ReturnGuard{condition, std::move(body), arm}};
    }
    if (is(node, node_kind::while_statement)) {
        const auto condition = read_expr(fn, context, field(node, field_name::condition), TryPlacement::StatementCall);
        auto body = read_block(fn, context, field(node, field_name::body));
        if (body.tail) {
            throw Diagnostic{DiagnosticCode::ExpectedLoopStatements, fn.expressions.at(*body.tail).span};
        }
        return {range, LoopStmt{condition, std::move(body)}};
    }
    const bool deferred = is(node, node_kind::deferred_statement);
    if (deferred || is(node, node_kind::let_statement)) {
        const auto target = field(node, deferred ? field_name::name : field_name::target);
        const auto name = identifier(target);
        auto marker = ts_node_next_sibling(target);
        while (!ts_node_is_null(marker) && ts_node_is_extra(marker)) {
            marker = ts_node_next_sibling(marker);
        }
        const auto op = field(node, field_name::op);
        const auto type = field(node, field_name::type);
        const auto value = field(node, field_name::value);
        const bool writable = is(op, node_kind::mutable_equals) || is(marker, node_kind::double_colon);
        if (deferred) return {range, DeferredStmt{name, read_type(context.ast, type), writable}};
        std::optional<TypeSyntaxId> annotation;
        if (!ts_node_is_null(type)) annotation = read_type(context.ast, type);
        return {range, LetStmt{name, read_expr(fn, context, value, TryPlacement::WholeValue), writable, annotation}};
    }
    require(is(node, node_kind::expression_statement), node, DiagnosticCode::UnsupportedStatement);
    const auto expression = only_child(node, DiagnosticCode::ExpectedStatementExpression);
    return {range, ExprStmt{read_expr(fn, context, expression, TryPlacement::WholeValue)}};
}

Block read_block(Function& fn, const ReadContext& context, TSNode node) {
    Block block{span(node), {}, std::nullopt};
    const auto tail = field(node, field_name::value);
    for (const auto child : NamedChildren{node}) {
        if (!ts_node_eq(child, tail)) block.statements.push_back(read_stmt(fn, context, child));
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

template <typename Leaf, typename Application>
auto read_type_node(TSNode node, Leaf leaf, Application application) {
    if (is(node, node_kind::identifier)) return leaf(NamedType{});
    if (is(node, node_kind::unit)) return leaf(UnitType{});
    if (is(node, node_kind::number_literal)) return leaf(NumericTypeArgument{});
    require(is(node, node_kind::generic_type), node, DiagnosticCode::UnsupportedTypeSyntax);
    return application(identifier(field(node, field_name::name)), field(node, field_name::arguments));
}

TypeSyntaxId read_type(Ast& ast, TSNode node, TraitBinder binder) {
    return read_type_node(node,
        [&](auto leaf) {
            const auto token = span(node);
            if constexpr (std::is_same_v<decltype(leaf), NamedType>) {
                if (binder.matches(token)) return append_type(ast, {token, TypeParameterRef{}});
            }
            return append_type(ast, {token, leaf});
        },
        [&](Span name, TSNode arguments) {
            require(!binder.matches(name), node, DiagnosticCode::UnsupportedTraitType);
            return append_type(ast, {span(node), AppliedType{name, read_type_arguments(ast, arguments, binder)}});
        });
}

bool plain_definition(TSNode decl) {
    return is(field(decl, field_name::op), node_kind::equals) && ts_node_is_null(field(decl, field_name::type));
}

VariantDecl read_variant(Ast& ast, TSNode decl, TSNode body) {
    const auto name = field(decl, field_name::name);
    require(plain_definition(decl) &&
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

ConstantDecl read_constant(const ReadContext& context, TSNode decl, TSNode body, SourceKind kind) {
    const auto name = field(decl, field_name::name);
    const bool exported = !ts_node_is_null(field(name, field_name::exported));
    const bool string_literal = is(body, node_kind::string_literal);
    require((kind == SourceKind::Implementation || exported) &&
                plain_definition(decl) &&
                ts_node_is_null(field(name, field_name::type_parameters)),
            decl, string_literal ? DiagnosticCode::ExpectedStringConstant : DiagnosticCode::ExpectedConstantGroup);
    const auto binding = identifier(field(name, field_name::name));
    if (string_literal) return {binding, span(decl), exported, span(body)};

    std::unordered_set<std::string_view> members;
    auto group = read_children(body, [&](TSNode entry) {
        const auto discriminant = field(entry, field_name::discriminant);
        const auto value = is(discriminant, node_kind::match_expression)
            ? context.target.value(context.source, discriminant) : discriminant;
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
        return ConstantMember{member, span(value), integer_type, span(discriminant)};
    });
    return {binding, span(decl), exported, std::move(group)};
}

Span read_parameter_name(TSNode param) {
    require(is(field(param, field_name::mutability), node_kind::colon),
            param, DiagnosticCode::ExpectedImmutableParameter);
    return identifier(field(param, field_name::name));
}

std::vector<Parameter> read_parameters(Ast& ast, TSNode fn, TraitBinder binder = {}) {
    return read_children(field(fn, field_name::parameters), [&](TSNode param) {
        return Parameter{read_parameter_name(param), read_type(ast, field(param, field_name::type), binder)};
    });
}

bool starts_with_trait_signature(TSNode body) {
    const auto member = *NamedChildren{body}.begin();
    return !ts_node_is_null(member) && is(field(member, field_name::type), node_kind::function_signature);
}

TraitDecl read_trait(const ReadContext& context, TSNode decl, TSNode body) {
    auto& ast = context.ast;
    const auto name = field(decl, field_name::name);
    require(plain_definition(decl), decl, DiagnosticCode::ExpectedTraitSignature);
    const auto parameters = field(name, field_name::type_parameters);
    require(!ts_node_is_null(parameters), name, DiagnosticCode::InvalidTraitParameter);
    const auto parameter = only_child(parameters, DiagnosticCode::InvalidTraitParameter);
    require(ts_node_is_null(field(parameter, field_name::bound)), parameter, DiagnosticCode::InvalidTraitParameter);
    TraitDecl trait{identifier(field(name, field_name::name)), !ts_node_is_null(field(name, field_name::exported)),
                    identifier(field(parameter, field_name::name)), {}};
    const TraitBinder binder{context.source, source_text(context.source, trait.receiver)};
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
        return TraitMethodDecl{identifier(field(method, field_name::name)), read_parameters(ast, signature, binder),
                               read_type(ast, field(signature, field_name::return_type), binder)};
    });
    return trait;
}

CImport read_ffi(const ReadContext& context, TSNode node) {
    node = ungroup(node);
    while (is(node, node_kind::match_expression)) {
        node = ungroup(context.target.value(context.source, node, true));
    }
    require(is(node, node_kind::ffi_expression), node, DiagnosticCode::ExpectedForeignExpression);
    const auto adapter = field(node, field_name::adapter);
    require(is(adapter, node_kind::c_symbol), node, DiagnosticCode::UnsupportedForeignAdapter);
    const auto header = field(adapter, field_name::header);
    const auto symbol = span(field(adapter, field_name::symbol));
    const auto host = field(node, field_name::host);
    if (ts_node_is_null(host))
        return {ts_node_is_null(header) ? std::nullopt : std::optional{span(header)}, symbol, CAdapter::Direct};
    require(!ts_node_is_null(header), node, DiagnosticCode::InvalidNativeHeader);
    const auto name = source_text(context.source, span(host));
    for (const auto& [key, kind] : c_adapters)
        if (name == key) return {span(header), symbol, kind};
    throw Diagnostic{DiagnosticCode::UnsupportedForeignAdapter, span(host)};
}

NativeDecl read_foreign_signature(ReadContext& context, TSNode decl, TSNode signature) {
    const auto name = field(decl, field_name::name);
    require(ts_node_is_null(field(name, field_name::exported)) &&
                ts_node_is_null(field(name, field_name::type_parameters)) &&
                ts_node_is_null(field(signature, field_name::type_parameters)),
            decl, DiagnosticCode::ExpectedForeignSignature);
    const auto expression = field(decl, field_name::initializer);
    require(!ts_node_is_null(expression), decl, DiagnosticCode::ExpectedForeignExpression);
    auto& ast = context.ast;
    return {identifier(field(name, field_name::name)), read_parameters(ast, signature),
            read_type(ast, field(signature, field_name::return_type)), read_ffi(context, expression)};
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

Function read_function_signature(const ReadContext& context, TSNode name, TSNode fn, SourceKind kind) {
    const auto return_type = field(fn, field_name::return_type);
    std::optional<TypeSyntaxId> return_annotation;
    if (!ts_node_is_null(return_type)) {
        return_annotation = read_type(context.ast, return_type);
    }
    const bool exported = !ts_node_is_null(field(name, field_name::exported));
    return {
        identifier(field(name, field_name::name)),
        exported,
        read_type_parameters(fn, exported && kind == SourceKind::Implementation),
        read_parameters(context.ast, fn),
        return_annotation,
        {}, {}, {}, {}, {},
    };
}

Function read_function(const ReadContext& context, TSNode decl, SourceKind kind) {
    const auto fn = function_value(decl, kind);
    auto function = read_function_signature(context, field(decl, field_name::name), fn, kind);
    if (is(fn, node_kind::function)) {
        function.body = read_return_block(function, context, field(fn, field_name::body));
        if (kind == SourceKind::Interface) function.interface_definition = span(decl);
    } else if (!function.type_parameters.empty()) {
        throw Diagnostic{DiagnosticCode::UnsupportedGenericDeclaration, function.name};
    }
    return function;
}

bool matching_type_annotation(const ReadContext& context, const TypeSyntax* expected, TSNode node) {
    const auto same_name = [&](Span left, Span right) {
        return source_text(context.source, left) == source_text(context.source, right);
    };
    return read_type_node(node,
        [&](auto leaf) {
            return expected && std::holds_alternative<decltype(leaf)>(expected->node) &&
                   (std::is_same_v<decltype(leaf), UnitType> || same_name(expected->span, span(node)));
        },
        [&](Span name, TSNode arguments) {
            const auto* applied = expected ? std::get_if<AppliedType>(&expected->node) : nullptr;
            bool matches = applied && same_name(applied->name, name);
            std::size_t index = 0;
            for (const auto argument : NamedChildren{arguments}) {
                const auto* type = applied && index < applied->arguments.size()
                    ? &context.ast.type_syntax.at(applied->arguments[index].index) : nullptr;
                // Validate remaining syntax even after a mismatch.
                matches = matching_type_annotation(context, type, argument) && matches;
                ++index;
            }
            return matches && index == applied->arguments.size();
        });
}

void read_interface_body(const ReadContext& context, TSNode decl, TSNode fn, Function& function) {
    require(!function.body && !function.foreign, decl, DiagnosticCode::DuplicateFunction);
    const auto type_parameters = field(fn, field_name::type_parameters);
    require(ts_node_is_null(type_parameters), type_parameters, DiagnosticCode::UnsupportedGenericDeclaration);
    const auto return_type = field(fn, field_name::return_type);
    require(!ts_node_is_null(return_type), fn, DiagnosticCode::MissingReturnAnnotation);

    const auto parameters = field(fn, field_name::parameters);
    std::size_t index = 0;
    std::optional<Span> mismatch;
    for (const auto parameter : NamedChildren{parameters}) {
        const auto name = read_parameter_name(parameter);
        const auto* expected = index < function.parameters.size() ? &function.parameters[index] : nullptr;
        const auto* type = expected ? &context.ast.type_syntax.at(expected->annotation.index) : nullptr;
        const bool matches = matching_type_annotation(context, type, field(parameter, field_name::type));
        if (!mismatch && expected && (!matches || source_text(context.source, expected->name) != source_text(context.source, name))) {
            mismatch = name;
        }
        ++index;
    }
    require(index == function.parameters.size(), parameters, DiagnosticCode::InterfaceParameterMismatch);
    if (mismatch) throw Diagnostic{DiagnosticCode::InterfaceParameterMismatch, *mismatch};
    const auto& result = context.ast.type_syntax.at(function.return_annotation.value().index);
    require(matching_type_annotation(context, &result, return_type), return_type, DiagnosticCode::InterfaceResultMismatch);
    function.body = read_return_block(function, context, field(fn, field_name::body));
}

ImportDecl read_import(const ReadContext& context, TSNode decl) {
    const auto path = context.target.module(context.source, field(decl, field_name::module));
    const auto scope = is(path, node_kind::local_root) ? ImportScope::Aggregate :
                       is(path, node_kind::std_path) ? ImportScope::Standard :
                       is(path, node_kind::remote_path) ? ImportScope::Remote : ImportScope::Local;
    const auto module = scope == ImportScope::Aggregate ? span(path)
        : identifier(only_child(path, DiagnosticCode::ExpectedIdentifier));
    ImportDecl import{module, {}, scope, span(path)};
    for (const auto child : NamedChildren{decl}) {
        if (!is(child, node_kind::import_name)) continue;
        require(ts_node_is_null(field(child, field_name::exported)), child,
                DiagnosticCode::UnsupportedImportReexport);
        import.names.push_back(identifier(field(child, field_name::name)));
    }
    return import;
}

Span package_path(std::string_view source, TSNode value) {
    require(is(value, node_kind::string_literal), value, DiagnosticCode::InvalidPackagePath);
    const auto spelling = source_text(source, span(value));
    const auto path = spelling.substr(1, spelling.size() - 2);
    require(!path.empty() && path.front() != '/' &&
                path.find_first_of(package_syntax::invalid_path_characters) == std::string_view::npos &&
                path.find('\0') == std::string_view::npos,
            value, DiagnosticCode::InvalidPackagePath);
    return {span(value).begin + 1, span(value).end - 1};
}

std::vector<Span> package_paths(std::string_view source, TSNode value) {
    require(is(value, node_kind::array_literal), value, DiagnosticCode::InvalidPackagePathList);
    return read_children(value, [&](TSNode element) { return package_path(source, element); });
}

bool fetch_packages(std::string_view source, TSNode call) {
    const auto receiver = field(call, field_name::function);
    return is(call, node_kind::call_expression) && is(receiver, node_kind::member_expression) &&
           source_text(source, span(field(receiver, field_name::object))) == package_syntax::packages &&
           source_text(source, span(field(receiver, field_name::property))) == package_syntax::fetch &&
           ts_node_is_null(field(call, field_name::type_arguments)) && NamedChildren{field(call, field_name::arguments)}.empty();
}

PackageTarget read_target(std::string_view source, TSNode decl, bool external) {
    const auto name = field(decl, field_name::name);
    const auto call = field(decl, field_name::value);
    const auto constructor = field(call, field_name::function);
    require(is(decl, node_kind::declaration) && plain_definition(decl) &&
                ts_node_is_null(field(name, field_name::exported)) &&
                ts_node_is_null(field(name, field_name::type_parameters)) &&
                is(call, node_kind::call_expression) && is(constructor, node_kind::identifier) &&
                ts_node_is_null(field(call, field_name::type_arguments)),
            decl, DiagnosticCode::ExpectedPackageTarget);
    const auto kind = source_text(source, span(constructor));
    const bool test = kind == package_syntax::test;
    const bool executable = kind == package_syntax::executable;
    const bool consumer = test || executable;
    const bool git = kind == package_syntax::git;
    require(kind == package_syntax::library || (external ? git : consumer), constructor, DiagnosticCode::ExpectedPackageTarget);

    std::optional<Span> input, local, url, commit;
    bool fetch = false;
    std::optional<std::vector<Span>> dependencies;
    std::optional<Span> harness;
    std::optional<Span> header;
    std::optional<std::vector<Span>> native_sources;
    std::optional<std::vector<Span>> include_dirs;
    std::optional<std::vector<Span>> libraries;
    const auto args = field(call, field_name::arguments);
    for (const auto arg : NamedChildren{args}) {
        require(is(arg, node_kind::named_argument), arg, DiagnosticCode::InvalidPackageArgument);
        const auto key = field(arg, field_name::name);
        const auto value = field(arg, field_name::value);
        const auto label = source_text(source, span(key));
        if (label == package_syntax::source && !input) input = package_path(source, value);
        else if (git && label == package_syntax::url && !url) url = package_path(source, value);
        else if (git && label == package_syntax::commit && !commit) commit = package_path(source, value);
        else if (external) require(false, key, DiagnosticCode::InvalidPackageArgument);
        else if (consumer && label == package_syntax::local && !local) local = package_path(source, value);
        else if (consumer && label == package_syntax::packages && !fetch && fetch_packages(source, value)) fetch = true;
        else if (label == package_syntax::header && !test && !header) header = package_path(source, value);
        else if (label == package_syntax::dependencies && !dependencies) {
            require(is(value, node_kind::array_literal), value, DiagnosticCode::InvalidPackageDependencyList);
            dependencies = read_children(value, identifier);
        } else if (label == package_syntax::harness && test && !harness) harness = package_path(source, value);
        else if (label == package_syntax::native_sources && !test && !native_sources) {
            native_sources = package_paths(source, value);
        } else if (label == package_syntax::include_dirs && !test && !include_dirs) {
            include_dirs = package_paths(source, value);
        } else if (label == package_syntax::libraries && !libraries) {
            libraries = package_paths(source, value);
        } else require(false, key, DiagnosticCode::InvalidPackageArgument);
    }
    auto required = std::move(dependencies).value_or(std::vector<Span>{});
    require(input && (!git || (url && commit)) && (!test || ((!required.empty() || local || fetch) && harness)),
            decl, DiagnosticCode::MissingPackageArgument);
    const auto target_name = identifier(field(name, field_name::name));
    PackageTarget target{target_name, *input, std::move(required), StaticLibrary{},
                         {header, std::move(native_sources).value_or(std::vector<Span>{}),
                          std::move(include_dirs).value_or(std::vector<Span>{}),
                          std::move(libraries).value_or(std::vector<Span>{})}, local, fetch, {}};
    if (test) target.kind = TestTarget{*harness};
    if (executable) target.kind = Executable{};
    if (git) target.git = GitPackage{*url, *commit};
    return target;
}

void append_declaration_tokens(std::vector<std::string_view>& tokens, std::string_view source, TSNode node,
                               const TargetScope& target) {
    if (ts_node_is_extra(node) || is(node, node_kind::comma)) return;
    if (is(node, node_kind::match_expression) || is(node, node_kind::call_expression)) {
        const auto parent = ts_node_parent(node);
        if (is(parent, node_kind::import_declaration)) node = target.module(source, node);
        else if (is(parent, node_kind::braced_variant)) node = target.value(source, node);
    }
    if (is(node, node_kind::variant_payload)) {
        tokens.push_back(node_kind::colon);
        append_declaration_tokens(tokens, source, field(node, field_name::type), target);
        return;
    }
    const auto count = ts_node_child_count(node);
    if (count == 0) tokens.push_back(source_text(source, span(node)));
    for (std::uint32_t i = 0; i < count; ++i) {
        append_declaration_tokens(tokens, source, ts_node_child(node, i), target);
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

std::size_t add_method(ReadContext& context, ImplDecl& impl, Function function) {
    function.derived_name = impl_symbol(source_text(context.source, impl.target),
                                        source_text(context.source, function.name));
    const auto index = context.ast.functions.size();
    impl.methods.push_back({function.name, index});
    context.ast.functions.push_back(std::move(function));
    return index;
}

Function read_method_signature(const ReadContext& context, TSNode member) {
    const auto name = field(member, field_name::name);
    const auto value = field(member, field_name::value);
    require(is(field(member, field_name::op), node_kind::equals) &&
                ts_node_is_null(field(name, field_name::type_parameters)) &&
                ts_node_is_null(field(value, field_name::type_parameters)),
            member, DiagnosticCode::ExpectedMethodBinding);
    return read_function_signature(context, name, value, SourceKind::Implementation);
}

RecordDecl read_record(ReadContext& context, TSNode decl, TSNode body, SourceKind kind,
                       std::vector<FunctionDeclaration>& functions) {
    const auto name = field(decl, field_name::name);
    require(plain_definition(decl), decl, DiagnosticCode::ExpectedPlainRecord);
    const bool exported = !ts_node_is_null(field(name, field_name::exported));
    RecordDecl record{identifier(field(name, field_name::name)),
                      exported, {}, read_type_parameters(name, false)};
    auto& ast = context.ast;
    ImplDecl methods{record.name, std::nullopt, {}};
    for (const auto member : NamedChildren{body}) {
        const auto value = field(member, field_name::value);
        if (is(value, node_kind::function)) {
            require(kind == SourceKind::Implementation && record.type_parameters.empty(),
                    member, DiagnosticCode::ExpectedMethodBinding);
            auto function = read_method_signature(context, member);
            require(!function.exported || (exported && !ast.interface_source),
                    field(member, field_name::name), DiagnosticCode::HeaderMismatch);
            functions.push_back({member, add_method(context, methods, std::move(function))});
            continue;
        }
        const auto field_name_node = field(member, field_name::name);
        const auto marker = field(member, field_name::mutability);
        const bool writable = is(marker, node_kind::double_colon);
        require((is(marker, node_kind::colon) || writable) &&
                    ts_node_is_null(field(member, field_name::value)) &&
                    ts_node_is_null(field(field_name_node, field_name::type_parameters)),
                member, DiagnosticCode::ExpectedPlainRecordField);
        record.fields.push_back({identifier(field(field_name_node, field_name::name)),
                               read_type(ast, field(member, field_name::type)),
                               !ts_node_is_null(field(field_name_node, field_name::exported)), writable});
    }
    if (!methods.methods.empty()) {
        context.qualifiers.insert(source_text(context.source, record.name));
        ast.implementations.push_back(std::move(methods));
    }
    require(!record.fields.empty(), body, DiagnosticCode::ExpectedRecordFields);
    return record;
}

void read_impl(ReadContext& context, TSNode decl, SourceKind kind,
               std::vector<FunctionDeclaration>& functions) {
    auto& ast = context.ast;
    const auto source = context.source;
    const auto method = field(decl, field_name::method);
    require(source_text(source, span(method)) == node_kind::impl, method, DiagnosticCode::ExpectedImpl);
    ImplDecl impl{identifier(field(decl, field_name::target)), std::nullopt, {}};
    const auto trait = field(decl, field_name::trait);
    if (!ts_node_is_null(trait)) impl.trait = identifier(trait);
    const auto owner = source_text(source, impl.target);
    const auto trait_name = impl.trait ? source_text(source, *impl.trait) : std::string_view{};
    const auto body = field(decl, field_name::body);
    bool defines_header_method = false;
    for (const auto member : NamedChildren{body}) {
        const auto name = field(member, field_name::name);
        const auto value = field(member, field_name::value);
        const auto slot = identifier(field(name, field_name::name));
        const auto method_name = source_text(source, slot);
        const auto key = std::make_tuple(owner, trait_name, method_name);
        if (is(member, node_kind::impl_signature)) {
            require(kind == SourceKind::Interface && !ts_node_is_null(field(name, field_name::exported)) &&
                        ts_node_is_null(field(name, field_name::type_parameters)),
                    member, DiagnosticCode::ExpectedImplSignature);
            require(ts_node_is_null(field(value, field_name::type_parameters)),
                    value, DiagnosticCode::UnsupportedGenericDeclaration);
            const auto index = add_method(context, impl, {slot, true, {}, read_parameters(ast, value),
                read_type(ast, field(value, field_name::return_type)), {}, {}, {}, {}, {}});
            context.method_signatures.try_emplace(key, index);
            continue;
        }
        if (kind == SourceKind::Implementation && !ast.interface_source && is(value, node_kind::function) &&
            (!impl.trait || !ts_node_is_null(field(name, field_name::exported)))) {
            functions.push_back({member, add_method(context, impl, read_method_signature(context, member))});
            continue;
        }
        require(is(field(member, field_name::op), node_kind::equals) &&
                    ts_node_is_null(field(name, field_name::exported)) &&
                    ts_node_is_null(field(name, field_name::type_parameters)),
                member, DiagnosticCode::ExpectedMethodBinding);
        if (kind == SourceKind::Implementation && is(value, node_kind::function)) {
            const auto signature = context.method_signatures.find(key);
            require(signature != context.method_signatures.end(), name, DiagnosticCode::ExpectedImplSignature);
            functions.push_back({member, signature->second});
            defines_header_method = true;
            continue;
        }
        require(is(value, node_kind::identifier), member, DiagnosticCode::ExpectedMethodBinding);
        impl.methods.push_back({slot, span(value)});
    }
    if (!defines_header_method || !impl.methods.empty()) {
        context.qualifiers.insert(owner);
        ast.implementations.push_back(std::move(impl));
    }
}

std::vector<FunctionDeclaration> read_declarations(ReadContext& context, TSNode root, SourceKind kind) {
    require_source_file(root);
    context.target = TargetScope::read(context.source, root, context.target.os);
    auto& ast = context.ast;
    std::vector<FunctionDeclaration> functions;
    for (const auto child : NamedChildren{root}) {
        const auto value = field(child, field_name::value);
        const bool declaration = is(child, node_kind::declaration);
        if (context.target.is_provider(context.source, child)) continue;
        if (is(child, node_kind::import_declaration)) {
            if (is_builtin_import(child)) continue;
            auto imported = read_import(context, child);
            const auto module = imported.scope == ImportScope::Aggregate
                ? std::string_view{} : source_text(context.source, imported.module);
            const auto [entry, inserted] = context.imports.try_emplace(module, ast.imports.size(), kind);
            if (inserted) {
                ast.imports.push_back(std::move(imported));
            } else {
                auto& [index, declared_in] = entry->second;
                if (declared_in == kind || ast.imports[index].scope != imported.scope)
                    throw Diagnostic{DiagnosticCode::DuplicateImportedModule, imported.module};
                declared_in = kind;
                auto& names = ast.imports[index].names;
                names.insert(names.end(), imported.names.begin(), imported.names.end());
            }
        } else if (is(child, node_kind::impl_declaration)) {
            read_impl(context, child, kind, functions);
        } else if (kind == SourceKind::Implementation && declaration &&
                   is(field(child, field_name::op), node_kind::colon) && is(value, node_kind::function_signature)) {
            ast.natives.push_back(read_foreign_signature(context, child, value));
        } else if (!ts_node_is_null(field(child, field_name::initializer))) {
            throw Diagnostic{kind == SourceKind::Interface ? DiagnosticCode::UnsupportedImportedInterface
                                                          : DiagnosticCode::UnsupportedForeignAdapter, span(child)};
        } else if (declaration && is(ungroup(value), node_kind::ffi_expression) && !ast.interface_source) {
            throw Diagnostic{DiagnosticCode::UnknownForeignDeclaration, span(child)};
        } else if (declaration && is(value, node_kind::struct_body)) {
            if (starts_with_trait_signature(value)) ast.traits.push_back(read_trait(context, child, value));
            else {
                auto record = read_record(context, child, value, kind, functions);
                auto& records = record.type_parameters.empty() ? ast.records : ast.generic_records;
                records.push_back(std::move(record));
            }
        } else if (declaration && is(value, node_kind::enum_body)) {
            auto variant = read_variant(ast, child, value);
            context.qualifiers.insert(source_text(context.source, variant.name));
            ast.variants.push_back(std::move(variant));
        } else if (declaration && (is(value, node_kind::braced_enum_body) || is(value, node_kind::string_literal))) {
            ast.constants.push_back(read_constant(context, child, value, kind));
        } else {
            functions.push_back({child, std::nullopt});
        }
    }
    return functions;
}

void read_method_body(const ReadContext& context, const FunctionDeclaration& declaration) {
    const auto node = declaration.node;
    const auto fn = field(node, field_name::value);
    auto& function = context.ast.functions.at(*declaration.method_signature);
    if (!context.ast.interface_source || is(node, node_kind::member_declaration)) {
        function.body = read_return_block(function, context, field(fn, field_name::body));
    } else {
        read_interface_body(context, node, fn, function);
    }
}

void read_functions(ReadContext& context, TSNode root, SourceKind kind) {
    for (const auto& declaration : read_declarations(context, root, kind)) {
        if (declaration.method_signature) read_method_body(context, declaration);
        else context.ast.functions.push_back(read_function(context, declaration.node, kind));
    }
}

bool declares_exports(TSNode root) {
    for (const auto decl : NamedChildren{root}) {
        if (!ts_node_is_null(field(field(decl, field_name::name), field_name::exported))) return true;
    }
    return false;
}

void read_paired_functions(ReadContext& context, TSNode implementation, TSNode contract) {
    auto& ast = context.ast;
    ast.interface_source = span(contract);
    read_functions(context, contract, SourceKind::Interface);
    std::unordered_map<std::string, std::size_t> signatures;
    for (std::size_t i = 0; i < ast.functions.size(); ++i) {
        const auto& function = ast.functions[i];
        // A generic definition in the header already has its body.
        if (function.interface_definition) continue;
        if (!signatures.emplace(function.symbol(context.source), i).second) {
            throw Diagnostic{DiagnosticCode::DuplicateFunction, function.name};
        }
    }
    const auto public_count = ast.functions.size();
    for (const auto& [decl, method_signature] : read_declarations(context, implementation, SourceKind::Implementation)) {
        if (method_signature) {
            read_method_body(context, {decl, method_signature});
            continue;
        }
        const auto name = field(field(decl, field_name::name), field_name::name);
        const auto signature = ts_node_is_null(name) ? signatures.end()
                                                     : signatures.find(std::string(source_text(context.source, span(name))));
        const auto value = ungroup(field(decl, field_name::value));
        if (is(value, node_kind::ffi_expression) || is(value, node_kind::match_expression)) {
            require(signature != signatures.end(), decl, DiagnosticCode::UnknownForeignDeclaration);
            auto& function = ast.functions[signature->second];
            require(!function.body && !function.foreign, decl, DiagnosticCode::DuplicateFunction);
            require(plain_definition(decl) && ts_node_is_null(field(field(decl, field_name::name), field_name::type_parameters)),
                    decl, DiagnosticCode::ExpectedForeignSignature);
            function.foreign = read_ffi(context, value);
        } else if (signature == signatures.end()) {
            ast.functions.push_back(read_function(context, decl, SourceKind::Implementation));
        } else {
            read_interface_body(context, decl, function_value(decl, SourceKind::Implementation),
                                ast.functions[signature->second]);
        }
    }
    for (std::size_t i = 0; i < public_count; ++i) {
        const auto& function = ast.functions[i];
        if (!function.body && !function.foreign) throw Diagnostic{DiagnosticCode::MissingFunctionBody, function.name};
    }
}

}  // namespace

std::string decode_string_literal(std::string_view source, Span span) {
    const auto spelling = source_text(source, span);
    const bool character = spelling.front() == '\'';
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
        case '\'':
            if (character) { bytes.push_back('\''); break; }
            [[fallthrough]];
        default: {
            if (character) throw Diagnostic{DiagnosticCode::InvalidByteLiteral, span};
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

std::vector<std::string> exported_names(std::string_view source, TSNode root) {
    std::vector<std::string> names;
    if (ts_node_has_error(root)) return names;
    for (const auto decl : NamedChildren{root}) {
        if (!is(decl, node_kind::declaration)) continue;
        const auto binding = field(decl, field_name::name);
        if (!ts_node_is_null(field(binding, field_name::exported)))
            names.emplace_back(source_text(source, identifier(field(binding, field_name::name))));
    }
    return names;
}

std::variant<Ast, Diagnostic> read_ast(std::string&& source, TSNode root, SourceKind kind, TargetOs target_os, TSNode contract) try {
    Ast ast;
    ReadContext context{source, ast, {target_os}};
    // Inline exports supply their own signatures. The driver verifies the authored header against them.
    if (!ts_node_is_null(contract) && !declares_exports(root)) {
        read_paired_functions(context, root, contract);
    } else {
        if (kind == SourceKind::Interface) ast.interface_source = span(root);
        // A package import can supply types without exporting any code.
        read_functions(context, root, kind == SourceKind::PackageModule ? SourceKind::Implementation : kind);
    }
    if (kind == SourceKind::Implementation) {
        require(!ast.functions.empty() || !ast.constants.empty() || !ast.natives.empty(),
                root, DiagnosticCode::ExpectedFunctionOrConstant);
    }
    // Each selected package export can belong to a different interface range.
    const auto aggregate = std::find_if(ast.imports.begin(), ast.imports.end(), [](const auto& entry) {
        return entry.scope == ImportScope::Aggregate;
    });
    if (aggregate != ast.imports.end()) {
        auto names = std::move(aggregate->names);
        const auto path = aggregate->path;
        ast.imports.erase(aggregate);
        for (const auto name : names) ast.imports.push_back({name, {name}, ImportScope::Aggregate, path});
    }
    ast.source = std::move(source);
    return ast;
} catch (const Diagnostic& error) {
    return error;
}

std::variant<PackageTargets, Diagnostic> read_package(std::string_view source, TSNode root, bool external) try {
    require_source_file(root);
    auto targets = read_children(root, [&](TSNode target) { return read_target(source, target, external); });
    require(!targets.empty(), root, DiagnosticCode::ExpectedPackageTarget);
    return targets;
} catch (const Diagnostic& error) {
    return error;
}

std::variant<InterfaceDeclarations, Diagnostic> read_interface_declarations(std::string_view source, TSNode root, TargetOs os) try {
    require_source_file(root);
    const auto target = TargetScope::read(source, root, os);
    InterfaceDeclarations declarations;
    for (const auto child : NamedChildren{root}) {
        if (is_builtin_import(child) || target.is_provider(source, child)) continue;
        append_declaration_tokens(declarations.emplace_back(), source, child, target);
    }
    std::sort(declarations.begin(), declarations.end());
    return declarations;
} catch (const Diagnostic& error) {
    return error;
}

}  // namespace zen
