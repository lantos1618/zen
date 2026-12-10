#include "emit_header.hpp"

#include "ir_write.hpp"
#include "sema_types.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_set>

namespace zen {
namespace {

constexpr std::string_view export_assignment = "* = ";
constexpr std::string_view export_signature = "*: ";
constexpr std::string_view type_separator = ": ";
constexpr std::string_view mutable_field_separator = ":: ";

}  // namespace

std::variant<std::string, Diagnostic> make_header(const Ast& ast, const CheckedModule& module) try {
    const auto first_record = module.first_local_record;
    const auto first_trait = module.traits.size() - ast.traits.size();
    std::unordered_set<std::size_t> record_imports;
    std::unordered_set<std::size_t> template_imports;
    std::unordered_set<std::size_t> trait_imports;
    std::unordered_set<std::size_t> variant_imports;
    const auto check_template = [&](std::size_t index, Span span) {
        if (!module.templates[index].declaration->exported) {
            throw Diagnostic{DiagnosticCode::PrivateInterfaceType, span};
        }
        if (index < module.first_local_template) template_imports.insert(index);
    };
    const auto check_record = [&](const auto& self, RecordType record, Span span) -> void {
        const auto& definition = module.records.at(record.index);
        if (!definition.exported) throw Diagnostic{DiagnosticCode::PrivateInterfaceType, span};
        if (const auto& instance = definition.instance) {
            check_template(instance->declaration, span);
            for (const auto& argument : instance->arguments) {
                if (const auto* nested = std::get_if<RecordType>(&argument)) self(self, *nested, span);
            }
        } else if (record.index < first_record) {
            record_imports.insert(record.index);
        }
    };
    const auto check_variant = [&](VariantType variant, Span span) {
        if (!module.variants.at(variant.index).exported) {
            throw Diagnostic{DiagnosticCode::PrivateInterfaceType, span};
        }
        if (variant.index < module.first_local_variant) variant_imports.insert(variant.index);
    };
    const auto check_aggregate = [&](AggregateType type, Span span) {
        if (const auto* record = std::get_if<RecordType>(&type)) check_record(check_record, *record, span);
        else check_variant(std::get<VariantType>(type), span);
    };
    const auto type_text = [&](TypeSyntaxId id, const ValueType& type) {
        const auto span = ast.type_syntax.at(id.index).span;
        const auto* record = std::get_if<RecordType>(&type);
        if (const auto* receiver = std::get_if<RecordPtr>(&type)) record = &receiver->record;
        if (const auto* optional = std::get_if<OptionalType>(&type)) record = std::get_if<RecordType>(&optional->payload);
        if (record) check_record(check_record, *record, span);
        if (const auto* result = std::get_if<ResultType>(&type)) {
            check_aggregate(result->ok, span);
            check_aggregate(result->error, span);
        }
        if (const auto* variant = std::get_if<VariantType>(&type)) check_variant(*variant, span);
        return source_text(ast.source, span);
    };

    std::ostringstream declarations;
    const auto write_signature = [&](const std::vector<Parameter>& params, auto parameter_type,
                                     std::string_view result) {
        declarations << '(';
        writer_text::write_comma_list(declarations, params.size(), [&](std::size_t index) {
            declarations << source_text(ast.source, params[index].name) << type_separator << parameter_type(index);
        });
        declarations << ") " << result;
    };
    for (std::size_t i = 0; i < ast.records.size(); ++i) {
        const auto& record = ast.records[i];
        if (!record.exported) continue;
        const auto& checked = module.records[first_record + i];
        declarations << checked.name << export_assignment << "{ ";
        writer_text::write_comma_list(declarations, record.fields.size(), [&](std::size_t index) {
            const auto& field = checked.fields[index];
            declarations << field.name;
            if (field.exported) declarations << '*';
            declarations << (field.writable ? mutable_field_separator : type_separator)
                         << type_text(record.fields[index].annotation, field.type);
        });
        declarations << " }\n\n";
    }
    for (auto i = module.first_local_template; i < module.templates.size(); ++i) {
        const auto& generic = module.templates[i];
        const auto& record = *generic.declaration;
        if (!record.exported) continue;
        const auto field_dependencies = [&](const auto& self, TypeSyntaxId id) -> void {
            const auto& type = ast.type_syntax.at(id.index);
            if (const auto* applied = std::get_if<AppliedType>(&type.node)) {
                const auto name = source_text(ast.source, applied->name);
                const auto found = generic.scope->templates.find(name);
                if (found != generic.scope->templates.end()) check_template(found->second, type.span);
                for (const auto argument : applied->arguments) self(self, argument);
            } else if (std::holds_alternative<NamedType>(type.node)) {
                const auto name = source_text(ast.source, type.span);
                const auto parameter = std::any_of(record.type_parameters.begin(), record.type_parameters.end(),
                    [&](const TypeParameter& parameter) { return source_text(ast.source, parameter.name) == name; });
                if (!parameter) {
                    if (const auto bound = sema_detail::find_visible_record(*generic.scope, name)) {
                        check_record(check_record, *bound, type.span);
                    }
                }
            }
        };
        declarations << source_text(ast.source, record.name) << "*<";
        writer_text::write_comma_list(declarations, record.type_parameters.size(), [&](std::size_t index) {
            const auto& parameter = record.type_parameters[index];
            declarations << source_text(ast.source, parameter.name);
            if (parameter.trait) declarations << type_separator << source_text(ast.source, *parameter.trait);
        });
        declarations << "> = { ";
        writer_text::write_comma_list(declarations, record.fields.size(), [&](std::size_t index) {
            const auto& field = record.fields[index];
            field_dependencies(field_dependencies, field.annotation);
            declarations << source_text(ast.source, field.name);
            if (field.exported) declarations << '*';
            declarations << (field.writable ? mutable_field_separator : type_separator)
                         << source_text(ast.source, ast.type_syntax.at(field.annotation.index).span);
        });
        declarations << " }\n\n";
    }
    const auto trait_type_text = [&](TypeSyntaxId id, const TraitType& type) {
        if (const auto* value = std::get_if<ValueType>(&type)) return type_text(id, *value);
        if (const auto* result = std::get_if<SelfResultType>(&type)) {
            return type_text(id, aggregate_value_type(result->error));
        }
        return source_text(ast.source, ast.type_syntax.at(id.index).span);
    };
    for (std::size_t i = 0; i < ast.traits.size(); ++i) {
        const auto& trait = ast.traits[i];
        if (!trait.exported) continue;
        const auto& checked = module.traits[first_trait + i];
        declarations << checked.name << export_assignment << "{\n";
        for (std::size_t j = 0; j < trait.methods.size(); ++j) {
            const auto& method = trait.methods[j];
            const auto& signature = checked.methods[j];
            declarations << "    " << signature.name << type_separator;
            write_signature(method.parameters, [&](std::size_t index) {
                return trait_type_text(method.parameters[index].annotation, signature.parameters[index]);
            }, trait_type_text(method.result, signature.result));
            declarations << '\n';
        }
        declarations << "}\n\n";
    }
    for (std::size_t i = 0; i < ast.variants.size(); ++i) {
        const auto& variant = ast.variants[i];
        if (!variant.exported) continue;
        const auto& checked = module.variants[module.first_local_variant + i];
        declarations << checked.name << export_assignment;
        std::string_view separator = "| ";
        for (std::size_t j = 0; j < variant.cases.size(); ++j) {
            const auto& alternative = variant.cases[j];
            declarations << separator << source_text(ast.source, alternative.name);
            if (alternative.payload) {
                declarations << type_separator << type_text(*alternative.payload, *checked.cases[j].payload);
            }
            separator = " | ";
        }
        declarations << "\n\n";
    }
    for (const auto& group : ast.constant_groups) {
        if (group.exported) declarations << source_text(ast.source, group.declaration) << "\n\n";
    }
    auto function_index = module.first_local_function;
    bool has_templates = false;
    for (const auto& function : ast.functions) {
        if (!function.type_parameters.empty()) {
            if (const auto definition = function.interface_definition) {
                declarations << source_text(ast.source, *definition) << '\n';
                has_templates = true;
            }
            continue;
        }
        const auto& checked = module.functions[function_index++];
        if (!function.exported || function.derived_name) continue;
        declarations << checked.name << export_signature;
        write_signature(function.parameters, [&](std::size_t index) {
            const auto& parameter = function.parameters[index];
            return type_text(parameter.annotation, checked.parameters[index]);
        }, type_text(*function.return_annotation, checked.result_type));
        declarations << '\n';
    }
    for (const auto& impl : ast.implementations) {
        const auto owner = source_text(ast.source, impl.target);
        const auto type = module.find_record(owner).value();
        if (type.index < first_record) continue;
        const auto& definition = module.records.at(type.index);
        const auto find_method = [&](const MethodBinding& binding) {
            const auto name = source_text(ast.source, binding.method);
            return std::find_if(definition.methods.begin(), definition.methods.end(), [&](const RecordMethod& method) {
                return method.exported && method.name == name;
            });
        };
        std::vector<const MethodBinding*> public_methods;
        for (const auto& binding : impl.methods) {
            if (find_method(binding) != definition.methods.end()) public_methods.push_back(&binding);
        }
        if (impl.trait ? public_methods.size() != impl.methods.size() : public_methods.empty()) continue;
        declarations << '\n' << owner << ".impl(";
        if (impl.trait) {
            const auto trait = source_text(ast.source, *impl.trait);
            const auto trait_index = *module.find_trait(trait);
            if (trait_index < first_trait) trait_imports.insert(trait_index);
            declarations << trait << writer_text::list_separator;
        }
        declarations << "{ ";
        writer_text::write_comma_list(declarations, public_methods.size(), [&](std::size_t index) {
            const auto& binding = *public_methods[index];
            declarations << source_text(ast.source, binding.method);
            if (const auto* alias = std::get_if<Span>(&binding.target)) {
                declarations << writer_text::assignment << source_text(ast.source, *alias);
                return;
            }
            const auto& function = ast.functions.at(std::get<std::size_t>(binding.target));
            const auto& checked = module.functions.at(find_method(binding)->function.index);
            declarations << export_signature;
            write_signature(function.parameters, [&](std::size_t i) {
                return type_text(function.parameters[i].annotation, checked.parameters[i]);
            }, type_text(*function.return_annotation, checked.result_type));
        });
        declarations << " })\n";
    }

    if (!has_templates && record_imports.empty() && template_imports.empty() && trait_imports.empty() &&
        variant_imports.empty()) {
        return declarations.str();
    }
    std::ostringstream header;
    for (std::size_t i = 0; i < ast.imports.size(); ++i) {
        const auto& imported = ast.imports[i];
        const auto& [begin, end] = module.imports.at(i);
        bool first = true;
        for (const auto selection : imported.names) {
            const auto name = source_text(ast.source, selection);
            const auto record = module.find_record(name);
            const auto trait = module.find_trait(name);
            const auto variant = module.find_variant(name);
            const bool header_selection = has_templates && selection.begin >= ast.interface_source->begin &&
                                          selection.end <= ast.interface_source->end;
            bool needed = header_selection ||
                          (record && record->index >= begin.records && record->index < end.records &&
                           record_imports.count(record->index)) ||
                          (trait && *trait >= begin.traits && *trait < end.traits && trait_imports.count(*trait)) ||
                          (variant && variant->index >= begin.variants && variant->index < end.variants &&
                           variant_imports.count(variant->index));
            for (auto index = begin.templates; !needed && index < end.templates; ++index) {
                if (!template_imports.count(index)) continue;
                const auto& generic = module.templates[index];
                needed = source_text(generic.source->source, generic.declaration->name) == name;
            }
            if (!needed) continue;
            if (first) header << '{';
            else header << writer_text::list_separator;
            header << name;
            first = false;
        }
        if (!first) header << "} = " << source_text(ast.source, imported.module) << '\n';
    }
    header << '\n' << declarations.str();
    return header.str();
} catch (const Diagnostic& error) {
    return error;
}

}  // namespace zen
