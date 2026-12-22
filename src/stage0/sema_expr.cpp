#include "sema_body.hpp"
#include "sema_generics.hpp"

#include "overloaded.hpp"

#include <algorithm>
#include <charconv>
#include <unordered_set>
#include <utility>
#include <variant>

namespace zen::sema_detail {
namespace {

// A scoped read can only evaluate offsets that cannot move or change the owner.
bool simple_offset(const CheckedNode& node) {
    return std::holds_alternative<IntegerConstant>(node) || std::holds_alternative<ParameterRef>(node) ||
           std::holds_alternative<LocalRef>(node) || std::holds_alternative<MutableLocalRef>(node);
}

template <typename Float>
double parse_decimal(std::string_view digits, bool negative, Span span, ScalarType type) {
    Float value{};
    const auto end = digits.data() + digits.size();
    const auto parsed = std::from_chars(digits.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        throw Diagnostic{DiagnosticCode::FloatOutOfRange, span, type};
    }
    return negative ? -value : value;
}

}  // namespace

void BodyChecker::check_through(ExprId root) {
    while (pending_.size() <= root) {
        const auto& expr = function_.expressions.at(pending_.size());
        pending_.push_back(check_expr(expr));
        if (const auto* payload = std::get_if<MatchPayload>(&expr.node)) {
            const auto name = source_text(source_, expr.span);
            const auto& value = pending_.back();
            if (find_binding(name)) {
                throw Diagnostic{DiagnosticCode::ImmutableRebind, expr.span};
            }
            scopes_.back().emplace(name, Binding{value.node, value.type.value()});
            if (payload->scope_end) {
                check_through(*payload->scope_end);
                scopes_.back().erase(name);
            }
        }
    }
}

BodyChecker::PendingExpr BodyChecker::check_expr(const Expr& expr) {
    const auto span = expr.span;
    return std::visit(Overloaded{
        [this, span](NameExpr name) { return check_name(span, name.use); },
        [this](TraitImplementations request) { return trait_implementations(request.trait); },
        [this, span](NumberLiteral literal) -> PendingExpr {
            const auto digits = source_text(source_, literal.magnitude);
            if (digits.find('.') != std::string_view::npos) {
                return {FloatConstant{}, std::nullopt, false, false, NumericHint::Float};
            }
            auto constant = parse_integer(digits, span);
            constant.negative = literal.negative;
            return {constant, std::nullopt, false, false,
                    literal.negative ? NumericHint::Signed : NumericHint::Default};
        },
        [this, span](ByteLiteral) -> PendingExpr {
            const auto bytes = decode_string_literal(source_, span);
            if (bytes.size() != 1) throw Diagnostic{DiagnosticCode::InvalidByteLiteral, span};
            return {IntegerConstant{static_cast<unsigned char>(bytes.front())}, ScalarType::U8};
        },
        [this, span](StringLiteral) -> PendingExpr {
            return {StaticBytes{decode_string_literal(source_, span)}, ByteSliceType{}};
        },
        [](const BooleanLiteral& literal) -> PendingExpr {
            return {literal, ScalarType::Bool};
        },
        [](UnitValue value) -> PendingExpr { return {value, UnitType{}}; },
        [this, span](BinaryExpr binary) {
            binary.propagates = propagates_error(pending_.at(binary.left).node) ||
                                propagates_error(pending_.at(binary.right).node);
            return check_binary(binary, span);
        },
        [this](Negate negate) -> PendingExpr {
            const auto& operand = pending_.at(negate.operand);
            if (operand.type) check_negate(negate.operand, *operand.type);
            return {negate, operand.type, false, false, std::max(operand.numeric_hint, NumericHint::Signed)};
        },
        [this](LogicalExpr op) -> PendingExpr {
            constrain(op.left, ScalarType::Bool);
            constrain(op.right, ScalarType::Bool);
            op.propagates = propagates_error(pending_.at(op.left).node) || propagates_error(pending_.at(op.right).node);
            return {op, ScalarType::Bool};
        },
        [this](LogicalNot op) -> PendingExpr {
            constrain(op.operand, ScalarType::Bool);
            op.propagates = propagates_error(pending_.at(op.operand).node);
            return {op, ScalarType::Bool};
        },
        [this, span](const MethodCall& call) { return check_method(call, span); },
        [this](const FieldExpr& field) { return check_field(field); },
        [this, span](const CallExpr& call) { return check_call(call, span); },
        [this, span](const QualifiedCall& call) { return check_qualified_call(call, span); },
        [this](TaggedValue value) { return check_tagged_value(value); },
        [this, span](TryResult attempt) { return check_try(attempt, span); },
        [this](const MatchPayload& payload) { return check_payload(payload); },
        [this, span](const MatchExpr& match) { return check_match(match, span); },
        [this, span](const GenericCall& call) { return check_generic_call(call, span); },
        [this](const IndexExpr& index) { return check_index(index); },
    }, expr.node);
}

BodyChecker::PendingExpr BodyChecker::trait_implementations(Span name) const {
    if (types_) throw Diagnostic{DiagnosticCode::UnsupportedExpression, name};
    const auto spelling = source_text(source_, name);
    const auto trait = records_.traits.find(spelling);
    if (trait == records_.traits.end() || find_binding(spelling)) throw Diagnostic{DiagnosticCode::UnknownTrait, name};

    // A local implementation for an imported record stays in this module's scope.
    std::unordered_set<std::string_view> local;
    for (const auto& impl : ast_.implementations) {
        if (impl.trait && source_text(source_, *impl.trait) == spelling) {
            local.insert(source_text(source_, impl.target));
        }
    }
    std::string names;
    for (std::uint32_t index = 0; index < module_.records.size(); ++index) {
        const auto& record = module_.records[index];
        if (record.instance || !records_.named.count(record.name)) continue;
        if (!module_.implements_trait(RecordType{index}, trait->second) && !local.count(record.name)) continue;
        names += record.name;
        names += '\n';
    }
    for (std::size_t index = 0; index < static_cast<std::size_t>(ScalarType::Count); ++index) {
        const auto scalar = static_cast<ScalarType>(index);
        const auto spelling = scalar_primitive(scalar).name;
        if (!module_.implements_trait(scalar, trait->second) && !local.count(spelling)) continue;
        names += spelling;
        names += '\n';
    }
    return {StaticBytes{std::move(names)}, ByteSliceType{}};
}

BodyChecker::PendingExpr BodyChecker::check_name(Span name, NameUse use) const {
    const auto spelling = source_text(source_, name);
    if (const auto* binding = find_binding(spelling)) {
        const auto* value = std::get_if<CheckedNode>(&binding->node);
        if (!value) throw Diagnostic{DiagnosticCode::UninitializedLocal, name};
        return {*value, binding->type, binding->borrows_local};
    }
    // Only group and variant qualifiers use a unit placeholder. String constants
    // are ordinary slice receivers, even when no local binding shadows them.
    const auto constant = records_.constants.find(spelling);
    if (constant != records_.constants.end()) {
        const auto& value = module_.constants.at(constant->second).value;
        if (const auto* bytes = std::get_if<StaticBytes>(&value)) return {*bytes, ByteSliceType{}};
        if (use == NameUse::FieldReceiver) return {UnitValue{}, UnitType{}};
    }
    if (use == NameUse::MethodReceiver && records_.variants.count(spelling)) {
        return {UnitValue{}, UnitType{}};
    }
    throw Diagnostic{DiagnosticCode::UnknownName, name};
}

ScalarType BodyChecker::default_numeric_type(NumericHint hint, ScalarType fallback) {
    const auto kind = scalar_primitive(fallback).kind;
    if (hint == NumericHint::Float) return kind == ScalarKind::Float ? fallback : ScalarType::F64;
    if (hint == NumericHint::Signed) return kind == ScalarKind::Signed ? fallback : ScalarType::I64;
    return kind == ScalarKind::Float ? ScalarType::U16 : fallback;
}

BodyChecker::PendingExpr BodyChecker::check_binary(const BinaryExpr& binary, Span span) {
    const auto& lhs = pending_.at(binary.left);
    const auto& rhs = pending_.at(binary.right);
    const auto left = lhs.type;
    const auto right = rhs.type;
    const auto hint = std::max(lhs.numeric_hint, rhs.numeric_hint);
    const auto fallback = default_numeric_type(hint, ScalarType::U16);
    const bool equality = is_equality(binary.op);
    if (equality) {
        if (left && !std::holds_alternative<ScalarType>(*left)) {
            throw Diagnostic{DiagnosticCode::ExpectedScalarOperand, function_.expressions.at(binary.left).span};
        }
        if (right && !std::holds_alternative<ScalarType>(*right)) {
            throw Diagnostic{DiagnosticCode::ExpectedScalarOperand, function_.expressions.at(binary.right).span};
        }
        if (left && right && left != right) {
            throw Diagnostic{DiagnosticCode::EqualityTypeMismatch, span};
        }
    } else {
        check_numeric_operand(binary.left, left, binary.op);
        check_numeric_operand(binary.right, right, binary.op);
    }
    if (equality || binary.op == BinaryOp::LessThan) {
        const auto type = left.value_or(right.value_or(fallback));
        constrain(binary.left, type);
        constrain(binary.right, type);
        return {binary, ScalarType::Bool};
    }
    if (binary.op == BinaryOp::ShiftLeft) {
        constrain(binary.right, right.value_or(ScalarType::U16));
        return {binary, left};
    }
    const auto type = left ? left : right;
    if (type) {
        constrain(binary.left, *type);
        constrain(binary.right, *type);
    }
    return {binary, type, false, false, hint};
}

BodyChecker::PendingExpr BodyChecker::check_tagged_value(TaggedValue value) {
    if (value.family != TaggedFamily::Optional || !value.payload) return {value, std::nullopt};
    const auto& type = pending_.at(*value.payload).type;
    if (!type) return {value, std::nullopt};
    if (const auto* scalar = std::get_if<ScalarType>(&*type)) return {value, OptionalType{*scalar}};
    if (const auto* record = std::get_if<RecordType>(&*type)) return {value, OptionalType{*record}};
    if (std::holds_alternative<OwnedBytePtr>(*type)) return {value, OptionalType{OwnedBytePtr{}}};
    if (std::holds_alternative<UnitType>(*type)) return {value, OptionalType{UnitType{}}};
    throw Diagnostic{DiagnosticCode::ExpectedOptionalType, function_.expressions.at(*value.payload).span};
}

BodyChecker::PendingExpr BodyChecker::check_try(TryResult attempt, Span span) const {
    const auto& operand = pending_.at(attempt.operand);
    const auto* input = operand.type ? std::get_if<ResultType>(&*operand.type) : nullptr;
    if (!input) throw Diagnostic{DiagnosticCode::TryRequiresResult, span};
    const auto* output = std::get_if<ResultType>(&return_type_);
    if (!output || input->error != output->error) throw Diagnostic{DiagnosticCode::TryErrorTypeMismatch, span};
    return {attempt, success_type(*input), operand.borrows_local};
}

BodyChecker::PendingExpr BodyChecker::check_qualified_call(const QualifiedCall& call, Span span) {
    const auto owner = source_text(source_, call.owner);
    const auto member = source_text(source_, call.member);
    if (const auto methods = methods_.find(owner); methods != methods_.end()) {
        const auto method = methods->second.find(member);
        if (method == methods->second.end()) throw Diagnostic{DiagnosticCode::UnknownMethod, call.member};
        return check_function_call(method->second, call.arguments, span);
    }
    const auto type = records_.variants.find(owner);
    if (type == records_.variants.end()) throw Diagnostic{DiagnosticCode::UnknownFunction, call.owner};
    const auto index = variant_tag(type->second, call.member);
    const auto& payload = module_.variants.at(type->second.index).cases.at(index).payload;
    const auto [begin, count] = call.arguments;
    if (count != (payload ? 1u : 0u)) {
        throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, span};
    }
    if (!payload) return {TaggedValue{std::nullopt, index, TaggedFamily::Variant}, type->second};
    const auto& argument = function_.arguments.at(begin);
    if (argument.name) throw Diagnostic{DiagnosticCode::UnexpectedNamedArgument, *argument.name};
    constrain(argument.value, *payload);
    return {TaggedValue{argument.value, index, TaggedFamily::Variant}, type->second};
}

