#include "sema_generics.hpp"

#include <unordered_set>

namespace zen::sema_detail {

void GenericFunctions::declare(std::string_view name, const Function& function) {
    std::unordered_set<std::string_view> parameters;
    for (const auto& parameter : function.type_parameters) {
        if (!parameters.insert(source_text(source_->source, parameter.name)).second) {
            throw Diagnostic{DiagnosticCode::DuplicateTypeParameter, parameter.name};
        }
    }
    declarations_.emplace(name, module_.generic_functions.size());
    module_.generic_functions.push_back({source_, &function, {}});
}

void GenericFunctions::capture_scope(const FunctionNames& functions, const MethodNames& methods,
                                     const TraitNames& traits) {
    if (first_local_ == module_.generic_functions.size()) return;
    const auto scope = std::make_shared<const GenericFunctionScope>(GenericFunctionScope{
        declarations_, functions, methods, records_, traits, module_.first_local_record, module_.records.size()});
    for (auto index = first_local_; index < module_.generic_functions.size(); ++index) {
        auto& definition = module_.generic_functions[index];
        definition.scope = scope;
        const auto& parameters = definition.declaration->type_parameters;
        for (std::size_t parameter = 0; parameter < parameters.size(); ++parameter) {
            const auto bound = parameters[parameter].trait;
            if (!bound) continue;
            const auto trait = traits.find(source_text(source_->source, *bound));
            if (trait == traits.end()) throw Diagnostic{DiagnosticCode::UnknownTrait, *bound};
            definition.trait_bounds.emplace_back(parameter, trait->second);
        }
    }
}

std::optional<std::size_t> GenericFunctions::find(std::string_view name, const GenericFunctionScope* scope) const {
    const auto& declarations = scope ? scope->generics : declarations_;
    const auto found = declarations.find(name);
    if (found == declarations.end()) return std::nullopt;
    return found->second;
}

FunctionId GenericFunctions::specialize(const Ast& caller, const RecordNames& records, const GenericCall& call,
                                        Span span, const TypeBindings* bindings, const GenericFunctionScope* scope) {
    const auto name = source_text(caller.source, call.callee);
    const auto declaration = find(name, scope);
    if (!declaration) throw Diagnostic{DiagnosticCode::UnknownFunction, call.callee};

    std::vector<GenericType> arguments;
    arguments.reserve(call.generic_arguments.size());
    for (const auto argument : call.generic_arguments) {
        const auto type = generic_type(caller, argument, records, bindings);
        if (!type) {
            throw Diagnostic{DiagnosticCode::UnsupportedGenericArgumentType, caller.type_syntax.at(argument.index).span};
        }
        arguments.push_back(*type);
    }
    return instantiate(*declaration, std::move(arguments), span);
}

FunctionId GenericFunctions::infer(std::size_t index, const std::vector<std::optional<ValueType>>& arguments,
                                   Span use) {
    const auto& definition = module_.generic_functions.at(index);
    const auto& function = *definition.declaration;
    if (arguments.size() != function.parameters.size()) {
        throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, use};
    }
    const auto& ast = *definition.source;
    std::vector<GenericType> types;
    for (const auto& parameter : function.type_parameters) {
        std::optional<GenericType> inferred;
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            const auto& annotation = ast.type_syntax.at(function.parameters[i].annotation.index);
            if (!arguments[i] || !std::holds_alternative<NamedType>(annotation.node) ||
                source_text(ast.source, annotation.span) != source_text(ast.source, parameter.name)) continue;
            std::optional<GenericType> actual;
            if (const auto* scalar = std::get_if<ScalarType>(&*arguments[i])) actual = *scalar;
            if (const auto* record = std::get_if<RecordType>(&*arguments[i])) actual = *record;
            if (!actual || (inferred && *inferred != *actual)) {
                throw Diagnostic{DiagnosticCode::ExpectedGenericArguments, use};
            }
            inferred = actual;
        }
        if (!inferred) throw Diagnostic{DiagnosticCode::ExpectedGenericArguments, use};
        types.push_back(*inferred);
    }
    return instantiate(index, std::move(types), use);
}

