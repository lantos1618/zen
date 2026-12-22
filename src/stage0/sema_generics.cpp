#include "sema_generics.hpp"

#include <unordered_set>

namespace zen::sema_detail {

static bool names_parameter(const Ast& ast, TypeSyntaxId id, const TypeParameter& parameter) {
    const auto& type = ast.type_syntax.at(id.index);
    return std::holds_alternative<NamedType>(type.node) &&
           source_text(ast.source, type.span) == source_text(ast.source, parameter.name);
}

static const AppliedType* record_pattern(const Ast& ast, TypeSyntaxId annotation) {
    if (const auto pointer = pointer_syntax(ast, annotation)) annotation = pointer->target;
    return std::get_if<AppliedType>(&ast.type_syntax.at(annotation.index).node);
}

static std::optional<std::size_t> receiver_template(const Ast& ast, const Function& fn, const RecordNames& records) {
    if (fn.parameters.empty()) return std::nullopt;
    const auto* pattern = record_pattern(ast, fn.parameters.front().annotation);
    if (!pattern || pattern->arguments.size() != fn.type_parameters.size()) return std::nullopt;
    const auto record = records.templates.find(source_text(ast.source, pattern->name));
    if (record == records.templates.end()) return std::nullopt;
    for (std::size_t i = 0; i < pattern->arguments.size(); ++i) {
        if (!names_parameter(ast, pattern->arguments[i], fn.type_parameters[i])) return std::nullopt;
    }
    return record->second;
}

void GenericFunctions::declare(std::string_view name, const Function& function) {
    std::unordered_set<std::string_view> parameters;
    for (const auto& parameter : function.type_parameters) {
        if (!parameters.insert(source_text(source_->source, parameter.name)).second) {
            throw Diagnostic{DiagnosticCode::DuplicateTypeParameter, parameter.name};
        }
    }
    const auto [entry, inserted] = declarations_.emplace(name, module_.generic_functions.size());
    if (!inserted) {
        const Diagnostic duplicate{DiagnosticCode::DuplicateFunction, function.name};
        if (entry->second && *entry->second < first_local_) throw duplicate;
        const auto local_receiver = [&](const Function& fn) {
            const auto receiver = receiver_template(*source_, fn, records_);
            if (!fn.interface_definition || !receiver || *receiver < module_.first_local_template ||
                module_.templates.at(*receiver).declaration->type_parameters.size() != fn.type_parameters.size()) {
                throw duplicate;
            }
            return *receiver;
        };
        const auto receiver = local_receiver(function);
        for (auto index = first_local_; index < module_.generic_functions.size(); ++index) {
            const auto& previous = *module_.generic_functions[index].declaration;
            if (previous.symbol(source_->source) == name && local_receiver(previous) == receiver) throw duplicate;
        }
        entry->second.reset();
    }
    module_.generic_functions.push_back({source_, &function, {}});
}

void GenericFunctions::capture_scope(const FunctionNames& functions, const MethodNames& methods) {
    if (first_local_ == module_.generic_functions.size()) return;
    const auto& traits = records_.traits;
    const auto scope = std::make_shared<const GenericFunctionScope>(GenericFunctionScope{
        declarations_, functions, methods, records_, module_.first_local_record, module_.records.size()});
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
        const auto bind = [&](GenericType type) {
            if (inferred && *inferred != type) throw Diagnostic{DiagnosticCode::ExpectedGenericArguments, use};
            inferred = type;
        };
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            if (!arguments[i]) continue;
            const auto annotation = function.parameters[i].annotation;
            const auto* record = std::get_if<RecordType>(&*arguments[i]);
            if (names_parameter(ast, annotation, parameter)) {
                if (record) bind(*record);
                else if (const auto* scalar = std::get_if<ScalarType>(&*arguments[i])) bind(*scalar);
                else throw Diagnostic{DiagnosticCode::ExpectedGenericArguments, use};
                continue;
            }
            if (const auto* pointer = std::get_if<RecordPtr>(&*arguments[i])) record = &pointer->record;
            if (!record) continue;
            const auto& instance = module_.records.at(record->index).instance;
            if (!instance) continue;
            const auto* pattern = record_pattern(ast, annotation);
            if (!pattern || pattern->arguments.size() != instance->arguments.size()) continue;
            const auto& templates = definition.scope->records.templates;
            const auto found = templates.find(source_text(ast.source, pattern->name));
            if (found == templates.end() || found->second != instance->declaration) continue;
            for (std::size_t j = 0; j < pattern->arguments.size(); ++j) {
                if (names_parameter(ast, pattern->arguments[j], parameter)) bind(instance->arguments[j]);
            }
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
        } catch (Diagnostic& error) {
            if (scope) error.span = instance.use;
            throw;
        }
    }
}