std::uint32_t BodyChecker::variant_tag(VariantType variant, Span tag) const {
    const auto& cases = module_.variants.at(variant.index).cases;
    const auto name = source_text(source_, tag);
    const auto found = std::find_if(cases.begin(), cases.end(), [&](const auto& item) { return item.name == name; });
    if (found == cases.end()) throw Diagnostic{DiagnosticCode::UnknownVariantTag, tag};
    return static_cast<std::uint32_t>(found - cases.begin());
}

std::uint32_t BodyChecker::tag_index(const ValueType& subject, Span tag, bool has_payload) const {
    const auto name = source_text(source_, tag);
    std::uint32_t index;
    if (const auto* variant = std::get_if<VariantType>(&subject)) {
        index = variant_tag(*variant, tag);
    } else {
        const bool result = std::holds_alternative<ResultType>(subject);
        if (!result && !std::holds_alternative<OptionalType>(subject)) {
            throw Diagnostic{DiagnosticCode::ExpectedTaggedSubject, tag};
        }
        const auto first = builtin_name(result ? Builtin::ResOk : Builtin::ResSome);
        const auto second = builtin_name(result ? Builtin::ResErr : Builtin::ResNone);
        if (name == first) index = result ? result_case_index(ResultCase::Ok) : optional_case_index(OptionalCase::Some);
        else if (name == second) index = result ? result_case_index(ResultCase::Err) : optional_case_index(OptionalCase::None);
        else throw Diagnostic{DiagnosticCode::UnknownVariantTag, tag};
    }
    if (tagged_payload(subject, module_.variants, index).has_value() != has_payload) {
        throw Diagnostic{DiagnosticCode::ExpectedTaggedPayload, tag};
    }
    return index;
}