void GenericFunctions::check_instances(const FunctionNames& functions, const MethodNames& methods,
                                       std::uint32_t first_native) {
    for (std::size_t i = 0; i < instances_.size(); ++i) {
        const auto& instance = instances_[i];
        const auto* scope = instance.foreign_scope;
        const auto& visible_functions = scope ? scope->functions : functions;
        const auto& visible_records = scope ? *instance.foreign_records : records_;
        const auto& visible_methods = scope ? scope->methods : methods;
        const auto visible_native = scope ? static_cast<std::uint32_t>(module_.natives.size()) : first_native;
        try {
            BodyChecker body(instance.source, *instance.declaration, visible_functions, visible_records,
                             module_, visible_methods, visible_native, *this, &instance.types, scope);
            body.check(instance.function);
            check_ownership(*instance.declaration, module_.functions[instance.function.index], module_);
        } catch (Diagnostic& error) {
            if (scope) error.span = instance.use;
            throw;
        }
    }
}

std::optional<FunctionId> GenericFunctions::specialize_method(std::string_view name, RecordType receiver,
                                                               Span use, const GenericFunctionScope* scope) {
    const auto& instance = module_.records.at(receiver.index).instance;
    if (!instance) return std::nullopt;
    const auto matches_receiver = [&](std::size_t index) {
        const auto& definition = module_.generic_functions.at(index);
        const auto& fn = *definition.declaration;
        if (fn.parameters.empty() || fn.type_parameters.size() != instance->arguments.size()) return false;

        const auto& ast = *definition.source;
        auto self = fn.parameters.front().annotation;
        if (const auto pointer = pointer_syntax(ast, self)) self = pointer->target;
        const auto* pattern = std::get_if<AppliedType>(&ast.type_syntax.at(self.index).node);
        if (!pattern || pattern->arguments.size() != fn.type_parameters.size()) return false;
        const auto& types = definition.scope->records.templates;
        const auto record = types.find(source_text(ast.source, pattern->name));
        if (record == types.end() || record->second != instance->declaration) return false;
        for (std::size_t i = 0; i < pattern->arguments.size(); ++i) {
            const auto& argument = ast.type_syntax.at(pattern->arguments[i].index);
            if (!std::holds_alternative<NamedType>(argument.node) ||
                source_text(ast.source, argument.span) != source_text(ast.source, fn.type_parameters[i].name)) {
                return false;
            }
        }
        return true;
    };

    const auto& owner = module_.templates.at(instance->declaration).source;
    for (std::size_t index = 0; index < module_.generic_functions.size(); ++index) {
        const auto& candidate = module_.generic_functions[index];
        if (candidate.source == owner && candidate.declaration->exported && candidate.declaration->interface_definition &&
            source_text(owner->source, candidate.declaration->name) == name && matches_receiver(index)) {
            return instantiate(index, instance->arguments, use);
        }
    }
    if (const auto selected = find(name, scope); selected && matches_receiver(*selected)) {
        return instantiate(*selected, instance->arguments, use);
    }
    return std::nullopt;
}

FunctionId GenericFunctions::instantiate(std::size_t index, std::vector<GenericType> arguments, Span use) {
    const auto& definition = module_.generic_functions.at(index);
    const auto& fn = *definition.declaration;
    if (fn.type_parameters.size() != arguments.size()) {
        throw Diagnostic{DiagnosticCode::GenericArgumentCountMismatch, use};
    }
    auto key = std::make_pair(index, std::move(arguments));
    if (const auto existing = cache_.find(key); existing != cache_.end()) return existing->second;
    for (const auto& [parameter, trait] : definition.trait_bounds) {
        const auto* record = std::get_if<RecordType>(&key.second[parameter]);
        if (!record || !module_.implements_trait(*record, trait)) {
            throw Diagnostic{DiagnosticCode::UnsatisfiedTraitBound, use};
        }
    }

    const auto& source = *definition.source;
    auto bindings = bind_type_parameters(source, fn.type_parameters, key.second);
    const auto* foreign = &source == source_.get() ? nullptr : definition.scope.get();
    std::optional<RecordNames> foreign_records;
    if (foreign) {
        foreign_records = with_record_instances(foreign->records, module_);
    }

    const FunctionId id{static_cast<std::uint32_t>(module_.functions.size())};
    auto checked = [&] {
        try {
            return check_signature(source, fn, foreign ? *foreign_records : records_, &bindings);
        } catch (Diagnostic& error) {
            if (foreign) error.span = use;
            throw;
        }
    }();
    checked.exported = false;
    checked.is_specialization = true;
    module_.functions.push_back(std::move(checked));
    cache_.emplace(std::move(key), id);
    instances_.push_back({source, &fn, std::move(bindings), id, foreign, std::move(foreign_records), use});
    return id;
}

}  // namespace zen::sema_detail
