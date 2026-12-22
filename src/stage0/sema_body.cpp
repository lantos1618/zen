#include "sema_body.hpp"

#include "overloaded.hpp"
#include "sema_generics.hpp"

#include <cstddef>
#include <cstdint>
#include <utility>

namespace zen::sema_detail {

BodyChecker::BodyChecker(const Ast& ast, const Function& function,
                         const FunctionNames& names, const RecordNames& records, CheckedModule& module,
                         const MethodNames& methods, std::uint32_t first_native, GenericFunctions& generics,
                         const TypeBindings* types, const GenericFunctionScope* generic_scope)
    : ast_(ast), source_(ast.source), function_(function), names_(names), records_(records), module_(module),
      methods_(methods), first_native_(first_native), generics_(generics), types_(types),
      generic_scope_(generic_scope) {}

bool BodyChecker::owns_record(RecordType type) const {
    if (!generic_scope_) return module_.owns_record_declaration(type);
    if (const auto& instance = module_.records.at(type.index).instance) {
        return module_.templates.at(instance->declaration).source.get() == &ast_;
    }
    return type.index >= generic_scope_->first_record && type.index < generic_scope_->end_record;
}

bool BodyChecker::can_call_bound_method(RecordType type, const BoundMethod& method) const {
    if (!method.trait || !generic_scope_ || !types_) return false;
    for (const auto& parameter : function_.type_parameters) {
        if (!parameter.trait) continue;
        const auto trait = records_.traits.find(source_text(source_, *parameter.trait));
        if (trait == records_.traits.end() || trait->second != *method.trait) continue;
        const auto bound = types_->find(source_text(source_, parameter.name));
        if (bound != types_->end() && bound->second == GenericType{type}) return true;
    }
    return false;
}

void BodyChecker::check(FunctionId id) {
    scopes_.emplace_back();
    bool tracks_ownership = bind_parameters(module_.functions.at(id.index).parameters);
    pending_.reserve(function_.expressions.size());
    // A generic call can append a signature and move the function table.
    return_type_ = module_.functions.at(id.index).result_type;
    const auto& result = return_type_;
    const auto* scalar = std::get_if<ScalarType>(&result);
    const auto default_integer = scalar && *scalar != ScalarType::Bool ? *scalar : ScalarType::U16;
    auto statements = check_statements(function_.body.value(), result, default_integer);
    check_return(function_.body->tail.value(), result);

    auto& checked = module_.functions.at(id.index);
    checked.statements = std::move(statements);
    checked.mutable_local_count = mutable_local_count_;

    checked.expressions.reserve(pending_.size());
    for (std::size_t i = 0; i < pending_.size(); ++i) {
        auto& expr = pending_[i];
        const auto span = function_.expressions[i].span;
        if (expr.requires_immediate_use) throw Diagnostic{DiagnosticCode::ScopedSliceRequiresCall, span};
        const auto& type = expr.type.value();
        tracks_ownership = tracks_ownership || needs_ownership_check(type);
        checked.expressions.push_back({span, type, std::move(expr.node)});
    }
    if (tracks_ownership) check_ownership(function_, checked, module_);
}

const BodyChecker::Binding* BodyChecker::find_binding(std::string_view name) const {
    for (auto scope = scopes_.rbegin(); scope != scopes_.rend(); ++scope) {
        const auto binding = scope->find(name);
        if (binding != scope->end()) return &binding->second;
    }
    return nullptr;
}

bool BodyChecker::needs_ownership_check(const ValueType& type) const {
    return std::holds_alternative<RecordPtr>(type) || storage_shape(type, module_).owners != 0;
}

bool BodyChecker::bind_parameters(const std::vector<ValueType>& types) {
    bool tracks_ownership = false;
    // Parameter indices fit in 32 bits because Tree-sitter child counts use that width.
    for (std::uint32_t index = 0; index < function_.parameters.size(); ++index) {
        const auto name = function_.parameters[index].name;
        tracks_ownership = tracks_ownership || needs_ownership_check(types[index]);
        const Binding binding{ParameterRef{index}, types[index]};
        if (!scopes_.back().emplace(source_text(source_, name), binding).second) {
            throw Diagnostic{DiagnosticCode::DuplicateParameter, name};
        }
    }
    return tracks_ownership;
}

std::vector<CheckedStmt> BodyChecker::check_statements(const Block& block, const ValueType& result,
                                                       ScalarType default_integer) {
    std::vector<CheckedStmt> statements;
    statements.reserve(block.statements.size());
    for (const auto& stmt : block.statements) {
        std::visit(Overloaded{
            [&](const DeferredStmt& local) {
                const auto name = source_text(source_, local.name);
                const auto mode = local.writable ? Deferred::Mutable : Deferred::Immutable;
                if (!scopes_.back().emplace(name, Binding{mode, local_type(local.type, false)}).second) {
                    throw Diagnostic{DiagnosticCode::DuplicateLocal, local.name};
                }
            },
            [&](const LetStmt& local) {
                statements.push_back(check_let(local, check_initializer(local.value, default_integer)));
            },
            [&](const ExprStmt& expr) {
                const auto type = check_initializer(expr.value, default_integer);
                const bool propagate = std::holds_alternative<TryResult>(pending_.at(expr.value).node);
                constrain(expr.value, propagate ? ValueType{UnitType{}} : type);
                statements.push_back({expr.value});
            },
            [&](const ReturnGuard& guard) {
                check_through(guard.condition);
                const auto& type = pending_.at(guard.condition).type;
                const auto span = function_.expressions.at(guard.condition).span;
                auto pattern = guard.pattern;
                if (pattern) {
                    if (!type) throw Diagnostic{DiagnosticCode::ExpectedTaggedSubject, span};
                    const auto index = tag_index(*type, pattern->tag, true);
                    const auto fallback = guard_fallback(tagged_case_count(*type, module_.variants), index);
                    if (!fallback || tagged_payload(*type, module_.variants, *fallback)) {
                        throw Diagnostic{DiagnosticCode::PatternGuardNeedsEmptyFallback, pattern->tag};
                    }
                    pattern->case_index = index;
                } else if (type != ValueType{ScalarType::Bool}) {
                    throw Diagnostic{DiagnosticCode::ExpectedGuardCondition, span};
                }
                scopes_.emplace_back();
                if (pattern && pattern->binding) check_through(*pattern->binding);
                auto body = check_statements(guard.body, result, default_integer);
                check_return(*guard.body.tail, result);
                scopes_.pop_back();
                statements.push_back({CheckedGuard{guard.condition, *guard.body.tail, pattern, std::move(body)}});
            },
            [&](const LoopStmt& loop) { statements.push_back(check_loop(loop, result, default_integer)); },
        }, stmt.node);
    }
    return statements;
}

ValueType BodyChecker::check_initializer(ExprId id, ScalarType default_integer) {
    check_through(id);
    const auto& expr = pending_.at(id);
    return expr.type.value_or(default_numeric_type(expr.numeric_hint, default_integer));
}

void BodyChecker::constrain_local_value(ExprId value, const ValueType& type, bool accepts_bool_widening) {
    if (accepts_bool_widening && pending_.at(value).type == ValueType{ScalarType::Bool}) return;
    constrain(value, type);
}

ValueType BodyChecker::local_type(TypeSyntaxId annotation, bool allow_vector) const {
    const auto& syntax = ast_.type_syntax.at(annotation.index);
    if (std::holds_alternative<UnitType>(syntax.node)) return UnitType{};
    if (const auto scalar = named_scalar(ast_, annotation, types_)) return *scalar;
    if (!allow_vector) throw Diagnostic{DiagnosticCode::InvalidLocalAnnotation, syntax.span};
    if (const auto vec = applied_vec_type(ast_, annotation, types_)) return *vec;
    throw Diagnostic{DiagnosticCode::UnsupportedMutableLocalType, syntax.span};
}

CheckedStmt BodyChecker::check_let(const LetStmt& local, const ValueType& inferred) {
    const auto name = source_text(source_, local.name);
    const bool declares = local.writable || local.annotation;
    if (declares && scopes_.back().count(name)) throw Diagnostic{DiagnosticCode::DuplicateLocal, local.name};
    const auto* binding = declares ? nullptr : find_binding(name);
    if (const auto* bound = binding ? std::get_if<CheckedNode>(&binding->node) : nullptr) {
        const auto* target = std::get_if<MutableLocalRef>(bound);
        if (!target) throw Diagnostic{DiagnosticCode::ImmutableRebind, local.name};
        constrain_local_value(local.value, binding->type, binding->accepts_bool_widening);
        return {CheckedAssignment{*target, local.value, binding->type, false}};
    }

    // The first assignment defines a local in this path. Leaving a guard or
    // loop restores any still-uninitialized declaration in the outer scope.
    const auto type = binding ? binding->type : local.annotation ? local_type(*local.annotation, local.writable) : inferred;
    const bool writable = local.writable || (binding && std::get<Deferred>(binding->node) == Deferred::Mutable);
    if (!writable) {
        constrain(local.value, type);
        scopes_.back().insert_or_assign(name, Binding{LocalRef{local.value}, type, pending_.at(local.value).borrows_local});
        return {CheckedLet{local.value}};
    }
    if (!can_store_mutable_local(type)) throw Diagnostic{DiagnosticCode::UnsupportedMutableLocalType, local.name};
    const bool accepts_bool_widening = (local.annotation || binding) && type == ScalarType::USize;
    constrain_local_value(local.value, type, accepts_bool_widening);
    const MutableLocalRef target{mutable_local_count_++, local.value};
    scopes_.back().insert_or_assign(name, Binding{target, type, false, accepts_bool_widening});
    return {CheckedAssignment{target, local.value, type, true}};
}

CheckedStmt BodyChecker::check_loop(const LoopStmt& loop, const ValueType& result, ScalarType default_integer) {
    check_through(loop.condition);
    const auto& condition = pending_.at(loop.condition).type;
    if (!condition || *condition != ScalarType::Bool) {
        throw Diagnostic{DiagnosticCode::ExpectedLoopCondition, function_.expressions.at(loop.condition).span};
    }
    scopes_.emplace_back();
    auto body = check_statements(loop.body, result, default_integer);
    scopes_.pop_back();
    return {CheckedLoop{loop.condition, std::move(body)}};
}

Span BodyChecker::slice_origin(ExprId value) const {
    // Follow forwarded slice arguments down to the original view.
    if (const auto* call = std::get_if<CheckedCall>(&pending_.at(value).node)) {
        const auto [begin, count] = call->arguments;
        for (std::size_t i = 0; i < count; ++i) {
            const auto arg = function_.arguments.at(begin + i).value;
            const auto& input = pending_.at(arg);
            if (input.borrows_local && input.type == ValueType{ByteSliceType{}}) return slice_origin(arg);
        }
    }
    return function_.expressions.at(value).span;
}

void BodyChecker::check_return(ExprId value, const ValueType& result) {
    check_through(value);
    const auto type = pending_.at(value).type;
    const auto span = function_.expressions.at(value).span;
    if (type ? *type != result : !can_infer_from(result)) {
        if (std::holds_alternative<UnitType>(result)) throw Diagnostic{DiagnosticCode::ExpectedVoid, span};
        if (result == ValueType{OptionalType{UnitType{}}}) {
            const auto* optional = std::get_if<TaggedValue>(&pending_.at(value).node);
            if (optional && optional->family == TaggedFamily::Optional && optional->payload) {
                constrain(*optional->payload, UnitType{});
            }
        }
        throw Diagnostic{DiagnosticCode::ReturnTypeMismatch, span};
    }
    constrain(value, result);
    if (pending_.at(value).borrows_local) {
        throw Diagnostic{DiagnosticCode::SliceEscapesLocal, slice_origin(value)};
    }
}

}