BodyChecker::PendingExpr BodyChecker::check_payload(const MatchPayload& payload) {
    const auto& subject = pending_.at(payload.subject).type;
    if (!subject) {
        throw Diagnostic{DiagnosticCode::ExpectedTaggedSubject, function_.expressions.at(payload.subject).span};
    }
    const auto index = tag_index(*subject, payload.tag, true);
    return {LocalRef{static_cast<ExprId>(pending_.size())}, tagged_payload(*subject, module_.variants, index)};
}

void BodyChecker::MatchResult::include(const PendingExpr& value, Span span) {
    if (!value.type) untyped = true;
    else {
        if (type && type != value.type) throw Diagnostic{DiagnosticCode::MatchArmTypeMismatch, span};
        type = value.type;
    }
    borrows_local |= value.borrows_local;
    propagates |= propagates_error(value.node);
    hint = std::max(hint, value.numeric_hint);
}

void BodyChecker::constrain_match(const MatchExpr& match, const ValueType& type) {
    for (const auto& arm : match.arms) constrain(arm.value, type);
}

BodyChecker::PendingExpr BodyChecker::check_match(MatchExpr match, Span span) {
    const auto& subject = pending_.at(match.subject).type;
    const auto subject_span = function_.expressions.at(match.subject).span;
    const bool tagged = match.kind == MatchKind::Tagged;
    const auto count = !tagged || !subject ? 0 : tagged_case_count(*subject, module_.variants);
    if (tagged ? count == 0 : subject != ValueType{ScalarType::Bool}) {
        throw Diagnostic{tagged ? DiagnosticCode::ExpectedTaggedSubject : DiagnosticCode::ExpectedBooleanSubject,
                         subject_span};
    }
    if (tagged && !match.has_fallback() && match.arms.size() < count) {
        throw Diagnostic{count == binary_case_count ? DiagnosticCode::ExpectedTaggedArms : DiagnosticCode::NonExhaustiveMatch, span};
    }
    MatchResult arms;
    for (auto& arm : match.arms) {
        if (tagged && arm.pattern) {
            auto& pattern = *arm.pattern;
            pattern.case_index = tag_index(*subject, pattern.tag, pattern.binding.has_value() || pattern.ignores_payload);
        } else if (!arm.pattern && match.arms.size() > count) {
            throw Diagnostic{DiagnosticCode::UnreachableMatchArm, arm.span};
        }
        arms.include(pending_.at(arm.value), span);
    }
    if (arms.type && arms.untyped && !can_infer_from(*arms.type)) {
        throw Diagnostic{DiagnosticCode::MatchArmTypeMismatch, span};
    }
    if (arms.type) constrain_match(match, *arms.type);
    match.propagates = arms.propagates;
    return {std::move(match), arms.type, arms.borrows_local, false, arms.hint};
}

BodyChecker::PendingExpr BodyChecker::check_call(const CallExpr& call, Span span) {
    const auto name = source_text(source_, call.callee);
    if (find_binding(name)) {
        throw Diagnostic{DiagnosticCode::NotCallable, call.callee};
    }
    if (const auto type = find_visible_record(records_, name)) return check_record(call, *type, span);
    const auto target = names_.find(name);
    if (target != names_.end()) return check_function_call(target->second, call.arguments, span);
    if (const auto generic = generics_.find(name, generic_scope_)) {
        return check_function_call(infer_call(*generic, call.arguments, call.callee), call.arguments, span);
    }
    if (const auto native = module_.find_native(name, first_native_)) {
        const auto& function = module_.natives.at(native->index);
        const bool propagates = check_native_arguments(call.arguments, function, span);
        return {CheckedCall{*native, call.arguments, propagates}, function.result_type};
    }
    throw Diagnostic{DiagnosticCode::UnknownFunction, call.callee};
}