std::optional<std::size_t> GenericFunctions::find_method(std::string_view name, RecordType receiver,
                                                        const GenericFunctionScope* scope) const {
    const auto& instance = module_.records.at(receiver.index).instance;
    const auto matches_receiver = [&](std::size_t index) {
        const auto& definition = module_.generic_functions.at(index);
        const auto& fn = *definition.declaration;
        if (fn.parameters.empty()) return false;
        const auto& ast = *definition.source;
        if (instance) {
            return fn.type_parameters.size() == instance->arguments.size() &&
                   receiver_template(ast, fn, definition.scope->records) == instance->declaration;
        }
        const auto& owner = *definition.scope;
        if (receiver.index < owner.first_record || receiver.index >= owner.end_record) return false;
        auto self = fn.parameters.front().annotation;
        if (const auto pointer = pointer_syntax(ast, self)) self = pointer->target;
        for (const auto& parameter : fn.type_parameters) {
            if (names_parameter(ast, self, parameter)) return false;
        }
        return named_record(ast, self, owner.records) == receiver;
    };

    for (std::size_t index = 0; index < module_.generic_functions.size(); ++index) {
        const auto& candidate = module_.generic_functions[index];
        if (instance && candidate.source != module_.templates.at(instance->declaration).source) continue;
        const bool local = scope ? candidate.scope.get() == scope : candidate.source == source_;
        if ((local || candidate.declaration->exported) && candidate.declaration->interface_definition &&
            source_text(candidate.source->source, candidate.declaration->name) == name && matches_receiver(index)) {
            return index;
        }
    }
    const auto selected = find(name, scope);
    if (!selected || matches_receiver(*selected)) return selected;

    // Trait helpers need a visible name. Inference checks the bound at instantiation.
    const auto& definition = module_.generic_functions.at(*selected);
    const auto& fn = *definition.declaration;
    if (fn.parameters.empty()) return std::nullopt;
    for (const auto& parameter : fn.type_parameters) {
        if (parameter.trait && names_parameter(*definition.source, fn.parameters.front().annotation, parameter)) {
            return selected;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> GenericFunctions::find_method(std::string_view name, ScalarType receiver,
                                                        const GenericFunctionScope* scope) const {
    const auto selected = find(name, scope);
    if (!selected) return std::nullopt;
    const auto& definition = module_.generic_functions.at(*selected);
    const auto& fn = *definition.declaration;
    if (fn.parameters.empty()) return std::nullopt;
    for (const auto& parameter : fn.type_parameters) {
        if (parameter.trait && names_parameter(*definition.source, fn.parameters.front().annotation, parameter)) {
            const auto trait = definition.scope->records.traits.find(
                source_text(definition.source->source, *parameter.trait));
            if (trait != definition.scope->records.traits.end() && module_.implements_trait(receiver, trait->second)) {
                return selected;
            }
        }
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
        const auto* scalar = std::get_if<ScalarType>(&key.second[parameter]);
        if (!(record && module_.implements_trait(*record, trait)) &&
            !(scalar && module_.implements_trait(*scalar, trait))) {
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
