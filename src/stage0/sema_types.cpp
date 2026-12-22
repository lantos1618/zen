#include "sema_types.hpp"

#include <charconv>
#include <limits>

namespace zen::sema_detail {
namespace {

constexpr std::string_view hex_prefix = "0x";
constexpr std::string_view uppercase_hex_prefix = "0X";

}

std::errc parse_unsigned(std::string_view digits, std::uint64_t& value) {
    const auto prefix = digits.substr(0, hex_prefix.size());
    const bool hex = prefix == hex_prefix || prefix == uppercase_hex_prefix;
    if (hex) digits.remove_prefix(prefix.size());
    const auto end = digits.data() + digits.size();
    const auto parsed = std::from_chars(digits.data(), end, value, hex ? 16 : 10);
    return parsed.ptr == end ? parsed.ec : std::errc::invalid_argument;
}

IntegerConstant parse_integer(std::string_view digits, Span span) {
    std::uint64_t value = 0;
    const auto error = parse_unsigned(digits, value);
    if (error == std::errc::invalid_argument) {
        throw Diagnostic{DiagnosticCode::InvalidIntegerLiteral, span};
    }
    if (error == std::errc::result_out_of_range) {
        throw Diagnostic{DiagnosticCode::IntegerLiteralTooLarge, span};
    }
    return {value};
}

std::optional<ScalarType> named_scalar(const Ast& ast, TypeSyntaxId id, const TypeBindings* types) {
    const auto& type = ast.type_syntax.at(id.index);
    if (!std::holds_alternative<NamedType>(type.node)) return std::nullopt;
    const auto name = source_text(ast.source, type.span);
    if (types) {
        const auto bound = types->find(name);
        if (bound != types->end()) {
            if (const auto* scalar = std::get_if<ScalarType>(&bound->second)) return *scalar;
            return std::nullopt;
        }
    }
    return find_scalar(name);
}

VecType bind_vec_type(const Ast& ast, const std::vector<TypeSyntaxId>& arguments, Span span,
                      const TypeBindings* types) {
    if (arguments.size() != 2) throw Diagnostic{DiagnosticCode::GenericArgumentCountMismatch, span};

    const auto element_id = arguments[0];
    const auto& element_syntax = ast.type_syntax.at(element_id.index);
    if (std::holds_alternative<NumericTypeArgument>(element_syntax.node)) {
        throw Diagnostic{DiagnosticCode::ExpectedGenericType, element_syntax.span};
    }

    const auto& length_syntax = ast.type_syntax.at(arguments[1].index);
    std::uint64_t length = 0;
    if (!std::holds_alternative<NumericTypeArgument>(length_syntax.node) ||
        parse_unsigned(source_text(ast.source, length_syntax.span), length) != std::errc{}) {
        throw Diagnostic{DiagnosticCode::ExpectedGenericInteger, length_syntax.span};
    }

    const auto element = named_scalar(ast, element_id, types);
    if (!element) throw Diagnostic{DiagnosticCode::UnsupportedVecElementType, element_syntax.span};
    if (length > std::numeric_limits<std::uint32_t>::max()) {
        throw Diagnostic{DiagnosticCode::InvalidVecLength, length_syntax.span};
    }
    return {*element, static_cast<std::uint32_t>(length)};
}

std::optional<VecType> applied_vec_type(const Ast& ast, TypeSyntaxId id, const TypeBindings* types) {
    const auto& type = ast.type_syntax.at(id.index);
    const auto* applied = std::get_if<AppliedType>(&type.node);
    if (!applied || source_text(ast.source, applied->name) != builtin_name(Builtin::VecType)) return std::nullopt;
    return bind_vec_type(ast, applied->arguments, type.span, types);
}

static std::optional<TypeSyntaxId> type_argument(const Ast& ast, TypeSyntaxId id, Builtin builtin) {
    const auto* applied = std::get_if<AppliedType>(&ast.type_syntax.at(id.index).node);
    if (!applied || applied->arguments.size() != 1) return std::nullopt;
    if (source_text(ast.source, applied->name) != builtin_name(builtin)) return std::nullopt;
    return applied->arguments.front();
}

static bool is_owned_pointer(const Ast& ast, TypeSyntaxId id, const TypeBindings* types = nullptr) {
    const auto argument = type_argument(ast, id, Builtin::OwnedPtrType);
    return argument && named_scalar(ast, *argument, types) == ScalarType::U8;
}

static std::optional<NativeParameter> classify_native_type(const Ast& ast, TypeSyntaxId id) {
    if (const auto scalar = named_scalar(ast, id)) return NativeValueType{*scalar};
    const auto* applied = std::get_if<AppliedType>(&ast.type_syntax.at(id.index).node);
    if (!applied || applied->arguments.size() != 1) return std::nullopt;
    const auto argument = applied->arguments.front();
    const auto builtin = find_builtin(BuiltinKind::Type, source_text(ast.source, applied->name));
    if (builtin == Builtin::ResType) {
        if (is_owned_pointer(ast, argument)) return NativeValueType{OptionalType{OwnedBytePtr{}}};
        const auto element = type_argument(ast, argument, Builtin::PtrType);
        if (element && named_scalar(ast, *element) == ScalarType::U8) return NativeReadPointer{};
    }
    if (named_scalar(ast, argument) != ScalarType::U8) return std::nullopt;
    if (builtin == Builtin::SliceType) return ByteSliceType{};
    if (builtin == Builtin::MutSliceType) return NativeWriteBuffer{};
    if (builtin == Builtin::OwnedPtrType) return NativeValueType{OwnedBytePtr{}};
    return std::nullopt;
}

ValueType native_result(const Ast& ast, TypeSyntaxId id) {
    const auto& syntax = ast.type_syntax.at(id.index);
    if (std::holds_alternative<UnitType>(syntax.node)) return UnitType{};
    if (const auto type = classify_native_type(ast, id)) {
        if (std::holds_alternative<ByteSliceType>(*type)) return ByteSliceType{};
        if (const auto* value = std::get_if<NativeValueType>(&*type);
            value && !std::holds_alternative<OwnedBytePtr>(*value)) {
            return native_value_type(*value);
        }
    }
    throw Diagnostic{DiagnosticCode::ExpectedScalarNativeType, syntax.span};
}

NativeParameter native_parameter(const Ast& ast, TypeSyntaxId id) {
    if (const auto type = classify_native_type(ast, id)) return *type;
    throw Diagnostic{DiagnosticCode::ExpectedNativeParameter, ast.type_syntax.at(id.index).span};
}

std::optional<RecordType> named_record(const Ast& ast, TypeSyntaxId id, const RecordNames& records,
                                      const TypeBindings* types) {
    const auto& type = ast.type_syntax.at(id.index);
    if (const auto* applied = std::get_if<AppliedType>(&type.node)) {
        return record_instance(ast, source_text(ast.source, applied->name), applied->arguments, records, types);
    }
    if (!std::holds_alternative<NamedType>(type.node)) return std::nullopt;
    const auto name = source_text(ast.source, type.span);
    if (types) {
        const auto bound = types->find(name);
        if (bound != types->end()) {
            if (const auto* record = std::get_if<RecordType>(&bound->second)) return *record;
            return std::nullopt;
        }
    }
    return find_visible_record(records, name);
}

std::optional<GenericType> generic_type(const Ast& ast, TypeSyntaxId id, const RecordNames& records,
                                        const TypeBindings* types) {
    if (const auto scalar = named_scalar(ast, id, types)) return *scalar;
    if (const auto record = named_record(ast, id, records, types)) return *record;
    return std::nullopt;
}

TypeBindings bind_type_parameters(const Ast& ast, const std::vector<TypeParameter>& parameters,
                                  const std::vector<GenericType>& arguments) {
    TypeBindings bindings;
    bindings.reserve(parameters.size());
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        bindings.emplace(source_text(ast.source, parameters[i].name), arguments[i]);
    }
    return bindings;
}

