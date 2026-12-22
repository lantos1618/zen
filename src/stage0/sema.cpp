#include "sema_body.hpp"
#include "sema_generics.hpp"

#include <algorithm>
#include <map>
#include <type_traits>
#include <unordered_set>
#include <utility>

namespace zen {
namespace {

using sema_detail::bind_type_parameters;
using sema_detail::check_signature;
using sema_detail::find_visible_record;
using sema_detail::named_record;
using sema_detail::named_scalar;
using sema_detail::native_parameter;
using sema_detail::native_result;
using sema_detail::resolve_record_field_type;
using sema_detail::resolve_trait_type;
using sema_detail::storage_shape;
using sema_detail::GenericFunctions;
using sema_detail::record_application;
using sema_detail::RecordNames;
using sema_detail::TypeBindings;
using sema_detail::TraitNames;
using sema_detail::TraitPosition;

constexpr std::string_view header_path_characters =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./-";
constexpr char specialization_prefix[] = "generic_";
constexpr char native_suffix[] = "#ffi";
constexpr char scalar_argument_prefix[] = "_s";
constexpr char record_argument_prefix[] = "_r";

struct ModuleNames {
    sema_detail::FunctionNames sibling_functions;
    sema_detail::FunctionNames functions;
    RecordNames records;
    sema_detail::GenericFunctionNames generics;
};

bool is_builtin_type_name(std::string_view name) {
    return find_scalar(name) || find_builtin(BuiltinKind::Type, name);
}

std::string_view zen_name_from_c_symbol(std::string_view symbol) {
    if (symbol.substr(0, c_symbol_prefix.size()) != c_symbol_prefix) return {};
    return symbol.substr(c_symbol_prefix.size());
}

std::string_view native_symbol(const Ast& ast, Span span) {
    const auto literal = source_text(ast.source, span);
    const auto symbol = literal.substr(1, literal.size() - 2);
    if (!is_ascii_identifier(symbol)) throw Diagnostic{DiagnosticCode::InvalidNativeSymbol, span};
    return symbol;
}

std::string native_header(const Ast& ast, Span span) {
    const auto literal = source_text(ast.source, span);
    const auto path = literal.substr(1, literal.size() - 2);
    if (path.empty() || path.find_first_not_of(header_path_characters) != std::string_view::npos) {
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
    std::string symbol = specialization_prefix + std::to_string(name.size()) + '_' + std::string(name);
    for (const auto& argument : arguments) {
        const auto* scalar = std::get_if<ScalarType>(&argument);
        const std::string_view part = scalar ? scalar_primitive(*scalar).name
            : std::string_view(module.records.at(std::get<RecordType>(argument).index).name);
        symbol += (scalar ? scalar_argument_prefix : record_argument_prefix) + std::to_string(part.size()) + '_';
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
        if (visible_functions.count(name) || visible_records.constants.count(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateImportedName, record.name};
        }
        visible_records.named.emplace(name, RecordType{static_cast<std::uint32_t>(module.records.size())});
        module.records.push_back({std::string(name), record.exported, {}, {}, {}, {}});
        sources.push_back({ast, &record, nullptr, {}, record.name});
    }

    for (const auto& record : ast.generic_records) {
        const auto name = source_text(ast.source, record.name);
        if (is_builtin_type_name(name) || module.find_trait(name) || visible_functions.count(name) ||
            visible_records.constants.count(name) ||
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
        for (const auto& field : record.fields) (void)sema_detail::owned_integer_type(ast, field);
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
        module.records.push_back({std::move(symbol), declaration.exported, {}, {}, {},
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
        if (found == imported_generics.end() || !found->second) return;
        const auto& generic = module.generic_functions.at(*found->second);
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
        for (const auto id : function.generic_calls) {
            const auto& call = std::get<GenericCall>(function.expressions.at(id).node);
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
        const auto* variant = std::get_if<VariantType>(&aggregate);
        auto& state = variant ? variants[variant->index] : records[std::get<RecordType>(aggregate).index];
        if (state == State::Done) return;
        if (state == State::Visiting) throw Diagnostic{DiagnosticCode::RecursiveRecordField, dependency};
        state = State::Visiting;
        if (variant) {
            auto& definition = module.variants[variant->index];
            const auto& source = ast->variants[variant->index - module.first_local_variant];
            for (std::size_t i = 0; i < definition.cases.size(); ++i) {
                const auto& payload = definition.cases[i].payload;
                if (!payload) continue;
                if (const auto* record = std::get_if<RecordType>(&*payload)) {
                    self(self, *record, source.cases[i].name);
                }
                const auto storage = storage_shape(*payload, module);
                definition.storage.owners |= storage.owners != 0;
                definition.storage.borrows_bytes |= storage.borrows_bytes;
            }
        } else {
            const auto type = std::get<RecordType>(aggregate);
            auto& definition = module.records[type.index];
            const auto& source = sources[type.index - first_local];
            const auto& record_ast = source.ast;
            const auto& scope = source.scope ? foreign_scopes.at(source.scope) : visible_records;
            const auto& fields = source.declaration->fields;
            definition.fields.reserve(fields.size());
            for (const auto& field : fields) {
                try {
                    const auto name = source_text(record_ast.source, field.name);
                    if (definition.find_field(name)) throw Diagnostic{DiagnosticCode::DuplicateRecordField, field.name};
                    const auto owned = sema_detail::owned_integer_type(record_ast, field);
                    const auto field_type = owned ? ValueType{*owned}
                        : resolve_record_field_type(record_ast, field.annotation, scope, source.types);
                    const auto span = record_ast.type_syntax.at(field.annotation.index).span;
                    if (const auto* record = std::get_if<RecordType>(&field_type)) self(self, *record, span);
                    if (const auto* variant = std::get_if<VariantType>(&field_type)) self(self, *variant, span);
                    const auto storage = owned ? StorageShape{1, false} : storage_shape(field_type, module);
                    if (storage.owners && field.exported) throw Diagnostic{DiagnosticCode::InvalidOwnedField, field.name};
                    definition.checks_variant_tags |= needs_tag_validation(module.records, field_type);
                    definition.fields.push_back({std::string(name), field_type, field.exported, field.writable,
                                                 definition.storage.owners, owned.has_value()});
                    definition.storage.owners += storage.owners;
                    definition.storage.borrows_bytes |= storage.borrows_bytes;
                } catch (Diagnostic& error) {
                    if (&record_ast != ast.get()) error.span = source.application;
                    throw;
                }
            }
        }
        state = State::Done;
        module.layout_order.push_back(aggregate);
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

void check_traits(const Ast& ast, CheckedModule& module, RecordNames& records,
                  const sema_detail::FunctionNames& functions, const GenericFunctions& generics) {
    for (const auto& declaration : ast.traits) {
        const auto name = source_text(ast.source, declaration.name);
        if (is_builtin_type_name(name) || module.find_trait(name) ||
            module.find_record(name) || records.templates.count(name) || module.find_variant(name) ||
            records.constants.count(name) || functions.count(name) || generics.contains(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateTrait, declaration.name};
        }
        if (is_builtin_type_name(source_text(ast.source, declaration.receiver))) {
            throw Diagnostic{DiagnosticCode::InvalidTraitParameter, declaration.receiver};
        }
        CheckedTrait trait{std::string(name), declaration.exported, {}, {}};
        std::unordered_set<std::string_view> methods;
        for (const auto& method : declaration.methods) {
            const auto method_name = source_text(ast.source, method.name);
            if (!methods.insert(method_name).second) throw Diagnostic{DiagnosticCode::DuplicateTraitMethod, method.name};
            if (method.parameters.empty()) throw Diagnostic{DiagnosticCode::UnsupportedTraitType, method.name};
            TraitMethod checked{std::string(method_name), {},
                                resolve_trait_type(ast, method.result, records, TraitPosition::Result)};
            std::unordered_set<std::string_view> parameters;
            for (const auto& param : method.parameters) {
                if (!parameters.insert(source_text(ast.source, param.name)).second) {
                    throw Diagnostic{DiagnosticCode::DuplicateParameter, param.name};
                }
                const auto position = checked.parameters.empty() ? TraitPosition::Receiver : TraitPosition::Parameter;
                checked.parameters.push_back(resolve_trait_type(ast, param.annotation, records, position));
            }
            trait.methods.push_back(std::move(checked));
        }
        records.traits.emplace(name, module.traits.size());
        module.traits.push_back(std::move(trait));
    }
}

sema_detail::MethodNames check_implementations(const Ast& ast, CheckedModule& module,
                                               const RecordNames& records,
                                               const sema_detail::FunctionNames& functions) {
    sema_detail::MethodNames methods;
    for (const auto& impl : ast.implementations) {
        const auto owner = source_text(ast.source, impl.target);
        const auto receiver = find_visible_record(records, owner);
        const auto scalar = find_scalar(owner);
        if (!receiver && !scalar) throw Diagnostic{DiagnosticCode::InvalidImplTarget, impl.target};
        auto* record = receiver ? &module.records[receiver->index] : nullptr;
        const bool local = !receiver || receiver->index >= module.first_local_record;
        const CheckedTrait* contract = nullptr;
        std::optional<std::size_t> trait_index;
        if (impl.trait) {
            const auto trait = records.traits.find(source_text(ast.source, *impl.trait));
            if (trait == records.traits.end()) throw Diagnostic{DiagnosticCode::UnknownTrait, *impl.trait};
            trait_index = trait->second;
            contract = &module.traits.at(*trait_index);
        }
        // Built-in types have no owner module. Their implementation belongs to
        // the module declaring the trait, so hidden imports cannot add methods.
        const auto first_local_trait = module.traits.size() - ast.traits.size();
        if (scalar && (!contract || *trait_index < first_local_trait)) {
            throw Diagnostic{DiagnosticCode::PrimitiveImplRequiresLocalTrait, impl.target};
        }
        const auto first_method = record ? record->methods.size() : 0;
        std::optional<ScalarImplementation> scalar_impl;
        if (scalar) scalar_impl.emplace(ScalarImplementation{*scalar, {}, false});
        const auto matches_type = [&](const TraitType& expected, const ValueType& actual) {
            const auto* concrete = std::get_if<ValueType>(&expected);
            if (concrete) return *concrete == actual;
            if (const auto* ptr = std::get_if<ReceiverPtr>(&expected)) {
                return receiver && actual == ValueType{RecordPtr{*receiver, ptr->writable}};
            }
            if (std::holds_alternative<OptionalReceiver>(expected)) {
                return receiver ? actual == ValueType{OptionalType{*receiver}}
                                : actual == ValueType{OptionalType{*scalar}};
            }
            if (const auto* result = std::get_if<TraitResult>(&expected)) {
                if (!receiver) return false;
                const auto bind = [&](const TraitResult::Payload& payload) -> AggregateType {
                    if (const auto* type = std::get_if<AggregateType>(&payload)) return *type;
                    return *receiver;
                };
                const auto ok = result->ok ? std::optional{bind(*result->ok)} : std::nullopt;
                return actual == ValueType{ResultType{ok, bind(result->error)}};
            }
            return receiver ? actual == ValueType{*receiver} : actual == ValueType{*scalar};
        };

        auto& members = methods[owner];
        for (const auto& binding : impl.methods) {
            const auto name = source_text(ast.source, binding.method);
            const auto* alias = std::get_if<Span>(&binding.target);
            if (!local && !contract && alias) throw Diagnostic{DiagnosticCode::InvalidImplTarget, impl.target};
            const auto target_span = alias ? *alias : binding.method;
            const auto symbol = alias ? source_text(ast.source, *alias)
                                      : ast.functions.at(std::get<std::size_t>(binding.target)).symbol(ast.source);
            const auto function = functions.find(symbol);
            if (function == functions.end()) throw Diagnostic{DiagnosticCode::UnknownFunction, target_span};
            const auto& target = module.functions.at(function->second.index);
            if (!alias && !ast.interface_source && target.exported &&
                (!local || (record && !record->exported) || (contract && !contract->exported))) {
                throw Diagnostic{DiagnosticCode::HeaderMismatch, binding.method};
            }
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
                BoundMethod method{std::string(name), function->second, target.exported, trait_index};
                if (record) record->methods.push_back(std::move(method));
                else scalar_impl->methods.push_back(std::move(method));
            }
        }
        if (!contract) continue;
        if (impl.methods.size() != contract->methods.size()) {
            throw Diagnostic{DiagnosticCode::MissingTraitMethod, *impl.trait};
        }
        if (record) {
            if (local) record->traits.push_back(*trait_index);
            const auto begin = record->methods.begin() + first_method;
            const bool public_impl = record->exported && contract->exported &&
                std::all_of(begin, record->methods.end(), [](const BoundMethod& method) { return method.exported; });
            for (auto method = begin; method != record->methods.end(); ++method) method->exported = public_impl;
        } else {
            auto& implementations = module.traits.at(*trait_index).scalars;
            if (std::any_of(implementations.begin(), implementations.end(), [&](const ScalarImplementation& entry) {
                return entry.receiver == *scalar;
            })) throw Diagnostic{DiagnosticCode::DuplicateTraitMethod, impl.target};
            scalar_impl->exported = contract->exported && std::all_of(scalar_impl->methods.begin(), scalar_impl->methods.end(),
                [](const BoundMethod& method) { return method.exported; });
            for (auto& method : scalar_impl->methods) method.exported = scalar_impl->exported;
            implementations.push_back(std::move(*scalar_impl));
        }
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
            const auto* scalar = std::get_if<ScalarType>(&instance->arguments[parameter]);
            if (!trait || (!(record && module.implements_trait(*record, *trait)) &&
                           !(scalar && module.implements_trait(*scalar, *trait)))) {
                throw Diagnostic{DiagnosticCode::UnsatisfiedTraitBound, instance->application};
            }
        }
    }
}

template <typename Declaration>
std::optional<std::size_t> find_exported(const std::vector<Declaration>& declarations,
                                         std::size_t begin, std::size_t end, std::string_view name) {
    for (auto index = begin; index < end; ++index) {
        const auto& entry = declarations[index];
        if constexpr (std::is_same_v<Declaration, CheckedConstant>) {
            if (entry.exported && entry.name == name) return index;
        } else if (entry.declaration->exported && source_text(entry.source->source, entry.declaration->name) == name) {
            return index;
        }
    }
    return std::nullopt;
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
            if (const auto index = find_exported(module.templates, begin.templates, end.templates, name)) {
                if (names.records.constants.count(name) ||
                    !names.records.templates.emplace(name, *index).second) {
                    throw Diagnostic{DiagnosticCode::DuplicateImportedName, selection};
                }
                continue;
            }
            if (!selected_names.insert(name).second) {
                throw Diagnostic{DiagnosticCode::DuplicateImportedName, selection};
            }
            if (const auto index = find_exported(module.constants, begin.constants, end.constants, name)) {
                if (names.records.templates.count(name)) {
                    throw Diagnostic{DiagnosticCode::DuplicateImportedName, selection};
                }
                names.records.constants.emplace(name, *index);
                continue;
            }
            if (const auto index = find_exported(module.generic_functions, begin.generic_functions, end.generic_functions, name)) {
                if (!module.generic_functions[*index].scope->generics.at(name)) {
                    throw Diagnostic{DiagnosticCode::DuplicateImportedName, selection};
                }
                names.generics.emplace(name, *index);
                continue;
            }
            if (const auto record = module.find_record(name); record &&
                begin.records <= record->index && record->index < end.records && module.records[record->index].exported) {
                names.records.named.emplace(name, *record);
                continue;
            }
            if (const auto trait = module.find_trait(name); trait &&
                begin.traits <= *trait && *trait < end.traits && module.traits[*trait].exported) {
                names.records.traits.emplace(name, *trait);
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

ConstantValue check_constant_member(const Ast& ast, const ConstantMember& member) {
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

void check_constants(const Ast& ast, CheckedModule& module, ModuleNames& names) {
    for (const auto& declaration : ast.constants) {
        const auto name = source_text(ast.source, declaration.name);
        if (is_builtin_type_name(name) || names.records.contains(name) || names.functions.count(name) ||
            names.records.traits.count(name) || names.generics.count(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateConstant, declaration.name};
        }
        CheckedConstant constant{std::string(name), declaration.exported, {}};
        if (const auto* literal = std::get_if<Span>(&declaration.value)) {
            constant.value = StaticBytes{decode_string_literal(ast.source, *literal)};
        } else {
            auto& members = constant.value.emplace<CheckedConstantGroup>();
            for (const auto& member : std::get<ConstantGroup>(declaration.value)) {
                members.emplace_back(source_text(ast.source, member.name), check_constant_member(ast, member));
            }
        }
        names.records.constants.emplace(name, module.constants.size());
        module.constants.push_back(std::move(constant));
    }
}

void check_variants(const Ast& ast, CheckedModule& module, ModuleNames& names) {
    module.variants.reserve(module.variants.size() + ast.variants.size());
    for (const auto& variant : ast.variants) {
        const auto name = source_text(ast.source, variant.name);
        if (is_builtin_type_name(name) || names.records.contains(name) || names.records.traits.count(name) ||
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
        if (names.records.constants.count(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateConstant, fn.name};
        }
        if (names.records.contains(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateRecord, fn.name};
        }
        if (names.records.traits.count(name)) throw Diagnostic{DiagnosticCode::DuplicateTrait, fn.name};
        if (module.find_variant(name)) throw Diagnostic{DiagnosticCode::DuplicateVariantType, fn.name};
        if (names.sibling_functions.count(name) || names.functions.count(name) ||
            (fn.type_parameters.empty() && generics.contains(name))) {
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

NativeFunction native_function(const Ast& ast, const ModuleNames& names, std::string_view name,
                               CImport binding, ValueType result) {
    const auto symbol = native_symbol(ast, binding.symbol);
    const auto function_name = zen_name_from_c_symbol(symbol);
    if (names.functions.count(function_name) || names.sibling_functions.count(function_name)) {
        throw Diagnostic{DiagnosticCode::ConflictingNativeSymbol, binding.symbol};
    }
    auto header = binding.header ? native_header(ast, *binding.header) : std::string{};
    return {std::string(name), std::move(header), std::string(symbol), {}, result, binding.adapter};
}

bool valid_adapter(const NativeFunction& fn) {
    if (fn.adapter == CAdapter::Direct) return true;
    const auto& args = fn.parameters;
    const auto* result = std::get_if<ScalarType>(&fn.result_type);
    if (!result) return false;
    if (fn.adapter == CAdapter::Value || fn.adapter == CAdapter::Load)
        return args.empty() && *result == ScalarType::I32;
    const bool range = fn.adapter == CAdapter::ByteRange;
    if (args.size() != (range ? 4 : 3) || *result != ScalarType::USize) return false;
    const auto fd = native_scalar_type(args[0]);
    if ((fd != ScalarType::I32 && fd != ScalarType::USize) || native_scalar_type(args[2]) != ScalarType::USize)
        return false;
    if (!range) return native_scalar_type(args[1]) == ScalarType::USize;
    return std::holds_alternative<ByteSliceType>(args[1]) && native_scalar_type(args[3]) == ScalarType::USize;
}

bool scalar_result(const ValueType& result) {
    return std::holds_alternative<ScalarType>(result) || std::holds_alternative<UnitType>(result);
}

std::uint32_t check_native_bindings(const Ast& ast, CheckedModule& module,
                                    const ModuleNames& names, const GenericFunctions& generics) {
    // Keep sibling NativeFunctionIds stable while resolving only this file's binding names.
    const auto first_native = static_cast<std::uint32_t>(module.natives.size());
    module.natives.reserve(first_native + ast.natives.size());
    std::unordered_set<std::string_view> declared;
    for (const auto& native : ast.natives) {
        const auto name = source_text(ast.source, native.name);
        if (!declared.insert(name).second || is_builtin_type_name(name) || names.records.contains(name) ||
            names.records.traits.count(name) || names.records.constants.count(name) || module.find_variant(name) ||
            names.functions.count(name) || generics.contains(name)) {
            throw Diagnostic{DiagnosticCode::DuplicateNativeBinding, native.name};
        }
        auto function = native_function(ast, names, name, native.binding, native_result(ast, native.result));
        if (!native.binding.header && !scalar_result(function.result_type))
            throw Diagnostic{DiagnosticCode::UnsupportedForeignSignature, native.name};
        function.parameters.reserve(native.parameters.size());
        std::unordered_set<std::string_view> parameters;
        std::size_t borrowed = 0;
        const bool returns_slice = std::holds_alternative<ByteSliceType>(function.result_type);
        bool valid_slice = true;
        for (const auto& parameter : native.parameters) {
            if (!parameters.insert(source_text(ast.source, parameter.name)).second) {
                throw Diagnostic{DiagnosticCode::DuplicateParameter, parameter.name};
            }
            const auto type = native_parameter(ast, parameter.annotation);
            if (!native.binding.header && !native_scalar_type(type))
                throw Diagnostic{DiagnosticCode::UnsupportedForeignSignature, parameter.name};
            if (returns_slice) {
                if (std::holds_alternative<NativeReadPointer>(type)) ++borrowed;
                else valid_slice &= native_scalar_type(type).has_value();
            }
            function.parameters.push_back(type);
        }
        if (returns_slice && (!valid_slice || borrowed != 1)) {
            throw Diagnostic{DiagnosticCode::InvalidNativeSliceSignature, native.binding.symbol};
        }
        if (!valid_adapter(function))
            throw Diagnostic{DiagnosticCode::UnsupportedForeignSignature, native.name};
        module.natives.push_back(std::move(function));
    }
    return first_native;
}

// A .zh declaration exports a Zen entry point. Lower its scalar ABI bridge
// to an ordinary checked call, preserving the public symbol in both outputs.
void forward_native(const Ast& ast, const ModuleNames& names, CheckedModule& module,
                    const Function& declaration, CheckedFunction& function) {
    if (declaration.foreign->adapter != CAdapter::Direct)
        throw Diagnostic{DiagnosticCode::UnsupportedForeignAdapter, declaration.name};
    if (!scalar_result(function.result_type))
        throw Diagnostic{DiagnosticCode::UnsupportedForeignSignature, declaration.name};
    auto native = native_function(ast, names, function.name + native_suffix, *declaration.foreign, function.result_type);
    const auto count = static_cast<std::uint32_t>(function.parameters.size());
    std::unordered_set<std::string_view> parameters;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto name = declaration.parameters[i].name;
        if (!parameters.insert(source_text(ast.source, name)).second) {
            throw Diagnostic{DiagnosticCode::DuplicateParameter, name};
        }
        const auto* scalar = std::get_if<ScalarType>(&function.parameters[i]);
        if (!scalar) throw Diagnostic{DiagnosticCode::UnsupportedForeignSignature, name};
        native.parameters.emplace_back(NativeValueType{*scalar});
        function.expressions.push_back({name, *scalar, ParameterRef{i}});
        function.arguments.push_back(i);
    }
    const NativeFunctionId id{static_cast<std::uint32_t>(module.natives.size())};
    module.natives.push_back(std::move(native));
    function.expressions.push_back({declaration.name, function.result_type, CheckedCall{id, {0, count}, false}});
    function.tail = count;
}

void check_function_bodies(const Ast& ast, CheckedModule& module, const ModuleNames& names,
                           const sema_detail::MethodNames& methods, std::uint32_t first_native,
                           GenericFunctions& generics, const std::vector<const Function*>& concrete_functions) {
    for (std::uint32_t i = 0; i < concrete_functions.size(); ++i) {
        const auto& fn = *concrete_functions[i];
        const FunctionId id{module.first_local_function + i};
        if (fn.foreign) {
            forward_native(ast, names, module, fn, module.functions.at(id.index));
            continue;
        }
        if (!fn.body) continue;
        sema_detail::BodyChecker body(ast, fn, names.functions, names.records, module, methods, first_native, generics);
        body.check(id);
    }
    generics.check_instances(names.functions, methods, first_native);
}

template<class Item, class Index = std::uint32_t>
std::optional<Index> named_index(const std::vector<Item>& entries, std::string_view name, Index first = 0) {
    for (auto i = first; i < entries.size(); ++i) {
        if (entries[i].name == name) return i;
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::uint32_t> RecordDefinition::find_field(std::string_view name) const {
    return named_index(fields, name);
}

std::optional<RecordType> CheckedModule::find_record(std::string_view name) const {
    if (auto index = named_index(records, name)) return RecordType{*index};
    return std::nullopt;
}

std::optional<VariantType> CheckedModule::find_variant(std::string_view name) const {
    if (auto index = named_index(variants, name)) return VariantType{*index};
    return std::nullopt;
}

std::optional<std::size_t> CheckedModule::find_trait(std::string_view name) const {
    return named_index(traits, name, std::size_t{0});
}

bool CheckedModule::implements_trait(RecordType record, std::size_t trait) const {
    const auto& implemented = records.at(record.index).traits;
    return std::find(implemented.begin(), implemented.end(), trait) != implemented.end();
}

bool CheckedModule::implements_trait(ScalarType scalar, std::size_t trait) const {
    const auto& implementations = traits.at(trait).scalars;
    return std::any_of(implementations.begin(), implementations.end(), [&](const ScalarImplementation& entry) {
        return entry.receiver == scalar;
    });
}

std::optional<NativeFunctionId> CheckedModule::find_native(std::string_view name,
                                                            std::uint32_t first_native) const {
    if (auto index = named_index(natives, name, first_native)) return NativeFunctionId{*index};
    return std::nullopt;
}

bool needs_tag_validation(const std::vector<RecordDefinition>& records, const ValueType& type) {
    if (const auto* record = std::get_if<RecordType>(&type)) return records.at(record->index).checks_variant_tags;
    return std::holds_alternative<VariantType>(type);
}

std::size_t tagged_case_count(const ValueType& type, const std::vector<VariantDefinition>& variants) {
    if (const auto* variant = std::get_if<VariantType>(&type)) return variants.at(variant->index).cases.size();
    return std::holds_alternative<OptionalType>(type) || std::holds_alternative<ResultType>(type)
        ? binary_case_count : 0;
}

std::optional<ValueType> tagged_payload(const ValueType& type,
                                        const std::vector<VariantDefinition>& variants, std::uint32_t case_index) {
    if (const auto* variant = std::get_if<VariantType>(&type)) {
        return variants.at(variant->index).cases.at(case_index).payload;
    }
    if (const auto* result = std::get_if<ResultType>(&type)) {
        return case_index == result_case_index(ResultCase::Ok) ? success_type(*result) : aggregate_value_type(result->error);
    }
    if (case_index == optional_case_index(OptionalCase::Some)) {
        if (const auto* optional = std::get_if<OptionalType>(&type)) return optional_payload_type(*optional);
    }
    return std::nullopt;
}

bool can_infer_from(const ValueType& type) {
    return std::holds_alternative<ScalarType>(type) || std::holds_alternative<OptionalType>(type) ||
           std::holds_alternative<ResultType>(type);
}

bool can_store_mutable_local(const ValueType& type) {
    return std::holds_alternative<ScalarType>(type) || std::holds_alternative<UnitType>(type) ||
           std::holds_alternative<VecType>(type) || std::holds_alternative<RecordType>(type) ||
           std::holds_alternative<OptionalType>(type) || std::holds_alternative<ResultType>(type);
}

std::variant<CheckedModule, Diagnostic> check(const std::shared_ptr<const Ast>& source, CheckedModule module,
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
    check_constants(ast, module, names);
    GenericFunctions generics(source, module, names.records, std::move(names.generics));

    const auto functions = collect_function_signatures(ast, module, names, generics);
    check_traits(ast, module, names.records, names.functions, generics);
    const auto methods = check_implementations(ast, module, names.records, names.functions);
    check_record_bounds(ast, module, names.records.traits);
    const auto first_native = check_native_bindings(ast, module, names, generics);
    generics.capture_scope(names.functions, methods);

    check_function_bodies(ast, module, names, methods, first_native, generics, functions);
    return module;
} catch (const Diagnostic& error) {
    return error;
}

}  // namespace zen