FunctionId BodyChecker::infer_call(std::size_t generic, ArgumentRange arguments, Span use) {
    std::vector<std::optional<ValueType>> types;
    types.reserve(arguments.count);
    for (std::size_t i = 0; i < arguments.count; ++i) {
        types.push_back(pending_.at(function_.arguments.at(arguments.begin + i).value).type);
    }
    return generics_.infer(generic, types, use);
}

BodyChecker::PendingExpr BodyChecker::check_function_call(FunctionId target, ArgumentRange arguments, Span span) {
    const auto& callee = module_.functions.at(target.index);
    const auto effects = check_call_arguments(arguments, callee, span);
    // A slice result may inherit a local borrow from any argument.
    return {CheckedCall{target, arguments, effects.propagates}, callee.result_type,
            effects.borrows_local && std::holds_alternative<ByteSliceType>(callee.result_type)};
}

BodyChecker::ArgumentEffects BodyChecker::check_call_arguments(ArgumentRange arguments, const CheckedFunction& callee, Span span) {
    const auto [begin, count] = arguments;
    if (count != callee.parameters.size()) {
        throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, span};
    }
    const bool returns_slice = std::holds_alternative<ByteSliceType>(callee.result_type);
    const bool returns_slice_record = !returns_slice && storage_shape(callee.result_type, module_).borrows_bytes;
    ArgumentEffects effects;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& argument = function_.arguments.at(begin + i);
        const auto& expected = callee.parameters[i];
        auto& value = pending_.at(argument.value);
        if (const auto* pointer = std::get_if<RecordPtr>(&expected);
            !returns_slice && pointer && value.type == ValueType{pointer->record}) {
            value = borrow_receiver(value, *pointer, function_.expressions.at(argument.value).span);
        }
        effects.borrows_local |= check_argument(argument, expected);
        effects.propagates |= propagates_error(value.node);
        if (returns_slice_record && expected == ValueType{ByteSliceType{}}) {
            check_stored_slice(argument.value);
        }
        if (!returns_slice) pending_.at(argument.value).requires_immediate_use = false;
    }
    return effects;
}

void BodyChecker::check_stored_slice(ExprId value) const {
    const auto* source = &pending_.at(value);
    while (const auto* local = std::get_if<LocalRef>(&source->node)) source = &pending_.at(local->definition);
    if (std::holds_alternative<ParameterRef>(source->node) ||
        std::holds_alternative<StaticBytes>(source->node) ||
        std::holds_alternative<ReadField>(source->node)) {
        return;
    }
    throw Diagnostic{DiagnosticCode::SliceFieldNeedsStableBorrow, slice_origin(value)};
}

bool BodyChecker::check_argument(const Argument& argument, const ValueType& expected) {
    if (argument.name) throw Diagnostic{DiagnosticCode::UnexpectedNamedArgument, *argument.name};
    const auto arg = argument.value;
    const auto& actual = pending_.at(arg).type;
    if (actual ? *actual != expected : !can_infer_from(expected)) {
        throw Diagnostic{DiagnosticCode::ArgumentTypeMismatch, function_.expressions.at(arg).span};
    }
    constrain(arg, expected);
    return pending_.at(arg).borrows_local;
}

bool BodyChecker::check_native_arguments(ArgumentRange arguments, const NativeFunction& function,
                                        Span span) {
    const auto [begin, count] = arguments;
    if (count != function.parameters.size()) {
        throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, span};
    }
    bool propagates = false;
    for (std::size_t i = 0; i < count; ++i) {
        const auto& argument = function_.arguments.at(begin + i);
        if (argument.name) throw Diagnostic{DiagnosticCode::UnexpectedNamedArgument, *argument.name};
        const auto& value = pending_.at(argument.value);
        propagates |= propagates_error(value.node);
        if (const auto* type = std::get_if<NativeValueType>(&function.parameters[i])) {
            check_argument(argument, native_value_type(*type));
            continue;
        }
        if (std::holds_alternative<NativeReadPointer>(function.parameters[i])) {
            check_borrowed_pointer(argument.value);
            continue;
        }
        const auto* vec = value.type ? std::get_if<VecType>(&*value.type) : nullptr;
        const bool byte_vector = vec && vec->element == ScalarType::U8;
        if (std::holds_alternative<ByteSliceType>(function.parameters[i])) {
            if (!byte_vector && value.type != ValueType{ByteSliceType{}}) {
                throw Diagnostic{DiagnosticCode::ArgumentTypeMismatch,
                                 function_.expressions.at(argument.value).span};
            }
            continue;
        }
        if (!byte_vector || !std::holds_alternative<MutableLocalRef>(value.node)) {
            throw Diagnostic{DiagnosticCode::ExpectedMutableByteBuffer,
                             function_.expressions.at(argument.value).span};
        }
    }
    return propagates;
}

void BodyChecker::check_borrowed_pointer(ExprId id) const {
    const auto& value = pending_.at(id);
    const auto* root = &value;
    while (const auto* field = std::get_if<ReadField>(&root->node)) {
        root = &pending_.at(field->receiver);
    }
    const auto* receiver = root->type ? std::get_if<RecordPtr>(&*root->type) : nullptr;
    if (value.type != ValueType{OptionalType{OwnedBytePtr{}}} || !receiver || receiver->writable) {
        throw Diagnostic{DiagnosticCode::ExpectedBorrowedPointer, function_.expressions.at(id).span};
    }
}

