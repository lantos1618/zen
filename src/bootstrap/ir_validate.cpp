#include "ir.hpp"

#include "diagnostic.hpp"
#include "overloaded.hpp"

#include <cmath>

namespace zen {

void IrModule::Function::validate(const IrModule& module) const {
    if (!is_ascii_identifier(name)) fail_internal(InternalErrorCode::InvalidFunctionName);
    if (!entry) return;
    RegisterTypes registers(register_count);
    for (std::size_t i = 0; i < parameters.size(); ++i) {
        registers[i] = RegisterState{parameters[i]};
    }
    validate_region(module, *entry, result_type, registers);
}

const IrModule::RegisterState& IrModule::Function::register_state(
    Reg reg, const RegisterTypes& registers) {
    const auto& state = registers.at(reg.id);
    if (!state) fail_internal(InternalErrorCode::UndefinedRegister);
    return *state;
}

ValueType IrModule::Function::value_type(const Value& value, const RegisterTypes& registers) {
    if (std::holds_alternative<UnitValue>(value)) return UnitType{};
    if (const auto* reg = std::get_if<Reg>(&value)) {
        const auto& state = register_state(*reg, registers);
        if (state.writable) fail_internal(InternalErrorCode::InvalidMutableLocal);
        return state.type;
    }
    if (const auto* fp = std::get_if<FloatImmediate>(&value)) {
        if (scalar_primitive(fp->type).kind != ScalarKind::Float || !std::isfinite(fp->value) ||
            (fp->type == ScalarType::F32 && static_cast<double>(static_cast<float>(fp->value)) != fp->value)) {
            fail_internal(InternalErrorCode::ConstantOutOfRange);
        }
        return fp->type;
    }
    const auto& constant = std::get<Constant>(value);
    if (scalar_primitive(constant.type).kind == ScalarKind::Float ||
        !fits_integer_literal(constant.type, constant.value, constant.negative)) {
        fail_internal(InternalErrorCode::ConstantOutOfRange);
    }
    return constant.type;
}

void IrModule::Function::release_steps(const Steps& steps, RegisterTypes& registers) {
    for (const auto& step : steps) {
        if (const auto* instruction = std::get_if<Instruction>(&step.node)) {
            registers[instruction->dest.id].reset();
        } else if (const auto* guard = std::get_if<GuardReturn>(&step.node)) {
            const auto* tagged = std::get_if<TaggedCondition>(&guard->condition);
            if (tagged && tagged->second) registers[tagged->second->reg.id].reset();
        }
    }
}

bool IrModule::Function::valid_buffer(VecBufferRef buffer, const RegisterTypes& registers, bool writable) {
    const auto& state = register_state(buffer.storage, registers);
    return (!writable || state.writable) && state.type == ValueType{buffer.type};
}

void IrModule::Function::validate_region(const IrModule& module, const Region& region,
                                         const ValueType& result, RegisterTypes& registers) const {
    validate_steps(module, region.body, registers);
    if (value_type(region.result, registers) != result) {
        fail_internal(InternalErrorCode::InvalidRegionResult);
    }
    release_steps(region.body, registers);
}

void IrModule::Function::validate_steps(const IrModule& module, const Steps& steps,
                                        RegisterTypes& registers) const {
    for (const auto& step : steps) {
        std::visit(Overloaded{
            [&](const Instruction& instruction) { validate_instruction(module, instruction, registers); },
            [&](const SetLocal& assignment) {
                const auto& state = register_state(assignment.local, registers);
                if (!state.writable || state.type != value_type(assignment.value, registers)) {
                    fail_internal(InternalErrorCode::InvalidMutableLocal);
                }
            },
            [&](const GuardReturn& guard) {
                if (const auto* tagged = std::get_if<TaggedCondition>(&guard.condition)) {
                    const auto count = tagged_case_count(tagged->subject_type, module.variants_);
                    if (!tagged->second_case || tagged->second_case != guard_fallback(count, tagged->first_case)) {
                        fail_internal(InternalErrorCode::InvalidTaggedValue);
                    }
                    const auto payload = tagged_payload(tagged->subject_type, module.variants_, *tagged->second_case);
                    const auto continuation = tagged->second ? std::optional{tagged->second->type} : std::nullopt;
                    if (payload != continuation) fail_internal(InternalErrorCode::InvalidTaggedValue);
                    validate_tagged_arm(module, *tagged, true, guard.when_true, result_type, registers);
                    if (tagged->second) {
                        auto& slot = registers.at(tagged->second->reg.id);
                        if (slot || (tagged->first && tagged->first->reg.id == tagged->second->reg.id)) {
                            fail_internal(InternalErrorCode::DuplicateRegister);
                        }
                        slot = RegisterState{tagged->second->type};
                    }
                    return;
                }
                if (value_type(std::get<Value>(guard.condition), registers) != ScalarType::Bool) {
                    fail_internal(InternalErrorCode::InvalidChoiceCondition);
                }
                validate_region(module, guard.when_true, result_type, registers);
            },
            [&](const TrapIf& trap) {
                if (value_type(trap.condition, registers) != ScalarType::Bool) {
                    fail_internal(InternalErrorCode::InvalidTrapCondition);
                }
            },
            [&](const Loop& loop) {
                validate_region(module, loop.condition, ScalarType::Bool, registers);
                validate_steps(module, loop.body, registers);
                release_steps(loop.body, registers);
            },
        }, step.node);
    }
}

void IrModule::Function::validate_tagged_arm(const IrModule& module, const TaggedCondition& condition,
                                             bool first_case, const Region& region, const ValueType& result,
                                             RegisterTypes& registers, std::optional<Reg> destination) const {
    const auto subject = value_type(condition.subject, registers);
    const auto count = tagged_case_count(subject, module.variants_);
    if (subject != condition.subject_type || condition.first_case >= count ||
        (condition.second_case && (*condition.second_case >= count || *condition.second_case == condition.first_case))) {
        fail_internal(InternalErrorCode::InvalidTaggedValue);
    }
    const auto& binding = first_case ? condition.first : condition.second;
    const auto index = first_case ? std::optional{condition.first_case} : condition.second_case;
    const auto expected = index ? tagged_payload(subject, module.variants_, *index) : std::nullopt;
    if (binding && (expected != std::optional{binding->type} ||
                    (destination && binding->reg.id == destination->id))) {
        fail_internal(InternalErrorCode::InvalidTaggedValue);
    }
    if (binding) {
        auto& slot = registers.at(binding->reg.id);
        if (slot) fail_internal(InternalErrorCode::DuplicateRegister);
        slot = RegisterState{binding->type};
    }
    validate_region(module, region, result, registers);
    if (binding) registers.at(binding->reg.id).reset();
}

void IrModule::Function::validate_call(const IrModule& module, const Call& call, const ValueType& result,
                                       const RegisterTypes& registers) {
    const auto matches_value = [&](const ValueOrBuffer& argument, const ValueType& expected) {
        const auto* value = std::get_if<Value>(&argument);
        return value && value_type(*value, registers) == expected;
    };
    const auto matches_native = [&](const ValueOrBuffer& argument, const NativeParameter& parameter) {
        const auto* buffer = std::get_if<VecBufferRef>(&argument);
        return std::visit(Overloaded{
            [&](const NativeValueType& type) { return matches_value(argument, native_value_type(type)); },
            [&](NativeReadPointer) {
                return matches_value(argument, OptionalType{OwnedBytePtr{}});
            },
            [&](ByteSliceType type) {
                return buffer ? buffer->type.element == ScalarType::U8 && valid_buffer(*buffer, registers, false)
                              : matches_value(argument, type);
            },
            [&](NativeWriteBuffer) {
                return buffer && buffer->type.element == ScalarType::U8 && valid_buffer(*buffer, registers, true);
            },
        }, parameter);
    };
    const auto validate_callee = [&](const auto& callee, const auto& matches_argument) {
        if (result != callee.result_type || call.arguments.size() != callee.parameters.size()) {
            fail_internal(InternalErrorCode::InvalidCallSignature);
        }
        for (std::size_t i = 0; i < call.arguments.size(); ++i) {
            if (!matches_argument(call.arguments[i], callee.parameters[i])) {
                fail_internal(InternalErrorCode::InvalidCallArgument);
            }
        }
    };
    std::visit(Overloaded{
        [&](FunctionId id) { validate_callee(module.functions_.at(id.index), matches_value); },
        [&](NativeFunctionId id) { validate_callee(module.natives_.at(id.index), matches_native); },
    }, call.callee);
}

void IrModule::Function::validate_instruction(const IrModule& module, const Instruction& instruction,
                                              RegisterTypes& registers) const {
    const auto value_type = [&](const Value& value) {
        return Function::value_type(value, registers);
    };
    const auto valid_array = [&](const ValueOrBuffer& array, const ValueType& expected) {
        return std::visit(Overloaded{
            [&](const Value& value) {
                return value_type(value) == expected;
            },
            [&](VecBufferRef buffer) {
                return expected == ValueType{buffer.type} && valid_buffer(buffer, registers, true);
            },
        }, array);
    };
    std::visit(Overloaded{
        [&](const InitLocal& local) {
            if ((!std::holds_alternative<ScalarType>(instruction.type) &&
                 !std::holds_alternative<VecType>(instruction.type) &&
                 !std::holds_alternative<RecordType>(instruction.type)) ||
                instruction.type != value_type(local.value)) {
                fail_internal(InternalErrorCode::InvalidMutableLocal);
            }
        },
        [&](const ReadLocal& local) {
            const auto& state = register_state(local.local, registers);
            if (!state.writable || state.type != instruction.type) {
                fail_internal(InternalErrorCode::InvalidMutableLocal);
            }
        },
        [&](BorrowLocal borrow) {
            const auto& state = register_state(borrow.local, registers);
            const auto* record = std::get_if<RecordType>(&state.type);
            const auto* pointer = std::get_if<RecordPtr>(&instruction.type);
            if (!record || !pointer || *record != pointer->record || (pointer->writable && !state.writable)) {
                fail_internal(InternalErrorCode::InvalidMutableLocal);
            }
        },
        [&](const Binary& op) {
            const auto left = value_type(op.left);
            const auto right = value_type(op.right);
            if (left != op.operand_type) fail_internal(InternalErrorCode::InvalidBinaryTypes);
            if (op.op == BinaryOp::And && left == ScalarType::Bool &&
                right == ScalarType::Bool && instruction.type == ScalarType::Bool) return;
            if (is_equality(op.op)) {
                const bool same_scalar_type = std::holds_alternative<ScalarType>(left) &&
                                              left == right;
                if (!same_scalar_type || instruction.type != ScalarType::Bool) {
                    fail_internal(InternalErrorCode::InvalidEqualityTypes);
                }
                return;
            }

            const bool numeric_operands = op.op == BinaryOp::ShiftLeft
                ? is_unsigned_integer(left) && is_unsigned_integer(right)
                : accepts_float(op.op) ? is_number(left) && is_number(right) : is_integer(left) && is_integer(right);
            const bool compatible_widths = left == right || op.op == BinaryOp::ShiftLeft;
            const bool valid_result = op.op == BinaryOp::LessThan
                ? instruction.type == ScalarType::Bool : instruction.type == left;
            if (!numeric_operands || !compatible_widths || !valid_result) {
                fail_internal(InternalErrorCode::InvalidBinaryTypes);
            }
        },
        [&](const UnaryNegation& negate) {
            const auto type = value_type(negate.operand);
            if (type != instruction.type || !is_number(type) || is_unsigned_integer(type)) {
                fail_internal(InternalErrorCode::InvalidBinaryTypes);
            }
        },
        [&](const ZeroExtend& extend) {
            const auto from = value_type(extend.from);
            if (from == ScalarType::Bool && instruction.type == ScalarType::USize) return;
            if (!is_unsigned_integer(from) || !is_unsigned_integer(instruction.type) ||
                scalar_primitive(std::get<ScalarType>(from)).bits >
                    scalar_primitive(std::get<ScalarType>(instruction.type)).bits) {
                fail_internal(InternalErrorCode::InvalidZeroExtension);
            }
        },
        [&](const Select& select) {
            const auto& choice = choices.at(select.index);
            if (const auto* tagged = std::get_if<TaggedCondition>(&choice.condition)) {
                validate_tagged_arm(module, *tagged, true, choice.when_true, instruction.type, registers, instruction.dest);
                validate_tagged_arm(module, *tagged, false, choice.when_false, instruction.type, registers, instruction.dest);
                return;
            }
            if (value_type(std::get<Value>(choice.condition)) != ScalarType::Bool) {
                fail_internal(InternalErrorCode::InvalidChoiceCondition);
            }
            validate_region(module, choice.when_true, instruction.type, registers);
            validate_region(module, choice.when_false, instruction.type, registers);
        },
        [&](const MakeTagged& value) {
            if (value.case_index >= tagged_case_count(instruction.type, module.variants_)) {
                fail_internal(InternalErrorCode::InvalidTaggedValue);
            }
            const auto expected = tagged_payload(instruction.type, module.variants_, value.case_index);
            const auto actual = value.payload ? std::optional{value_type(*value.payload)} : std::nullopt;
            if (actual != expected) {
                fail_internal(InternalErrorCode::InvalidTaggedValue);
            }
        },
        [&](const MakeRecord& value) {
            const auto* type = std::get_if<RecordType>(&instruction.type);
            if (!type) fail_internal(InternalErrorCode::InvalidRecord);
            const auto& definition = module.records_.at(type->index);
            if (value.fields.size() != definition.fields.size()) {
                fail_internal(InternalErrorCode::InvalidRecord);
            }
            for (std::size_t i = 0; i < value.fields.size(); ++i) {
                if (value_type(value.fields[i]) != definition.fields[i].type) {
                    fail_internal(InternalErrorCode::InvalidRecord);
                }
            }
        },
        [&](const ReadField& field) {
            const auto& definition = module.records_.at(field.type.index);
            const auto receiver = value_type(field.receiver);
            const auto* pointer = std::get_if<RecordPtr>(&receiver);
            const bool matches = field.indirect ? pointer && pointer->record == field.type
                                                : receiver == ValueType{field.type};
            if (!matches || field.index >= definition.fields.size()) {
                fail_internal(InternalErrorCode::InvalidRecord);
            }
            const auto& member = definition.fields[field.index];
            const auto* borrow = std::get_if<RecordPtr>(&instruction.type);
            const bool result_matches = borrow ? member.type == ValueType{borrow->record}
                                               : instruction.type == member.type;
            const bool writable = !borrow || !borrow->writable ||
                                  (pointer && pointer->writable && member.writable);
            if (!result_matches || !writable) {
                fail_internal(InternalErrorCode::InvalidRecord);
            }
        },
        [&](ReplaceRecord replace) {
            const auto receiver = value_type(replace.receiver);
            const auto* pointer = std::get_if<RecordPtr>(&receiver);
            if (!pointer || !pointer->writable || instruction.type != ValueType{pointer->record} ||
                value_type(replace.value) != instruction.type) {
                fail_internal(InternalErrorCode::InvalidRecordReplace);
            }
        },
        [&](const MakeVec& vec) {
            const auto* type = std::get_if<VecType>(&instruction.type);
            if (!type || type->length != vec.elements.size()) {
                fail_internal(InternalErrorCode::InvalidVectorLength);
            }
            for (const auto& element : vec.elements) {
                if (value_type(element) != type->element) {
                    fail_internal(InternalErrorCode::InvalidVectorElement);
                }
            }
        },
        [&](const StaticBytes&) {
            if (!std::holds_alternative<ByteSliceType>(instruction.type)) {
                fail_internal(InternalErrorCode::InvalidStaticByteSlice);
            }
        },
        [&](const Borrow& borrow) {
            if (!valid_array(borrow.array, VecType{ScalarType::U8, borrow.length}) ||
                !std::holds_alternative<ByteSliceType>(instruction.type)) {
                fail_internal(InternalErrorCode::InvalidVectorBorrow);
            }
        },
        [&](const MakeSlice& slice) {
            if (value_type(slice.address) != ValueType{OptionalType{OwnedBytePtr{}}} ||
                value_type(slice.length) != ScalarType::USize ||
                !std::holds_alternative<ByteSliceType>(instruction.type)) {
                fail_internal(InternalErrorCode::InvalidSliceConstruction);
            }
        },
        [&](const StoreByte& store) {
            const ValueType address = OptionalType{OwnedBytePtr{}};
            if (value_type(store.address) != address || instruction.type != address ||
                value_type(store.offset) != ScalarType::USize || value_type(store.byte) != ScalarType::U8) {
                fail_internal(InternalErrorCode::InvalidByteStore);
            }
        },
        [&](const CopyBytes& copy) {
            const ValueType address = OptionalType{OwnedBytePtr{}};
            if (value_type(copy.destination) != address || instruction.type != address ||
                value_type(copy.source) != ValueType{ByteSliceType{}} ||
                value_type(copy.offset) != ScalarType::USize || value_type(copy.begin) != ScalarType::USize ||
                value_type(copy.count) != ScalarType::USize) {
                fail_internal(InternalErrorCode::InvalidByteCopy);
            }
        },
        [&](const RecordBytes& view) {
            if (!std::holds_alternative<RecordType>(value_type(view.value)) || instruction.type != ValueType{ByteSliceType{}}) {
                fail_internal(InternalErrorCode::InvalidRecordStorage);
            }
        },
        [&](const ReadRecord& read) {
            const auto* result = std::get_if<OptionalType>(&instruction.type);
            const bool record = std::holds_alternative<RecordType>(instruction.type) ||
                                (result && std::holds_alternative<RecordType>(result->payload));
            if (!record ||
                value_type(read.bytes) != ValueType{ByteSliceType{}} || value_type(read.index) != ScalarType::USize) {
                fail_internal(InternalErrorCode::InvalidRecordStorage);
            }
        },
        [&](const SliceLen& length) {
            if (!std::holds_alternative<ByteSliceType>(value_type(length.slice)) ||
                instruction.type != ScalarType::USize) {
                fail_internal(InternalErrorCode::InvalidSliceLength);
            }
        },
        [&](const Index& index) {
            const auto type = value_type(index.index);
            const auto* element = std::get_if<ScalarType>(&instruction.type);
            if (!element || (!index.length && *element != ScalarType::U8) ||
                !is_unsigned_integer(type) || type != index.index_type) {
                fail_internal(InternalErrorCode::InvalidIndex);
            }
            const auto array = index.length ? ValueType{VecType{*element, *index.length}} : ValueType{ByteSliceType{}};
            if (!valid_array(index.array, array)) {
                fail_internal(InternalErrorCode::InvalidIndex);
            }
        },
        [&](const Call& call) {
            validate_call(module, call, instruction.type, registers);
        },
    }, instruction.node);
    auto& destination = registers.at(instruction.dest.id);
    if (destination) fail_internal(InternalErrorCode::DuplicateRegister);
    destination = RegisterState{instruction.type, std::holds_alternative<InitLocal>(instruction.node)};
}

}
