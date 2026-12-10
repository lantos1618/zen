#include "sema_body.hpp"
#include "sema_generics.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <unordered_set>
#include <utility>

namespace zen {
namespace {

using sema_detail::applied_vec_type;
using sema_detail::bind_type_parameters;
using sema_detail::check_signature;
using sema_detail::find_visible_record;
using sema_detail::is_owned_pointer;
using sema_detail::named_record;
using sema_detail::named_scalar;
using sema_detail::native_parameter;
using sema_detail::native_result;
using sema_detail::pointer_syntax;
using sema_detail::resolve_trait_type;
using sema_detail::type_argument;
using sema_detail::GenericFunctions;
using sema_detail::record_application;
using sema_detail::RecordNames;
using sema_detail::TypeBindings;
using sema_detail::TraitNames;

constexpr std::string_view posix_host_name = "Posix";
constexpr std::string_view browser_host_name = "Browser";

struct ModuleNames {
    sema_detail::FunctionNames sibling_functions;
    sema_detail::FunctionNames functions;
    RecordNames records;
    TraitNames traits;
    sema_detail::GenericFunctionNames generics;
};

bool is_builtin_type_name(std::string_view name) {
    return find_scalar(name) || find_builtin(BuiltinKind::Type, name);
}

std::string_view zen_name_from_c_symbol(std::string_view symbol) {
    if (symbol.substr(0, c_symbol_prefix.size()) != c_symbol_prefix) return {};
    return symbol.substr(c_symbol_prefix.size());
}

using BindingsByHost = std::array<const ForeignBinding*, static_cast<std::size_t>(HostTarget::Count)>;

HostTarget binding_host(const Ast& ast, Span span) {
    const auto name = source_text(ast.source, span);
    if (name == posix_host_name) return HostTarget::Posix;
    if (name == browser_host_name) return HostTarget::Browser;
    throw Diagnostic{DiagnosticCode::UnknownForeignHost, span};
}

auto collect_ffi_bindings(const Ast& ast) {
    std::unordered_map<std::string_view, BindingsByHost> bindings;
    for (const auto& native : ast.natives) {
        if (!bindings.try_emplace(source_text(ast.source, native.name), BindingsByHost{}).second) {
            throw Diagnostic{DiagnosticCode::DuplicateNativeBinding, native.name};
        }
    }
    for (const auto& binding : ast.foreign_bindings) {
        const auto name = source_text(ast.source, binding.function);
        const auto declaration = bindings.find(name);
        if (declaration == bindings.end()) throw Diagnostic{DiagnosticCode::UnknownForeignDeclaration, binding.function};
        const auto target = static_cast<std::size_t>(binding_host(ast, binding.host));
        auto& slot = declaration->second[target];
        if (slot) {
            throw Diagnostic{DiagnosticCode::DuplicateForeignHostBinding, binding.host};
        }
        slot = &binding;
    }
    return bindings;
}

std::string_view native_symbol(const Ast& ast, Span span) {
    const auto literal = source_text(ast.source, span);
    const auto symbol = literal.substr(1, literal.size() - 2);
    if (!is_ascii_identifier(symbol)) throw Diagnostic{DiagnosticCode::InvalidNativeSymbol, span};
    return symbol;
}

std::string native_header(const Ast& ast, Span span) {
    constexpr std::string_view path_chars =
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-";
    const auto literal = source_text(ast.source, span);
    const auto path = literal.substr(1, literal.size() - 2);
    if (path.empty() || path.find_first_not_of(path_chars) != std::string_view::npos) {
        throw Diagnostic{DiagnosticCode::InvalidNativeHeader, span};
    }
    return std::string(path);
}

struct RecordLayoutSource {
    const Ast& ast;
    const RecordDecl* declaration;
    const RecordNames* scope;
    TypeBindings types;
    Span application;
};

std::string specialization_name(const CheckedModule& module, std::string_view name,
                                const std::vector<GenericType>& arguments) {
    std::string symbol = "generic_" + std::to_string(name.size()) + '_' + std::string(name);
    for (const auto& argument : arguments) {
        const auto* scalar = std::get_if<ScalarType>(&argument);
        const std::string_view part = scalar ? scalar_primitive(*scalar).name
            : std::string_view(module.records.at(std::get<RecordType>(argument).index).name);
        symbol += (scalar ? "_s" : "_r") + std::to_string(part.size()) + '_';
        symbol += part;
    }
    return symbol;
}

std::vector<RecordLayoutSource> declare_records(const std::shared_ptr<const Ast>& source, CheckedModule& module,
                                                RecordNames& visible_records,
                                                const sema_detail::FunctionNames& visible_functions,
                                                const sema_detail::GenericFunctionNames& imported_generics) {
    const auto& ast = *source;
    const auto first_local = module.first_local_record;
    std::vector<RecordLayoutSource> sources;
    sources.reserve(ast.records.size());
    module.records.reserve(first_local + ast.records.size());
    for (const auto& record : ast.records) {
        const auto name = source_text(ast.source, record.name);
        if (is_builtin_type_name(name) || module.find_record(name) || module.find_trait(name) || module.find_variant(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateRecord, record.name};
        }
        if (visible_functions.count(name) || visible_records.constant_groups.count(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateImportedName, record.name};
        }
        visible_records.named.emplace(name, RecordType{static_cast<std::uint32_t>(module.records.size())});
        module.records.push_back({std::string(name), record.exported, {}, {}, false, {}});
        sources.push_back({ast, &record, nullptr, {}, record.name});
    }

    for (const auto& record : ast.generic_records) {
        const auto name = source_text(ast.source, record.name);
        if (is_builtin_type_name(name) || module.find_trait(name) || visible_functions.count(name) ||
            visible_records.constant_groups.count(name) ||
            !visible_records.templates.emplace(name, module.templates.size()).second) {
            throw Diagnostic{DiagnosticCode::DuplicateRecord, record.name};
        }
        if (record.exported && std::any_of(module.templates.begin(), module.templates.end(),
                [&](const GenericRecordDefinition& other) {
                    return other.declaration->exported &&
                        source_text(other.source->source, other.declaration->name) == name;
                })) {
            throw Diagnostic{DiagnosticCode::DuplicateRecord, record.name};
        }
        module.templates.push_back({source, &record, {}});
        std::unordered_set<std::string_view> parameters;
        for (const auto& parameter : record.type_parameters) {
            if (!parameters.insert(source_text(ast.source, parameter.name)).second) {
                throw Diagnostic{DiagnosticCode::DuplicateTypeParameter, parameter.name};
            }
        }
    }

    const auto declare_instance = [&](std::size_t template_index, std::string_view name,
                                      std::vector<GenericType> arguments, Span application) {
        const auto& generic = module.templates.at(template_index);
        const auto& declaration = *generic.declaration;
        if (arguments.size() != declaration.type_parameters.size()) {
            throw Diagnostic{DiagnosticCode::GenericArgumentCountMismatch, application};
        }

        const auto visible = visible_records.templates.find(name);
        const bool in_scope = visible != visible_records.templates.end() && visible->second == template_index;
        sema_detail::RecordApplication key{name, arguments};
        if (in_scope) {
            const auto cached = visible_records.instances.find(key);
            if (cached != visible_records.instances.end()) return cached->second;
        }

        const RecordType id{static_cast<std::uint32_t>(module.records.size())};
        auto symbol = declaration.exported ? specialization_name(module, name, arguments)
                                           : std::string(name) + '_' + std::to_string(id.index);
        if (declaration.exported) {
            if (const auto existing = module.find_record(symbol)) {
                const auto& instance = module.records.at(existing->index).instance;
                if (!instance || instance->declaration != template_index || instance->arguments != arguments) {
                    throw Diagnostic{DiagnosticCode::DuplicateRecord, application};
                }
                if (in_scope) visible_records.instances.emplace(std::move(key), *existing);
                return *existing;
            }
        } else {
            while (module.find_record(symbol)) symbol += '_';
        }
        if (in_scope) visible_records.instances.emplace(std::move(key), id);
        auto bindings = bind_type_parameters(*generic.source, declaration.type_parameters, arguments);
        module.records.push_back({std::move(symbol), declaration.exported, {}, {}, false,
                                  GenericRecordInstance{template_index, std::move(arguments), application}});
        sources.push_back({*generic.source, &declaration, generic.scope.get(), std::move(bindings), application});
        return id;
    };

    const auto specialize = [&](Span application, const std::vector<TypeSyntaxId>& arguments) {
        const auto name = source_text(ast.source, application);
        const auto found = visible_records.templates.find(name);
        if (found == visible_records.templates.end()) return;
        const auto& parameters = module.templates.at(found->second).declaration->type_parameters;
        if (arguments.size() != parameters.size()) {
            throw Diagnostic{DiagnosticCode::GenericArgumentCountMismatch, application};
        }
        if (auto key = record_application(ast, name, arguments, visible_records)) {
            declare_instance(found->second, name, std::move(key->second), application);
        }
    };
    for (const auto& type : ast.type_syntax) {
        if (const auto* application = std::get_if<AppliedType>(&type.node)) {
            specialize(application->name, application->arguments);
        }
    }

    const auto specialize_import = [&](const GenericCall& call) {
        const auto name = source_text(ast.source, call.callee);
        const auto found = imported_generics.find(name);
        if (found == imported_generics.end()) return;
        const auto& generic = module.generic_functions.at(found->second);
        const auto& fn = *generic.declaration;
        if (fn.type_parameters.size() != call.generic_arguments.size()) return;
        const auto key = record_application(ast, name, call.generic_arguments, visible_records);
        if (!key) return;
        const auto& defining_ast = *generic.source;
        const auto& records = generic.scope->records;
        const auto bindings = bind_type_parameters(defining_ast, fn.type_parameters, key->second);

        const auto prepare = [&](const auto& self, TypeSyntaxId id) -> std::optional<GenericType> {
            const auto& type = defining_ast.type_syntax.at(id.index);
            const auto* applied = std::get_if<AppliedType>(&type.node);
            if (!applied) return generic_type(defining_ast, id, records, &bindings);
            const auto applied_name = source_text(defining_ast.source, applied->name);
            const auto record = records.templates.find(applied_name);
            std::vector<GenericType> arguments;
            for (const auto argument : applied->arguments) {
                if (const auto bound = self(self, argument)) arguments.push_back(*bound);
            }
            if (record == records.templates.end() || arguments.size() != applied->arguments.size()) {
                return std::nullopt;
            }
            return declare_instance(record->second, applied_name, std::move(arguments), call.callee);
        };
        prepare(prepare, *fn.return_annotation);
        for (const auto& parameter : fn.parameters) prepare(prepare, parameter.annotation);
    };
    for (const auto& function : ast.functions) {
        for (const auto& call : function.generic_calls) {
            specialize(call.callee, call.generic_arguments);
            specialize_import(call);
        }
    }
    for (std::size_t index = 0; index < module.templates.size(); ++index) {
        const auto& definition = module.templates[index];
        const auto& declaration = *definition.declaration;
        if (declaration.type_parameters.size() != 1 || !declaration.type_parameters.front().trait) continue;
        const auto name = source_text(definition.source->source, declaration.name);
        const auto trait = source_text(definition.source->source, *declaration.type_parameters.front().trait);
        const auto checked_trait = module.find_trait(trait);
        if (checked_trait) {
            for (std::uint32_t id = 0; id < first_local; ++id) {
                const auto& implementations = module.records[id].traits;
                if (std::find(implementations.begin(), implementations.end(), *checked_trait) != implementations.end()) {
                    declare_instance(index, name, {RecordType{id}}, {});
                }
            }
        }
        for (const auto& impl : ast.implementations) {
            if (!impl.trait || source_text(ast.source, *impl.trait) != trait) continue;
            if (const auto record = find_visible_record(visible_records, source_text(ast.source, impl.target))) {
                if (record->index >= first_local) declare_instance(index, name, {*record}, impl.target);
            }
        }
    }
    return sources;
}

void check_variants(const Ast& ast, CheckedModule& module, ModuleNames& names);

void check_aggregate_layouts(const std::shared_ptr<const Ast>& ast, CheckedModule& module, ModuleNames& names) {
    auto& visible_records = names.records;
    const auto first_local = module.first_local_record;
    const auto sources = declare_records(ast, module, visible_records, names.functions, names.generics);
    std::map<const RecordNames*, RecordNames> foreign_scopes;
    for (const auto& source : sources) {
        if (source.scope && !foreign_scopes.count(source.scope)) {
            foreign_scopes.emplace(source.scope, sema_detail::with_record_instances(*source.scope, module));
        }
    }
    check_variants(*ast, module, names);

    enum class State { Unseen, Visiting, Done };
    std::vector<State> records(first_local, State::Done);
    records.resize(module.records.size(), State::Unseen);
    std::vector<State> variants(module.first_local_variant, State::Done);
    variants.resize(module.variants.size(), State::Unseen);
    module.layout_order.reserve(module.records.size() + module.variants.size());
    const auto visit = [&](const auto& self, AggregateType aggregate, Span dependency) -> void {
        if (const auto* variant = std::get_if<VariantType>(&aggregate)) {
            auto& state = variants[variant->index];
            if (state == State::Done) return;
            if (state == State::Visiting) throw Diagnostic{DiagnosticCode::RecursiveRecordField, dependency};
            state = State::Visiting;
            auto& definition = module.variants[variant->index];
            const auto& source = ast->variants[variant->index - module.first_local_variant];
            for (std::size_t i = 0; i < definition.cases.size(); ++i) {
                const auto& payload = definition.cases[i].payload;
                if (!payload) continue;
                if (const auto* record = std::get_if<RecordType>(&*payload)) {
                    self(self, *record, source.cases[i].name);
                    definition.owns_storage |= module.records[record->index].owns_storage;
                }
            }
            state = State::Done;
            module.layout_order.push_back(*variant);
            return;
        }

        const auto type = std::get<RecordType>(aggregate);
        auto& state = records[type.index];
        if (state == State::Done) return;
        if (state == State::Visiting) throw Diagnostic{DiagnosticCode::RecursiveRecordField, dependency};
        state = State::Visiting;
        auto& definition = module.records[type.index];
        const auto& source = sources[type.index - first_local];
        const auto& record_ast = source.ast;
        const auto& scope = source.scope ? foreign_scopes.at(source.scope) : visible_records;
        const auto& fields = source.declaration->fields;
        const auto* bindings = &source.types;
        definition.fields.reserve(fields.size());
        const auto add_field = [&](const RecordFieldDecl& field, std::string_view name,
                                   const ValueType& type, bool owns) {
            if (owns && field.exported) {
                throw Diagnostic{DiagnosticCode::InvalidOwnedField, field.name};
            }
            definition.owns_storage |= owns;
            definition.fields.push_back({std::string(name), type, field.exported, field.writable});
        };
        const auto layout_field = [&](const RecordFieldDecl& field) {
            const auto name = source_text(record_ast.source, field.name);
            if (definition.find_field(name)) {
                throw Diagnostic{DiagnosticCode::DuplicateRecordField, field.name};
            }
            if (const auto scalar = named_scalar(record_ast, field.annotation, bindings)) {
                add_field(field, name, *scalar, false);
                return;
            }
            if (const auto vec = applied_vec_type(record_ast, field.annotation, bindings)) {
                add_field(field, name, *vec, false);
                return;
            }
            const auto slice_element = type_argument(record_ast, field.annotation, Builtin::SliceType);
            if (slice_element && named_scalar(record_ast, *slice_element, bindings) == ScalarType::U8) {
                add_field(field, name, ByteSliceType{}, false);
                return;
            }
            const auto optional = type_argument(record_ast, field.annotation, Builtin::ResType);
            const bool optional_owner = optional && is_owned_pointer(record_ast, *optional, bindings);
            if (optional_owner || is_owned_pointer(record_ast, field.annotation, bindings)) {
                const auto type = optional_owner ? ValueType{OptionalType{OwnedBytePtr{}}} : ValueType{OwnedBytePtr{}};
                add_field(field, name, type, true);
                return;
            }
            const auto& annotation = record_ast.type_syntax.at(field.annotation.index);
            if (const auto nested = named_record(record_ast, field.annotation, scope, bindings)) {
                self(self, *nested, annotation.span);
                add_field(field, name, *nested, module.records[nested->index].owns_storage);
                return;
            }
            if (std::holds_alternative<NamedType>(annotation.node)) {
                const auto variant = scope.variants.find(source_text(record_ast.source, annotation.span));
                if (variant != scope.variants.end()) {
                    const auto nested = variant->second;
                    self(self, nested, annotation.span);
                    add_field(field, name, nested, module.variants[nested.index].owns_storage);
                    return;
                }
            }
            throw Diagnostic{DiagnosticCode::UnsupportedRecordFieldType, annotation.span};
        };
        for (const auto& field : fields) {
            try {
                layout_field(field);
            } catch (Diagnostic& error) {
                if (&record_ast != ast.get()) error.span = source.application;
                throw;
            }
        }
        state = State::Done;
        module.layout_order.push_back(type);
    };
    for (std::uint32_t i = first_local; i < module.records.size(); ++i) {
        visit(visit, RecordType{i}, sources[i - first_local].application);
    }
    for (auto i = module.first_local_variant; i < module.variants.size(); ++i) {
        visit(visit, VariantType{static_cast<std::uint32_t>(i)}, ast->variants[i - module.first_local_variant].name);
    }
    if (module.first_local_template < module.templates.size()) {
        const auto scope = std::make_shared<const RecordNames>(visible_records);
        for (auto i = module.first_local_template; i < module.templates.size(); ++i) {
            module.templates[i].scope = scope;
        }
    }
}

void check_traits(const Ast& ast, CheckedModule& module, const RecordNames& records,
                  const sema_detail::FunctionNames& functions, const GenericFunctions& generics, TraitNames& traits) {
    for (const auto& declaration : ast.traits) {
        const auto name = source_text(ast.source, declaration.name);
        if (is_builtin_type_name(name) || module.find_trait(name) ||
            module.find_record(name) || records.templates.count(name) || module.find_variant(name) ||
            functions.count(name) || generics.find(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateTrait, declaration.name};
        }
        CheckedTrait trait{std::string(name), declaration.exported, {}};
        std::unordered_set<std::string_view> methods;
        for (const auto& method : declaration.methods) {
            const auto method_name = source_text(ast.source, method.name);
            if (!methods.insert(method_name).second) throw Diagnostic{DiagnosticCode::DuplicateTraitMethod, method.name};
            TraitMethod checked{std::string(method_name), {}, resolve_trait_type(ast, method.result, records)};
            std::unordered_set<std::string_view> parameters;
            for (const auto& param : method.parameters) {
                if (!parameters.insert(source_text(ast.source, param.name)).second) {
                    throw Diagnostic{DiagnosticCode::DuplicateParameter, param.name};
                }
                const auto receiver = pointer_syntax(ast, param.annotation);
                if (checked.parameters.empty() && receiver &&
                    std::holds_alternative<SelfType>(ast.type_syntax.at(receiver->target.index).node)) {
                    checked.parameters.push_back(SelfPtrType{receiver->writable});
                } else if (receiver && !receiver->writable) {
                    const auto target = named_record(ast, receiver->target, records);
                    if (!target) {
                        throw Diagnostic{DiagnosticCode::InvalidSharedReceiver, ast.type_syntax.at(receiver->target.index).span};
                    }
                    checked.parameters.push_back(ValueType{RecordPtr{*target, false}});
                } else {
                    checked.parameters.push_back(resolve_trait_type(ast, param.annotation, records));
                }
            }
            trait.methods.push_back(std::move(checked));
        }
        traits.emplace(name, module.traits.size());
        module.traits.push_back(std::move(trait));
    }
}

sema_detail::MethodNames check_implementations(const Ast& ast, CheckedModule& module,
                                               const RecordNames& records, const TraitNames& traits,
                                               const sema_detail::FunctionNames& functions) {
    sema_detail::MethodNames methods;
    for (const auto& impl : ast.implementations) {
        const auto owner = source_text(ast.source, impl.target);
        const auto receiver = find_visible_record(records, owner);
        if (!receiver) throw Diagnostic{DiagnosticCode::InvalidImplTarget, impl.target};
        auto& record = module.records[receiver->index];
        const bool local = receiver->index >= module.first_local_record;
        const CheckedTrait* contract = nullptr;
        std::optional<std::size_t> trait_index;
        if (impl.trait) {
            const auto trait = traits.find(source_text(ast.source, *impl.trait));
            if (trait == traits.end()) throw Diagnostic{DiagnosticCode::UnknownTrait, *impl.trait};
            trait_index = trait->second;
            contract = &module.traits.at(*trait_index);
        } else if (!local) {
            throw Diagnostic{DiagnosticCode::InvalidImplTarget, impl.target};
        }
        const auto first_method = record.methods.size();
        const auto matches_type = [&](const TraitType& expected, const ValueType& actual) {
            const auto* concrete = std::get_if<ValueType>(&expected);
            if (concrete) return *concrete == actual;
            if (const auto* ptr = std::get_if<SelfPtrType>(&expected)) {
                return actual == ValueType{RecordPtr{*receiver, ptr->writable}};
            }
            if (const auto* result = std::get_if<SelfResultType>(&expected)) {
                return actual == ValueType{ResultType{*receiver, result->error}};
            }
            return actual == ValueType{*receiver};
        };

        auto& members = methods[owner];
        for (const auto& binding : impl.methods) {
            const auto name = source_text(ast.source, binding.method);
            const auto* alias = std::get_if<Span>(&binding.target);
            const auto target_span = alias ? *alias : binding.method;
            const auto symbol = alias ? source_text(ast.source, *alias)
                                      : ast.functions.at(std::get<std::size_t>(binding.target)).symbol(ast.source);
            const auto function = functions.find(symbol);
            if (function == functions.end()) throw Diagnostic{DiagnosticCode::UnknownFunction, target_span};
            const auto& target = module.functions.at(function->second.index);
            if (contract) {
                const auto& requirements = contract->methods;
                const auto method = std::find_if(requirements.begin(), requirements.end(),
                    [&](const auto& entry) { return entry.name == name; });
                if (method == requirements.end()) throw Diagnostic{DiagnosticCode::UnexpectedTraitMethod, binding.method};
                if (!matches_type(method->result, target.result_type) ||
                    method->parameters.size() != target.parameters.size() ||
                    !std::equal(method->parameters.begin(), method->parameters.end(), target.parameters.begin(), matches_type)) {
                    throw Diagnostic{DiagnosticCode::TraitSignatureMismatch, target_span};
                }
            } else {
                const bool valid_receiver = !target.parameters.empty() &&
                    (target.parameters.front() == ValueType{*receiver} ||
                     target.parameters.front() == ValueType{RecordPtr{*receiver, false}} ||
                     target.parameters.front() == ValueType{RecordPtr{*receiver, true}});
                if (!valid_receiver) throw Diagnostic{DiagnosticCode::InvalidMethodReceiver, target_span};
            }
            if (!members.emplace(name, function->second).second) {
                throw Diagnostic{DiagnosticCode::DuplicateTraitMethod, binding.method};
            }
            if (local) {
                record.methods.push_back({std::string(name), function->second, record.exported && target.exported, trait_index});
            }
        }
        if (!contract) continue;
        if (impl.methods.size() != contract->methods.size()) {
            throw Diagnostic{DiagnosticCode::MissingTraitMethod, *impl.trait};
        }
        if (local) record.traits.push_back(*trait_index);
        const auto begin = record.methods.begin() + first_method;
        const bool public_impl = record.exported && contract->exported &&
            std::all_of(begin, record.methods.end(), [](const RecordMethod& method) { return method.exported; });
        for (auto method = begin; method != record.methods.end(); ++method) method->exported = public_impl;
    }
    return methods;
}

void check_record_bounds(const Ast& ast, const CheckedModule& module, const TraitNames& traits) {
    for (std::size_t index = module.first_local_template; index < module.templates.size(); ++index) {
        for (const auto& parameter : module.templates[index].declaration->type_parameters) {
            if (parameter.trait && !traits.count(source_text(ast.source, *parameter.trait))) {
                throw Diagnostic{DiagnosticCode::UnknownTrait, *parameter.trait};
            }
        }
    }
    for (std::size_t index = module.first_local_record; index < module.records.size(); ++index) {
        const auto& instance = module.records[index].instance;
        if (!instance) continue;
        const auto& definition = module.templates[instance->declaration];
        const auto& parameters = definition.declaration->type_parameters;
        for (std::size_t parameter = 0; parameter < parameters.size(); ++parameter) {
            const auto bound = parameters[parameter].trait;
            if (!bound) continue;
            const auto trait = module.find_trait(source_text(definition.source->source, *bound));
            const auto* record = std::get_if<RecordType>(&instance->arguments[parameter]);
            if (!trait || !record || !module.implements_trait(*record, *trait)) {
                throw Diagnostic{DiagnosticCode::UnsatisfiedTraitBound, instance->application};
            }
        }
    }
}

ModuleNames collect_imports(const Ast& ast, const CheckedModule& module, const std::vector<ModuleRange>& imports) {
    ModuleNames names;
    for (std::uint32_t i = 0; i < module.first_local_function; ++i) {
        const auto& function = module.functions[i];
        if (!function.is_specialization) names.sibling_functions.emplace(function.name, FunctionId{i});
    }

    std::unordered_set<std::string_view> selected_names;
    for (std::size_t i = 0; i < ast.imports.size(); ++i) {
        const auto& [begin, end] = imports.at(i);
        for (const auto selection : ast.imports[i].names) {
            const auto name = source_text(ast.source, selection);
            auto template_index = begin.templates;
            for (; template_index < end.templates; ++template_index) {
                const auto& generic = module.templates[template_index];
                if (generic.declaration->exported &&
                    source_text(generic.source->source, generic.declaration->name) == name) break;
            }
            if (template_index < end.templates) {
                if (names.records.constant_groups.count(name) ||
                    !names.records.templates.emplace(name, template_index).second) {
                    throw Diagnostic{DiagnosticCode::DuplicateImportedName, selection};
                }
                continue;
            }
            if (!selected_names.insert(name).second) {
                throw Diagnostic{DiagnosticCode::DuplicateImportedName, selection};
            }
            auto group_index = begin.constant_groups;
            for (; group_index < end.constant_groups; ++group_index) {
                const auto& group = module.constant_groups[group_index];
                if (group.exported && group.name == name) break;
            }
            if (group_index < end.constant_groups) {
                if (names.records.templates.count(name)) {
                    throw Diagnostic{DiagnosticCode::DuplicateImportedName, selection};
                }
                names.records.constant_groups.emplace(name, group_index);
                continue;
            }
            auto generic_index = begin.generic_functions;
            for (; generic_index < end.generic_functions; ++generic_index) {
                const auto& generic = module.generic_functions[generic_index];
                if (generic.declaration->exported &&
                    source_text(generic.source->source, generic.declaration->name) == name) break;
            }
            if (generic_index < end.generic_functions) {
                names.generics.emplace(name, generic_index);
                continue;
            }
            if (const auto record = module.find_record(name); record &&
                begin.records <= record->index && record->index < end.records && module.records[record->index].exported) {
                names.records.named.emplace(name, *record);
                continue;
            }
            if (const auto trait = module.find_trait(name); trait &&
                begin.traits <= *trait && *trait < end.traits && module.traits[*trait].exported) {
                names.traits.emplace(name, *trait);
                continue;
            }
            if (const auto variant = module.find_variant(name); variant &&
                begin.variants <= variant->index && variant->index < end.variants &&
                module.variants[variant->index].exported) {
                names.records.variants.emplace(name, *variant);
                continue;
            }
            const auto found = names.sibling_functions.find(name);
            if (found == names.sibling_functions.end() || found->second.index < begin.functions ||
                end.functions <= found->second.index || !module.functions[found->second.index].exported) {
                throw Diagnostic{DiagnosticCode::UnknownImportedName, selection};
            }
            names.functions.emplace(name, found->second);
        }
    }
    return names;
}

ConstantValue check_constant(const Ast& ast, const ConstantMember& member) {
    if (!member.integer_type) return StaticBytes{decode_string_literal(ast.source, member.literal)};

    const auto type = named_scalar(ast, *member.integer_type);
    if (!type || !is_integer(*type)) {
        throw Diagnostic{DiagnosticCode::ExpectedConstantIntegerType, ast.type_syntax.at(member.integer_type->index).span};
    }
    const auto literal = sema_detail::parse_integer(source_text(ast.source, member.literal), member.literal);
    if (!fits_integer_literal(*type, literal.value, false)) {
        throw Diagnostic{DiagnosticCode::IntegerOutOfRange, member.literal, *type};
    }
    return TypedIntegerConstant{*type, literal};
}

void check_constant_groups(const Ast& ast, CheckedModule& module, ModuleNames& names) {
    for (const auto& declaration : ast.constant_groups) {
        const auto name = source_text(ast.source, declaration.name);
        if (is_builtin_type_name(name) || names.records.contains(name) || names.functions.count(name) ||
            names.traits.count(name) || names.generics.count(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateConstantGroup, declaration.name};
        }
        CheckedConstantGroup group{std::string(name), declaration.exported, {}};
        for (const auto& member : declaration.members) {
            group.members.emplace_back(source_text(ast.source, member.name), check_constant(ast, member));
        }
        names.records.constant_groups.emplace(name, module.constant_groups.size());
        module.constant_groups.push_back(std::move(group));
    }
}

void check_variants(const Ast& ast, CheckedModule& module, ModuleNames& names) {
    module.variants.reserve(module.variants.size() + ast.variants.size());
    for (const auto& variant : ast.variants) {
        const auto name = source_text(ast.source, variant.name);
        if (is_builtin_type_name(name) || names.records.contains(name) || names.traits.count(name) ||
            module.find_variant(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateVariantType, variant.name};
        }
        if (names.functions.count(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateImportedName, variant.name};
        }
        if (variant.cases.size() < 2) {
            throw Diagnostic{DiagnosticCode::ExpectedVariantCases, variant.name};
        }
        VariantDefinition definition{std::string(name), {}, variant.exported};
        std::unordered_set<std::string_view> tags;
        for (const auto& item : variant.cases) {
            const auto tag = source_text(ast.source, item.name);
            if (!tags.insert(tag).second) throw Diagnostic{DiagnosticCode::DuplicateVariantTag, item.name};
            std::optional<ValueType> payload;
            if (item.payload) {
                const auto scalar = named_scalar(ast, *item.payload);
                const auto record = named_record(ast, *item.payload, names.records);
                if (scalar) payload = *scalar;
                else if (record) payload = *record;
                else throw Diagnostic{DiagnosticCode::UnsupportedVariantPayload,
                                      ast.type_syntax.at(item.payload->index).span};
            }
            definition.cases.push_back({std::string(tag), payload});
        }
        names.records.variants.emplace(name, VariantType{static_cast<std::uint32_t>(module.variants.size())});
        module.variants.push_back(std::move(definition));
    }
}

std::vector<const Function*> collect_function_signatures(const Ast& ast, CheckedModule& module,
                                                         ModuleNames& names, GenericFunctions& generics) {
    std::vector<const Function*> concrete_functions;
    concrete_functions.reserve(ast.functions.size());
    for (const auto& fn : ast.functions) {
        const auto name = fn.symbol(ast.source);
        if (names.records.constant_groups.count(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateConstantGroup, fn.name};
        }
        if (names.records.contains(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateRecord, fn.name};
        }
        if (names.traits.count(name)) throw Diagnostic{DiagnosticCode::DuplicateTrait, fn.name};
        if (module.find_variant(name)) throw Diagnostic{DiagnosticCode::DuplicateVariantType, fn.name};
        if (names.sibling_functions.count(name) || names.functions.count(name) || generics.find(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateFunction, fn.name};
        }
        if (!fn.return_annotation) {
            throw Diagnostic{DiagnosticCode::MissingReturnAnnotation, fn.name};
        }
        if (fn.body && !fn.body->tail) {
            throw Diagnostic{DiagnosticCode::MissingTailExpression, fn.body->span};
        }
        if (!fn.type_parameters.empty()) {
            generics.declare(name, fn);
            continue;
        }
        names.functions.emplace(name, FunctionId{static_cast<std::uint32_t>(module.functions.size())});
        concrete_functions.push_back(&fn);
        module.functions.push_back(check_signature(ast, fn, names.records));
    }
    return concrete_functions;
}

std::uint32_t check_native_bindings(const Ast& ast, CheckedModule& module, HostTarget host,
                                     const ModuleNames& names, const GenericFunctions& generics,
                                     const std::vector<const Function*>& concrete_functions) {
    // Keep sibling NativeFunctionIds stable while resolving only this file's binding names.
    const auto first_native = static_cast<std::uint32_t>(module.natives.size());
    for (const auto& native : module.natives) {
        const auto function = names.functions.find(zen_name_from_c_symbol(native.symbol));
        if (function != names.functions.end() && function->second.index >= module.first_local_function) {
            throw Diagnostic{DiagnosticCode::ConflictingNativeSymbol,
                              concrete_functions[function->second.index - module.first_local_function]->name};
        }
    }
    module.natives.reserve(first_native + ast.natives.size());
    const auto bindings = collect_ffi_bindings(ast);
    const auto host_index = static_cast<std::size_t>(host);
    for (const auto& native : ast.natives) {
        const auto name = source_text(ast.source, native.name);
        if (is_builtin_type_name(name) || names.records.contains(name) || names.traits.count(name) ||
            module.find_variant(name) || names.functions.count(name) || generics.find(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateNativeBinding, native.name};
        }
        const auto* selected = bindings.at(name).at(host_index);
        if (!selected) throw Diagnostic{DiagnosticCode::MissingForeignHostBinding, native.name};
        const auto* binding = std::get_if<CImport>(&selected->adapter);
        if (!binding) throw Diagnostic{DiagnosticCode::UnsupportedForeignAdapter, selected->function};
        const auto symbol = native_symbol(ast, binding->symbol);
        const auto function_name = zen_name_from_c_symbol(symbol);
        if (names.functions.count(function_name) || names.sibling_functions.count(function_name)) {
            throw Diagnostic{DiagnosticCode::ConflictingNativeSymbol, binding->symbol};
        }
        NativeFunction function{std::string(name), native_header(ast, binding->header),
                                std::string(symbol), {}, native_result(ast, native.result)};
        function.parameters.reserve(native.parameters.size());
        std::unordered_set<std::string_view> parameters;
        for (const auto& parameter : native.parameters) {
            if (!parameters.insert(source_text(ast.source, parameter.name)).second) {
                throw Diagnostic{DiagnosticCode::DuplicateParameter, parameter.name};
            }
            function.parameters.push_back(native_parameter(ast, parameter.annotation));
        }
        if (std::holds_alternative<ByteSliceType>(function.result_type)) {
            const auto borrowed = std::count_if(function.parameters.begin(), function.parameters.end(),
                [](const auto& type) { return std::holds_alternative<NativeReadPointer>(type); });
            const auto scalars = std::count_if(function.parameters.begin(), function.parameters.end(),
                [](const auto& type) { return native_scalar_type(type).has_value(); });
            if (borrowed != 1 || borrowed + scalars != static_cast<std::ptrdiff_t>(function.parameters.size())) {
                throw Diagnostic{DiagnosticCode::InvalidNativeSliceSignature, binding->symbol};
            }
        }
        module.natives.push_back(std::move(function));
    }
    return first_native;
}

void check_function_bodies(const Ast& ast, CheckedModule& module, const ModuleNames& names,
                           const sema_detail::MethodNames& methods, std::uint32_t first_native,
                           GenericFunctions& generics, const std::vector<const Function*>& concrete_functions) {
    for (std::uint32_t i = 0; i < concrete_functions.size(); ++i) {
        const auto& fn = *concrete_functions[i];
        if (!fn.body) continue;
        const FunctionId id{module.first_local_function + i};
        sema_detail::BodyChecker body(ast, fn, names.functions, names.records, module, methods, first_native, generics);
        body.check(id);
        sema_detail::check_ownership(fn, module.functions[id.index], module);
    }
    generics.check_instances(names.functions, methods, first_native);
}

}  // namespace

std::optional<std::uint32_t> RecordDefinition::find_field(std::string_view name) const {
    for (std::uint32_t i = 0; i < fields.size(); ++i) {
        if (fields[i].name == name) return i;
    }
    return std::nullopt;
}

std::optional<RecordType> CheckedModule::find_record(std::string_view name) const {
    for (std::uint32_t i = 0; i < records.size(); ++i) {
        if (records[i].name == name) return RecordType{i};
    }
    return std::nullopt;
}

std::optional<VariantType> CheckedModule::find_variant(std::string_view name) const {
    for (std::uint32_t i = 0; i < variants.size(); ++i) {
        if (variants[i].name == name) return VariantType{i};
    }
    return std::nullopt;
}

std::optional<std::size_t> CheckedModule::find_trait(std::string_view name) const {
    for (std::size_t i = 0; i < traits.size(); ++i) {
        if (traits[i].name == name) return i;
    }
    return std::nullopt;
}

bool CheckedModule::implements_trait(RecordType record, std::size_t trait) const {
    const auto& implemented = records.at(record.index).traits;
    return std::find(implemented.begin(), implemented.end(), trait) != implemented.end();
}

std::optional<NativeFunctionId> CheckedModule::find_native(std::string_view name,
                                                            std::uint32_t first_native) const {
    for (std::uint32_t i = first_native; i < natives.size(); ++i) {
        if (natives[i].name == name) return NativeFunctionId{i};
    }
    return std::nullopt;
}

std::size_t tagged_case_count(const ValueType& type, const std::vector<VariantDefinition>& variants) {
    if (const auto* variant = std::get_if<VariantType>(&type)) return variants.at(variant->index).cases.size();
    return std::holds_alternative<OptionalType>(type) || std::holds_alternative<ResultType>(type) ? 2 : 0;
}

std::optional<ValueType> tagged_payload(const ValueType& type,
                                        const std::vector<VariantDefinition>& variants, std::uint32_t case_index) {
    if (const auto* variant = std::get_if<VariantType>(&type)) {
        return variants.at(variant->index).cases.at(case_index).payload;
    }
    if (const auto* result = std::get_if<ResultType>(&type)) {
        return aggregate_value_type(case_index == result_case_index(ResultCase::Ok) ? result->ok : result->error);
    }
    if (case_index == 0) {
        if (const auto* optional = std::get_if<OptionalType>(&type)) return optional_payload_type(*optional);
    }
    return std::nullopt;
}

bool can_infer_from(const ValueType& type) {
    return std::holds_alternative<ScalarType>(type) || std::holds_alternative<OptionalType>(type) ||
           std::holds_alternative<ResultType>(type);
}

std::variant<CheckedModule, Diagnostic> check(const std::shared_ptr<const Ast>& source, CheckedModule module, HostTarget host,
                                             const std::vector<ModuleRange>& imports) try {
    const auto& ast = *source;
    // Sibling functions stay first so their FunctionIds remain valid.
    module.first_local_function = static_cast<std::uint32_t>(module.functions.size());
    module.first_local_record = static_cast<std::uint32_t>(module.records.size());
    module.first_local_template = module.templates.size();
    module.first_local_variant = module.variants.size();
    module.imports = imports;
    module.functions.reserve(module.functions.size() + ast.functions.size());

    auto names = collect_imports(ast, module, imports);
    check_aggregate_layouts(source, module, names);
    check_constant_groups(ast, module, names);
    GenericFunctions generics(source, module, names.records, std::move(names.generics));

    const auto functions = collect_function_signatures(ast, module, names, generics);
    check_traits(ast, module, names.records, names.functions, generics, names.traits);
    const auto methods = check_implementations(ast, module, names.records, names.traits, names.functions);
    check_record_bounds(ast, module, names.traits);
    const auto first_native = check_native_bindings(ast, module, host, names, generics, functions);
    generics.capture_scope(names.functions, methods, names.traits);

    check_function_bodies(ast, module, names, methods, first_native, generics, functions);
    return module;
} catch (const Diagnostic& error) {
    return error;
}

}  // namespace zen