BodyChecker::PendingExpr BodyChecker::check_record(const CallExpr& call, RecordType type, Span span) {
    const auto& record = module_.records.at(type.index);
    const auto [begin, count] = call.arguments;
    if (count != record.fields.size()) throw Diagnostic{DiagnosticCode::RecordFieldCountMismatch, span};
    std::vector<bool> initialized(count);
    MakeRecord result;
    result.fields.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& argument = function_.arguments.at(begin + i);
        if (!argument.name) {
            throw Diagnostic{DiagnosticCode::ExpectedNamedField, function_.expressions.at(argument.value).span};
        }
        const auto field = resolve_field(type, *argument.name);
        if (initialized[field]) throw Diagnostic{DiagnosticCode::DuplicateRecordField, *argument.name};
        initialized[field] = true;
        const auto& field_type = record.fields[field].type;
        constrain(argument.value, field_type);
        if (field_type == ValueType{ByteSliceType{}}) check_stored_slice(argument.value);
        result.fields.push_back({field, argument.value});
    }
    return {std::move(result), type};
}

BodyChecker::PendingExpr BodyChecker::check_field(const FieldExpr& field) {
    const auto& object = function_.expressions.at(field.receiver);
    const auto member = source_text(source_, field.name);
    if (const auto* name = std::get_if<NameExpr>(&object.node); name && name->use == NameUse::FieldReceiver &&
        std::holds_alternative<UnitValue>(pending_.at(field.receiver).node)) {
        const auto qualifier = source_text(source_, object.span);
        const auto& constant = module_.constants.at(records_.constants.at(qualifier));
        const auto& members = std::get<CheckedConstantGroup>(constant.value);
        const auto found = std::find_if(members.begin(), members.end(), [&](const auto& entry) {
            return entry.first == member;
        });
        if (found == members.end()) throw Diagnostic{DiagnosticCode::UnknownConstantMember, field.name};
        return std::visit(Overloaded{
            [](const StaticBytes& bytes) -> PendingExpr { return {bytes, ByteSliceType{}}; },
            [](TypedIntegerConstant integer) -> PendingExpr { return {integer.literal, integer.type}; },
        }, found->second);
    }
    const auto& receiver = pending_.at(field.receiver).type;
    const auto* type = receiver ? std::get_if<RecordType>(&*receiver) : nullptr;
    if (receiver) {
        if (const auto* reference = std::get_if<RecordPtr>(&*receiver)) type = &reference->record;
    }
    if (!type) {
        throw Diagnostic{DiagnosticCode::ExpectedRecordReceiver, function_.expressions.at(field.receiver).span};
    }
    const auto& record = module_.records.at(type->index);
    const auto index = resolve_field(*type, field.name);
    const bool propagates = propagates_error(pending_.at(field.receiver).node);
    if (propagates && std::holds_alternative<RecordType>(*receiver) && record.storage.owners != 0) {
        throw Diagnostic{DiagnosticCode::UnreleasedOwner, function_.expressions.at(field.receiver).span};
    }
    return {ReadField{field.receiver, *type, index, propagates}, record.fields[index].type};
}

std::uint32_t BodyChecker::resolve_field(RecordType type, Span name) const {
    const auto& record = module_.records.at(type.index);
    const auto index = record.find_field(source_text(source_, name));
    if (!index) throw Diagnostic{DiagnosticCode::UnknownRecordField, name};
    if (!owns_record(type) && !record.fields[*index].exported) {
        throw Diagnostic{DiagnosticCode::PrivateRecordField, name};
    }
    return *index;
}

BodyChecker::PendingExpr BodyChecker::borrow_receiver(const PendingExpr& receiver, RecordPtr pointer, Span span) const {
    if (receiver.type != ValueType{pointer.record}) {
        throw Diagnostic{DiagnosticCode::ArgumentTypeMismatch, span};
    }
    if (const auto* local = std::get_if<MutableLocalRef>(&receiver.node)) {
        return {BorrowRecord{*local}, pointer, true};
    }
    if (!pointer.writable) {
        if (const auto* local = std::get_if<LocalRef>(&receiver.node)) {
            return {BorrowRecord{*local}, pointer, true};
        }
        if (const auto* parameter = std::get_if<ParameterRef>(&receiver.node)) {
            return {BorrowRecord{*parameter}, pointer, true};
        }
    }
    if (const auto* field = std::get_if<ReadField>(&receiver.node)) {
        const auto* root = &receiver;
        while (const auto* projection = std::get_if<ReadField>(&root->node)) {
            if (pointer.writable &&
                !module_.records.at(projection->record.index).fields.at(projection->index).writable) {
                throw Diagnostic{DiagnosticCode::InvalidMutableReceiver, span};
            }
            root = &pending_.at(projection->receiver);
        }
        const auto* root_pointer = root->type ? std::get_if<RecordPtr>(&*root->type) : nullptr;
        const bool mutable_local = std::holds_alternative<MutableLocalRef>(root->node);
        const bool named = std::holds_alternative<LocalRef>(root->node) ||
                           mutable_local ||
                           std::holds_alternative<ParameterRef>(root->node);
        if (named && (!pointer.writable || mutable_local || (root_pointer && root_pointer->writable))) {
            return {*field, pointer, true};
        }
    }
    throw Diagnostic{pointer.writable ? DiagnosticCode::InvalidMutableReceiver : DiagnosticCode::InvalidSharedReceiver,
                     span};
}