std::optional<RecordApplication> record_application(const Ast& ast, std::string_view name,
                                                    const std::vector<TypeSyntaxId>& arguments,
                                                    const RecordNames& records, const TypeBindings* types) {
    RecordApplication key{name, {}};
    key.second.reserve(arguments.size());
    for (const auto id : arguments) {
        const auto argument = generic_type(ast, id, records, types);
        if (!argument) return std::nullopt;
        key.second.push_back(*argument);
    }
    return key;
}

std::optional<RecordType> record_instance(const Ast& ast, std::string_view name,
                                          const std::vector<TypeSyntaxId>& arguments,
                                          const RecordNames& records, const TypeBindings* types) {
    if (!records.templates.count(name)) return std::nullopt;
    const auto key = record_application(ast, name, arguments, records, types);
    if (!key) return std::nullopt;
    const auto instance = records.instances.find(*key);
    if (instance == records.instances.end()) return std::nullopt;
    return instance->second;
}

RecordNames with_record_instances(RecordNames records, const CheckedModule& module) {
    for (std::uint32_t id = 0; id < module.records.size(); ++id) {
        const auto& instance = module.records[id].instance;
        if (!instance) continue;
        const auto& definition = module.templates.at(instance->declaration);
        const auto name = source_text(definition.source->source, definition.declaration->name);
        const auto visible = records.templates.find(name);
        if (visible != records.templates.end() && visible->second == instance->declaration) {
            records.instances.emplace(RecordApplication{name, instance->arguments}, RecordType{id});
        }
    }
    return records;
}