BodyChecker::PendingExpr BodyChecker::check_method(const MethodCall& call, Span span) {
    const auto name = source_text(source_, call.name);
    const auto builtin = find_builtin(BuiltinKind::Method, name);
    auto& receiver = pending_.at(call.receiver);
    const auto& receiver_expr = function_.expressions.at(call.receiver);
    const auto receiver_span = receiver_expr.span;
    const auto args = call.arguments;
    const auto reject_try_arguments = [&] {
        for (std::uint32_t i = 0; i < args.count; ++i) {
            const auto argument = function_.arguments.at(args.begin + i).value;
            if (propagates_error(pending_.at(argument).node)) {
                throw Diagnostic{DiagnosticCode::TryPlacement, function_.expressions.at(argument).span};
            }
        }
    };
    const auto* receiver_name = std::get_if<NameExpr>(&receiver_expr.node);
    if (receiver_name && receiver_name->use == NameUse::MethodReceiver &&
        std::holds_alternative<UnitValue>(receiver.node)) {
        reject_try_arguments();
        return check_qualified_call({receiver_span, call.name, {args.begin + 1, args.count - 1}}, span);
    }
    if (receiver.type) {
        const auto* receiver_ptr = std::get_if<RecordPtr>(&*receiver.type);
        const auto call_method = [&](FunctionId function) {
            const auto& parameters = module_.functions.at(function.index).parameters;
            if (parameters.empty()) throw Diagnostic{DiagnosticCode::InvalidMutableReceiver, receiver_span};
            if (const auto* borrow = std::get_if<RecordPtr>(&parameters.front()); borrow && !receiver_ptr) {
                receiver = borrow_receiver(receiver, *borrow, receiver_span);
            }
            auto result = check_function_call(function, args, call.name);
            result.requires_immediate_use = result.borrows_local;
            return result;
        };
        const auto* type = receiver_ptr ? &receiver_ptr->record : std::get_if<RecordType>(&*receiver.type);
        if (type) {
            const auto& methods = module_.records.at(type->index).methods;
            for (const auto& method : methods) {
                if (name != method.name) continue;
                if (!method.exported && !owns_record(*type) && !can_call_bound_method(*type, method)) continue;
                return call_method(method.function);
            }
            // Private extensions on imported records live only in this module.
            const auto& record = module_.records.at(type->index);
            if (!owns_record(*type) && !record.instance) {
                if (auto group = methods_.find(record.name); group != methods_.end()) {
                    if (auto member = group->second.find(name); member != group->second.end()) {
                        return call_method(member->second);
                    }
                }
            }
            if (const auto method = generics_.find_method(name, *type, generic_scope_)) {
                return call_method(infer_call(*method, args, call.name));
            }
        }
        if (const auto* scalar = std::get_if<ScalarType>(&*receiver.type)) {
            std::optional<FunctionId> selected;
            for (const auto& visible : records_.traits) {
                const auto& trait = module_.traits.at(visible.second);
                for (const auto& implementation : trait.scalars) {
                    if (implementation.receiver != *scalar || !implementation.exported) continue;
                    for (const auto& method : implementation.methods) {
                        if (method.name != name) continue;
                        if (selected && selected->index != method.function.index) {
                            throw Diagnostic{DiagnosticCode::DuplicateTraitMethod, call.name};
                        }
                        selected = method.function;
                    }
                }
            }
            if (selected) return call_method(*selected);
            const auto owner = scalar_primitive(*scalar).name;
            if (const auto group = methods_.find(owner); group != methods_.end()) {
                if (const auto member = group->second.find(name); member != group->second.end()) {
                    return call_method(member->second);
                }
            }
            if (const auto method = generics_.find_method(name, *scalar, generic_scope_)) {
                return call_method(infer_call(*method, args, call.name));
            }
        }
        const auto fallback = names_.find(name);
        if (fallback != names_.end()) {
            const auto& callee = module_.functions.at(fallback->second.index);
            if (!callee.parameters.empty()) {
                const auto& first = callee.parameters.front();
                const ValueType byte_slice = ByteSliceType{};
                const bool slice_receiver = !builtin && receiver.type == byte_slice && first == byte_slice;
                const auto* pointer = std::get_if<RecordPtr>(&first);
                const bool record_receiver = pointer && (!pointer->writable || !builtin) && callee.result_type != byte_slice &&
                    (receiver.type == ValueType{pointer->record} || receiver.type == first);
                if (slice_receiver || record_receiver) {
                    return check_function_call(fallback->second, args, call.name);
                }
            }
        }
    }
    reject_try_arguments();
    if (builtin == Builtin::BorrowHeapSlice) {
        if (args.count != 2) throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, call.name};
        check_borrowed_pointer(call.receiver);
        const auto& length = function_.arguments.at(args.begin + 1);
        check_argument(length, ScalarType::USize);
        return {BorrowHeapSlice{call.receiver, length.value}, ByteSliceType{}};
    }
    if (builtin == Builtin::ReplaceRecord) {
        if (args.count != 2) throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, call.name};
        if (const auto* record = receiver.type ? std::get_if<RecordType>(&*receiver.type) : nullptr) {
            receiver = borrow_receiver(receiver, RecordPtr{*record, true}, receiver_span);
        }
        const auto* pointer = receiver.type ? std::get_if<RecordPtr>(&*receiver.type) : nullptr;
        if (!pointer || !pointer->writable) {
            throw Diagnostic{DiagnosticCode::ExpectedWritableRecord, receiver_span};
        }
        if (storage_shape(pointer->record, module_).borrows_bytes) {
            throw Diagnostic{DiagnosticCode::BorrowedRecordReplacement, receiver_span};
        }
        const auto& replacement = function_.arguments.at(args.begin + 1);
        check_argument(replacement, pointer->record);
        return {ReplaceRecord{call.receiver, replacement.value}, pointer->record};
    }
    if (builtin == Builtin::StoreByte || builtin == Builtin::CopyBytes) {
        const auto arity = builtin == Builtin::StoreByte ? 3u : 5u;
        if (args.count != arity) throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, call.name};
        const auto address = OptionalType{OwnedBytePtr{}};
        if (receiver.type != ValueType{address}) {
            throw Diagnostic{DiagnosticCode::ExpectedOwnedByteStorage, receiver_span};
        }
        const auto& offset = function_.arguments.at(args.begin + 1);
        check_argument(offset, ScalarType::USize);
        if (builtin == Builtin::CopyBytes) {
            const auto& source = function_.arguments.at(args.begin + 2);
            const auto& begin = function_.arguments.at(args.begin + 3);
            const auto& count = function_.arguments.at(args.begin + 4);
            check_argument(source, ByteSliceType{});
            check_argument(begin, ScalarType::USize);
            check_argument(count, ScalarType::USize);
            if (simple_offset(pending_.at(begin.value).node) && simple_offset(pending_.at(count.value).node)) {
                pending_.at(source.value).requires_immediate_use = false;
            }
            return {CopyBytes{call.receiver, offset.value, source.value, begin.value, count.value}, address};
        }
        const auto& byte = function_.arguments.at(args.begin + 2);
        check_argument(byte, ScalarType::U8);
        return {StoreByte{call.receiver, offset.value, byte.value}, address};
    }
    if (args.count != 1) throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, call.name};
    if (builtin == Builtin::SliceLen) {
        if (!receiver.type || !std::holds_alternative<ByteSliceType>(*receiver.type)) {
            throw Diagnostic{DiagnosticCode::ExpectedSliceReceiver, receiver_span};
        }
        receiver.requires_immediate_use = false;
        return {SliceLength{call.receiver}, ScalarType::USize};
    }
    if (builtin == Builtin::BorrowSlice) {
        const auto* vec = receiver.type ? std::get_if<VecType>(&*receiver.type) : nullptr;
        const auto* mutable_owner = std::get_if<MutableLocalRef>(&receiver.node);
        if (vec && vec->element != ScalarType::U8) {
            throw Diagnostic{DiagnosticCode::ExpectedByteVec, receiver_span};
        }
        if (!vec || (!mutable_owner && !std::holds_alternative<LocalRef>(receiver.node))) {
            throw Diagnostic{DiagnosticCode::ExpectedLocalVec, receiver_span};
        }
        if (mutable_owner) {
            return {BorrowByteVec{*mutable_owner, vec->length}, ByteSliceType{}, true, true};
        }
        return {BorrowByteVec{call.receiver, vec->length}, ByteSliceType{}, true};
    }
    if (builtin != Builtin::WidenU16 && builtin != Builtin::WidenUSize) {
        throw Diagnostic{DiagnosticCode::UnknownMethod, call.name};
    }
    const auto from = receiver.type.value_or(ScalarType::U16);
    const auto target = builtin == Builtin::WidenU16 ? ScalarType::U16 : ScalarType::USize;
    if (from != ScalarType::Bool || target != ScalarType::USize) {
        expect_unsigned_integer(call.receiver, from);
    }
    if (builtin == Builtin::WidenU16 && scalar_primitive(std::get<ScalarType>(from)).bits > scalar_primitive(ScalarType::U16).bits) {
        throw Diagnostic{DiagnosticCode::InvalidWidenU16Operand, receiver_span};
    }
    constrain(call.receiver, from);
    return {Widen{call.receiver}, target};
}