static std::optional<AggregateType> named_aggregate(const Ast& ast, TypeSyntaxId id,
                                                    const RecordNames& records, const TypeBindings* types = nullptr) {
    if (const auto record = named_record(ast, id, records, types)) return *record;
    const auto& syntax = ast.type_syntax.at(id.index);
    if (!std::holds_alternative<NamedType>(syntax.node)) return std::nullopt;
    const auto name = source_text(ast.source, syntax.span);
    if (types && types->count(name)) return std::nullopt;
    const auto variant = records.variants.find(name);
    if (variant != records.variants.end()) return variant->second;
    return std::nullopt;
}

enum class TypeUse { Result, Parameter, Field };

static ValueType resolve_type(const Ast& ast, TypeSyntaxId id, const RecordNames& records,
                              const TypeBindings* types = nullptr, TypeUse use = TypeUse::Result) {
    const auto& type = ast.type_syntax.at(id.index);
    const bool field = use == TypeUse::Field;
    if (use == TypeUse::Result && std::holds_alternative<UnitType>(type.node)) return UnitType{};
    if (is_owned_pointer(ast, id, types)) return OwnedBytePtr{};
    if (const auto scalar = named_scalar(ast, id, types)) return *scalar;
    if (const auto aggregate = named_aggregate(ast, id, records, types)) return aggregate_value_type(*aggregate);
    const Diagnostic unsupported{field ? DiagnosticCode::UnsupportedRecordFieldType : DiagnosticCode::UnsupportedValueType,
                                 type.span};
    const auto* applied = std::get_if<AppliedType>(&type.node);
    if (!applied) throw unsupported;
    const auto builtin = find_builtin(BuiltinKind::Type, source_text(ast.source, applied->name));
    if (builtin == Builtin::VecType) return bind_vec_type(ast, applied->arguments, type.span, types);
    if (!field && builtin == Builtin::ResType && applied->arguments.size() == 2) {
        const auto ok = named_aggregate(ast, applied->arguments[0], records, types);
        const auto error = named_aggregate(ast, applied->arguments[1], records, types);
        if (error && (ok || std::holds_alternative<UnitType>(ast.type_syntax.at(applied->arguments[0].index).node))) {
            return ResultType{ok, *error};
        }
        throw unsupported;
    }
    if (applied->arguments.size() != 1) throw unsupported;
    const auto argument = applied->arguments.front();
    const auto scalar = named_scalar(ast, argument, types);
    if (builtin == Builtin::SliceType && scalar == ScalarType::U8) return ByteSliceType{};
    if (builtin == Builtin::ResType) {
        if (is_owned_pointer(ast, argument, types)) return OptionalType{OwnedBytePtr{}};
        if (!field) {
            if (std::holds_alternative<UnitType>(ast.type_syntax.at(argument.index).node)) return OptionalType{UnitType{}};
            if (scalar) return OptionalType{*scalar};
            if (const auto record = named_record(ast, argument, records, types)) return OptionalType{*record};
        }
    }
    throw unsupported;
}

// Owned marks a field, so the value read from it keeps its ordinary scalar ABI.
std::optional<ScalarType> owned_integer_type(const Ast& ast, const RecordFieldDecl& field) {
    const auto& syntax = ast.type_syntax.at(field.annotation.index);
    const auto* applied = std::get_if<AppliedType>(&syntax.node);
    if (!applied || source_text(ast.source, applied->name) != builtin_name(Builtin::OwnedType)) return std::nullopt;
    if (field.exported) throw Diagnostic{DiagnosticCode::InvalidOwnedField, field.name};
    if (!field.writable && applied->arguments.size() == 1) {
        if (const auto type = named_scalar(ast, applied->arguments.front()); type && is_integer(*type)) return type;
    }
    throw Diagnostic{DiagnosticCode::UnsupportedRecordFieldType, syntax.span};
}

ValueType resolve_record_field_type(const Ast& ast, TypeSyntaxId id, const RecordNames& records,
                                    const TypeBindings& bindings) {
    return resolve_type(ast, id, records, &bindings, TypeUse::Field);
}

std::optional<PointerSyntax> pointer_syntax(const Ast& ast, TypeSyntaxId id) {
    if (const auto target = type_argument(ast, id, Builtin::MutPtrType)) {
        return PointerSyntax{*target, true};
    }
    if (const auto target = type_argument(ast, id, Builtin::PtrType)) {
        return PointerSyntax{*target, false};
    }
    return std::nullopt;
}

static Diagnostic invalid_receiver(const Ast& ast, PointerSyntax pointer) {
    return {pointer.writable ? DiagnosticCode::InvalidMutableReceiver : DiagnosticCode::InvalidSharedReceiver,
            ast.type_syntax.at(pointer.target.index).span};
}

CheckedFunction check_signature(const Ast& ast, const Function& declaration,
                                const RecordNames& records, const TypeBindings* types) {
    const auto result = resolve_type(ast, *declaration.return_annotation, records, types);
    const auto tail = declaration.body ? declaration.body->tail : std::nullopt;
    CheckedFunction signature{std::string(declaration.symbol(ast.source)), declaration.exported,
                              {}, result, tail, {}, {}, {}};
    signature.arguments.reserve(declaration.arguments.size());
    for (const auto& argument : declaration.arguments) signature.arguments.push_back(argument.value);

    for (const auto& parameter : declaration.parameters) {
        const auto receiver = pointer_syntax(ast, parameter.annotation);
        if (!receiver) {
            signature.parameters.push_back(resolve_type(ast, parameter.annotation, records, types, TypeUse::Parameter));
            continue;
        }
        const auto target = named_record(ast, receiver->target, records, types);
        // Returned byte views borrow their first argument. Other functions
        // check record loans independently at each argument position.
        const bool leading_required = std::holds_alternative<ByteSliceType>(result);
        if (!target || (leading_required && !signature.parameters.empty())) throw invalid_receiver(ast, *receiver);
        signature.parameters.push_back(RecordPtr{*target, receiver->writable});
    }
    return signature;
}

TraitType resolve_trait_type(const Ast& ast, TypeSyntaxId id,
                             const RecordNames& records, TraitPosition position) {
    const auto& type = ast.type_syntax.at(id.index);
    const auto is_receiver = [&](TypeSyntaxId target) {
        return std::holds_alternative<TypeParameterRef>(ast.type_syntax.at(target.index).node);
    };
    if (is_receiver(id)) return TypeParameterRef{};
    const Diagnostic unsupported{DiagnosticCode::UnsupportedTraitType, type.span};
    if (const auto ptr = pointer_syntax(ast, id)) {
        if (position == TraitPosition::Result) throw unsupported;
        if (is_receiver(ptr->target)) {
            if (ptr->writable && position != TraitPosition::Receiver) throw unsupported;
            return ReceiverPtr{ptr->writable};
        }
        if (position == TraitPosition::Receiver) throw unsupported;
        const auto target = named_record(ast, ptr->target, records);
        if (!target) throw invalid_receiver(ast, *ptr);
        return ValueType{RecordPtr{*target, ptr->writable}};
    }
    if (position == TraitPosition::Receiver) throw unsupported;

    const auto* applied = std::get_if<AppliedType>(&type.node);
    if (applied && source_text(ast.source, applied->name) == builtin_name(Builtin::ResType)) {
        const auto& args = applied->arguments;
        if (args.size() == 1 && is_receiver(args.front())) return OptionalReceiver{};
        if (args.size() == 2 && (is_receiver(args[0]) || is_receiver(args[1]))) {
            const auto payload = [&](TypeSyntaxId argument) -> TraitResult::Payload {
                if (is_receiver(argument)) return TypeParameterRef{};
                if (const auto concrete = named_aggregate(ast, argument, records)) return *concrete;
                throw unsupported;
            };
            if (std::holds_alternative<UnitType>(ast.type_syntax.at(args[0].index).node)) {
                return TraitResult{std::nullopt, payload(args[1])};
            }
            return TraitResult{payload(args[0]), payload(args[1])};
        }
    }
    return resolve_type(ast, id, records, nullptr,
                        position == TraitPosition::Result ? TypeUse::Result : TypeUse::Parameter);
}

StorageShape storage_shape(const ValueType& type, const CheckedModule& module) {
    if (const auto* record = std::get_if<RecordType>(&type)) return module.records.at(record->index).storage;
    if (const auto* variant = std::get_if<VariantType>(&type)) return module.variants.at(variant->index).storage;
    StorageShape shape{std::holds_alternative<OwnedBytePtr>(type), std::holds_alternative<ByteSliceType>(type)};
    for (std::uint32_t index = 0; index < tagged_case_count(type, module.variants); ++index) {
        if (const auto payload = tagged_payload(type, module.variants, index)) {
            const auto nested = storage_shape(*payload, module);
            shape.owners |= nested.owners != 0;
            shape.borrows_bytes |= nested.borrows_bytes;
        }
    }
    return shape;
}

}  // namespace zen::sema_detail