BodyChecker::PendingExpr BodyChecker::check_generic_call(const GenericCall& call, Span span) {
    const auto name = source_text(source_, call.callee);
    if (find_builtin(BuiltinKind::Type, name) != Builtin::VecType) {
        if (find_binding(name)) throw Diagnostic{DiagnosticCode::NotCallable, call.callee};
        if (records_.templates.count(name)) {
            const auto type = record_instance(ast_, name, call.generic_arguments, records_, types_);
            if (!type) throw Diagnostic{DiagnosticCode::UnsupportedGenericArgumentType, span};
            return check_record({call.callee, call.arguments}, *type, span);
        }
        if (const auto storage = find_builtin(BuiltinKind::Function, name);
            storage && !generics_.find(name, generic_scope_)) {
            return check_record_storage(call, *storage, span);
        }
        return check_function_call(
            generics_.specialize(ast_, records_, call, span, types_, generic_scope_), call.arguments, span);
    }
    const auto vec = bind_vec_type(ast_, call.generic_arguments, span, types_);
    const auto [begin, count] = call.arguments;
    if (count != vec.length) {
        throw Diagnostic{DiagnosticCode::VecElementCountMismatch, span};
    }
    for (std::size_t i = 0; i < count; ++i) {
        const auto& argument = function_.arguments.at(begin + i);
        if (argument.name) throw Diagnostic{DiagnosticCode::UnexpectedNamedArgument, *argument.name};
        const auto id = argument.value;
        if (const auto type = pending_.at(id).type; type && *type != vec.element) {
            throw Diagnostic{DiagnosticCode::VecElementTypeMismatch, function_.expressions.at(id).span, vec.element};
        }
        constrain(id, vec.element);
    }
    return {MakeFixedVec{call.arguments}, vec};
}

BodyChecker::PendingExpr BodyChecker::check_record_storage(const GenericCall& call, Builtin operation, Span span) {
    if (call.generic_arguments.size() != 1) throw Diagnostic{DiagnosticCode::GenericArgumentCountMismatch, span};
    const auto type = call.generic_arguments.front();
    const auto record = named_record(ast_, type, records_, types_);
    const auto storable = [&](const auto& self, const ValueType& value) -> bool {
        if (const auto* candidate = std::get_if<RecordType>(&value)) {
            const bool imported = !module_.owns_record_declaration(*candidate);
            const auto& fields = module_.records[candidate->index].fields;
            return std::all_of(fields.begin(), fields.end(), [&](const RecordField& field) {
                return (!imported || field.exported) && self(self, field.type);
            });
        }
        if (const auto* candidate = std::get_if<VariantType>(&value)) {
            const auto& variant = module_.variants[candidate->index];
            return !variant.compact_payload() && std::all_of(variant.cases.begin(), variant.cases.end(),
                [&](const VariantCase& item) { return !item.payload || self(self, *item.payload); });
        }
        return is_integer(value);
    };
    if (!record || module_.records[record->index].storage.owners || !storable(storable, *record)) {
        throw Diagnostic{DiagnosticCode::ExpectedPlainStorageRecord, ast_.type_syntax.at(type.index).span};
    }

    const auto [begin, count] = call.arguments;
    const bool view = operation == Builtin::RecordBytes;
    if (count != (view ? 1u : 2u)) throw Diagnostic{DiagnosticCode::ArgumentCountMismatch, span};
    const auto& data = function_.arguments.at(begin);
    if (view) {
        check_argument(data, *record);
        return {RecordBytes{data.value}, ByteSliceType{}, true, true};
    }

    check_argument(data, ByteSliceType{});
    const auto& index = function_.arguments.at(begin + 1);
    check_argument(index, ScalarType::USize);
    if (simple_offset(pending_.at(index.value).node)) pending_.at(data.value).requires_immediate_use = false;
    const auto result = operation == Builtin::RecordAt ? ValueType{*record} : ValueType{OptionalType{*record}};
    return {ReadRecord{data.value, index.value}, result};
}

BodyChecker::PendingExpr BodyChecker::check_index(const IndexExpr& index) {
    const auto array_type = pending_.at(index.array).type;
    const auto* vec = array_type ? std::get_if<VecType>(&*array_type) : nullptr;
    if (!vec && array_type != ValueType{ByteSliceType{}}) {
        throw Diagnostic{DiagnosticCode::ExpectedVector, function_.expressions.at(index.array).span};
    }
    const auto index_type = pending_.at(index.index).type;
    expect_unsigned_integer(index.index, index_type);
    constrain(index.index, index_type.value_or(ScalarType::U16));
    if (simple_offset(pending_.at(index.index).node)) pending_.at(index.array).requires_immediate_use = false;
    return {index, vec ? vec->element : ScalarType::U8};
}

void BodyChecker::constrain(ExprId id, const ValueType& type) {
    auto& expr = pending_.at(id);
    const auto span = function_.expressions.at(id).span;
    if (std::holds_alternative<UnitType>(type) && expr.type != type) {
        throw Diagnostic{DiagnosticCode::ExpectedVoid, span};
    }
    if (expr.type) {
        if (*expr.type != type) {
            throw Diagnostic{DiagnosticCode::OperandTypeMismatch, span};
        }
        return;
    }
    if (const auto* match = std::get_if<MatchExpr>(&expr.node)) {
        constrain_match(*match, type);
    } else if (const auto* value = std::get_if<TaggedValue>(&expr.node)) {
        if (value->family == TaggedFamily::Result) {
            const auto* result = std::get_if<ResultType>(&type);
            if (!result) throw Diagnostic{DiagnosticCode::ExpectedResultType, span};
            const auto payload = value->case_index == result_case_index(ResultCase::Ok)
                ? success_type(*result) : aggregate_value_type(result->error);
            constrain(*value->payload, payload);
        } else {
            const auto* optional = std::get_if<OptionalType>(&type);
            if (!optional) throw Diagnostic{DiagnosticCode::ExpectedOptionalType, span};
            if (value->payload) constrain(*value->payload, optional_payload_type(*optional));
        }
    } else if (!std::holds_alternative<ScalarType>(type)) {
        throw Diagnostic{DiagnosticCode::OperandTypeMismatch, span};
    } else if (auto* constant = std::get_if<FloatConstant>(&expr.node)) {
        const auto scalar = std::get<ScalarType>(type);
        if (scalar_primitive(scalar).kind != ScalarKind::Float) throw Diagnostic{DiagnosticCode::ExpectedFloatType, span};
        const auto literal = std::get<NumberLiteral>(function_.expressions.at(id).node);
        const auto digits = source_text(source_, literal.magnitude);
        constant->value = scalar == ScalarType::F32 ? parse_decimal<float>(digits, literal.negative, span, scalar)
                                                  : parse_decimal<double>(digits, literal.negative, span, scalar);
    } else if (type == ScalarType::Bool) {
        throw Diagnostic{DiagnosticCode::IntegerUsedAsBoolean, span};
    } else if (const auto* constant = std::get_if<IntegerConstant>(&expr.node)) {
        const auto scalar = std::get<ScalarType>(type);
        if (!is_integer(type)) throw Diagnostic{DiagnosticCode::ExpectedIntegerOperand, span};
        if (!fits_integer_literal(scalar, constant->value, constant->negative)) {
            throw Diagnostic{DiagnosticCode::IntegerOutOfRange, span, scalar};
        }
    } else if (const auto* negate = std::get_if<Negate>(&expr.node)) {
        check_negate(negate->operand, type);
        constrain(negate->operand, type);
    } else {
        const auto& binary = std::get<BinaryExpr>(expr.node);
        check_numeric_operand(binary.left, type, binary.op);
        constrain(binary.left, type);
        if (binary.op != BinaryOp::ShiftLeft) constrain(binary.right, type);
    }
    expr.type = type;
}

void BodyChecker::expect_unsigned_integer(ExprId id, const std::optional<ValueType>& type) const {
    if (type && !is_unsigned_integer(*type)) {
        throw Diagnostic{DiagnosticCode::ExpectedUnsignedInteger, function_.expressions.at(id).span};
    }
}

void BodyChecker::check_numeric_operand(ExprId id, const std::optional<ValueType>& type, BinaryOp op) const {
    if (op == BinaryOp::ShiftLeft) return expect_unsigned_integer(id, type);
    if (!type) return;
    const bool floating = accepts_float(op);
    if (floating ? !is_number(*type) : !is_integer(*type)) {
        throw Diagnostic{floating ? DiagnosticCode::ExpectedNumericOperand : DiagnosticCode::ExpectedIntegerOperand,
                         function_.expressions.at(id).span};
    }
}

void BodyChecker::check_negate(ExprId operand, const ValueType& type) const {
    const auto* scalar = std::get_if<ScalarType>(&type);
    if (!scalar || !is_number(type) || is_unsigned_integer(type)) {
        throw Diagnostic{DiagnosticCode::ExpectedSignedOrFloat, function_.expressions.at(operand).span};
    }
}

}  // namespace zen::sema_detail
