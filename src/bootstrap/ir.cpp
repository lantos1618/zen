#include "ir.hpp"

#include "diagnostic.hpp"
#include "overloaded.hpp"

#include <utility>
#include <variant>

namespace zen {

IrModule::Value IrModule::Function::emit_value(Steps& steps, ValueType type, Operation operation) {
    const Reg dest{register_count++};
    steps.push_back({Instruction{dest, std::move(type), std::move(operation)}});
    return dest;
}

IrModule::Value IrModule::Function::lower_integer_division(Steps& steps, const Binary& op) {
    const auto type = op.operand_type;
    const Constant zero{type, 0};
    const auto equal = [&](const Value& value, Constant expected) -> Value {
        if (const auto* constant = std::get_if<Constant>(&value)) {
            const bool matches = constant->value == expected.value &&
                                 (expected.value == 0 || constant->negative == expected.negative);
            return Constant{ScalarType::Bool, matches};
        }
        return emit_value(steps, ScalarType::Bool, Binary{BinaryOp::Equal, value, expected, type});
    };
    const auto both = [&](const Value& left, const Value& right) -> Value {
        if (const auto* known = std::get_if<Constant>(&left)) return known->value ? right : left;
        if (const auto* known = std::get_if<Constant>(&right)) return known->value ? left : right;
        return emit_value(steps, ScalarType::Bool, Binary{BinaryOp::And, left, right, ScalarType::Bool});
    };
    const auto trap_if = [&](const Value& condition, TrapReason reason) {
        const auto* known = std::get_if<Constant>(&condition);
        if (known && !known->value) return false;
        steps.push_back({TrapIf{condition, reason}});
        return known != nullptr;
    };

    if (trap_if(equal(op.right, zero), TrapReason::DivisionByZero)) return zero;
    const auto& primitive = scalar_primitive(type);
    if (primitive.kind == ScalarKind::Signed) {
        const auto min_magnitude = std::uint64_t{1} << (primitive.bits - 1);
        const auto is_min = equal(op.left, Constant{type, min_magnitude, true});
        const auto is_minus_one = equal(op.right, Constant{type, 1, true});
        const auto overflow = both(is_min, is_minus_one);
        if (op.op == BinaryOp::Divide) {
            if (trap_if(overflow, TrapReason::IntegerOverflow)) return zero;
        } else if (const auto* known = std::get_if<Constant>(&overflow)) {
            if (known->value) return zero;
        } else {
            Choice choice{overflow, {{}, zero}, {}};
            choice.when_false.result = emit_value(choice.when_false.body, type, op);
            const auto index = choices.size();
            choices.push_back(std::move(choice));
            return emit_value(steps, type, Select{index});
        }
    }
    return emit_value(steps, type, op);
}

IrModule::Function IrModule::Function::lower(const CheckedFunction& fn, const CheckedModule& module) {
    Function ir{fn.name, fn.exported, fn.is_specialization, fn.parameters, fn.result_type,
                {}, {}, fn.parameters.size()};
    if (!fn.tail) return ir;
    std::vector<std::optional<Value>> locals(fn.expressions.size());
    std::vector<std::optional<Reg>> mutable_locals(fn.mutable_local_count);
    const auto lower_binding = [&](const TaggedArm& arm) -> std::optional<TaggedBinding> {
        if (!arm.binding) return std::nullopt;
        const Reg reg{ir.register_count++};
        locals.at(*arm.binding) = reg;
        return TaggedBinding{reg, fn.expressions.at(*arm.binding).type};
    };
    const auto buffer_ref = [&](ExprId id) -> std::optional<VecBufferRef> {
        const auto& expr = fn.expressions.at(id);
        const auto* vec = std::get_if<VecType>(&expr.type);
        const auto* local = std::get_if<MutableLocalRef>(&expr.node);
        if (!vec || !local) return std::nullopt;
        return VecBufferRef{mutable_locals.at(local->index).value(), *vec};
    };
    const auto lower_expr = [&](auto&& self, ExprId id, Steps& steps) -> Value {
        const auto& expr = fn.expressions.at(id);
        const auto emit = [&](Operation node) { return ir.emit_value(steps, expr.type, std::move(node)); };
        const auto lower_arguments = [&](ArgumentRange range) {
            const auto [begin, count] = range;
            std::vector<Value> arguments;
            arguments.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                arguments.push_back(self(self, fn.arguments.at(begin + i), steps));
            }
            return arguments;
        };
        return std::visit(Overloaded{
            [&](const ParameterRef& param) -> Value {
                if (param.index >= ir.parameters.size()) {
                    fail_internal(InternalErrorCode::InvalidParameterReference);
                }
                return Reg{param.index};
            },
            [&](const LocalRef& local) {
                return locals.at(local.definition).value();
            },
            [&](const MutableLocalRef& local) {
                return emit(ReadLocal{mutable_locals.at(local.index).value()});
            },
            [&](BorrowRecord borrow) -> Value {
                const auto storage = std::visit(Overloaded{
                    [](ParameterRef ref) -> Value { return Reg{ref.index}; },
                    [&](LocalRef ref) { return locals.at(ref.definition).value(); },
                    [&](MutableLocalRef ref) -> Value { return mutable_locals.at(ref.index).value(); },
                }, borrow.source);
                return emit(BorrowLocal{std::get<Reg>(storage)});
            },
            [](UnitValue value) -> Value { return value; },
            [&](const IntegerConstant& constant) -> Value {
                return Constant{std::get<ScalarType>(expr.type), constant.value, constant.negative};
            },
            [&](FloatConstant constant) -> Value {
                return FloatImmediate{std::get<ScalarType>(expr.type), constant.value};
            },
            [&](const StaticBytes& literal) { return emit(literal); },
            [&](const BooleanLiteral& boolean) -> Value {
                return Constant{ScalarType::Bool, boolean.value};
            },
            [&](const BinaryExpr& op) {
                const auto left = self(self, op.left, steps);
                const auto right = self(self, op.right, steps);
                const auto type = std::get<ScalarType>(fn.expressions.at(op.left).type);
                const Binary binary{op.op, left, right, type};
                if (is_integer(expr.type) && is_division(op.op)) return ir.lower_integer_division(steps, binary);
                return emit(binary);
            },
            [&](Negate negate) { return emit(UnaryNegation{self(self, negate.operand, steps)}); },
            [&](const Widen& widen) {
                const auto operand = self(self, widen.value, steps);
                if (fn.expressions.at(widen.value).type == expr.type) return operand;
                return emit(ZeroExtend{operand});
            },
            [&](const CheckedCall& call) {
                const auto* native = std::get_if<NativeFunctionId>(&call.callee);
                const auto [begin, count] = call.arguments;
                Call lowered{call.callee, {}};
                lowered.arguments.reserve(count);
                for (std::size_t i = 0; i < count; ++i) {
                    const auto arg = fn.arguments.at(begin + i);
                    if (native) {
                        const auto& param = module.natives.at(native->index).parameters.at(i);
                        if (std::holds_alternative<NativeWriteBuffer>(param)) {
                            lowered.arguments.emplace_back(buffer_ref(arg).value());
                            continue;
                        }
                        if (std::holds_alternative<ByteSliceType>(param)) {
                            const auto* vec = std::get_if<VecType>(&fn.expressions.at(arg).type);
                            if (vec) {
                                const auto buffer = buffer_ref(arg);
                                lowered.arguments.emplace_back(buffer ? *buffer :
                                    VecBufferRef{std::get<Reg>(self(self, arg, steps)), *vec});
                                continue;
                            }
                        }
                    }
                    lowered.arguments.emplace_back(self(self, arg, steps));
                }
                return emit(std::move(lowered));
            },
            [&](const TaggedValue& value) {
                std::optional<Value> payload;
                if (value.payload) payload = self(self, *value.payload, steps);
                return emit(MakeTagged{payload, value.case_index.value_or(payload ? 0u : 1u)});
            },
            [&](ResultValue value) {
                const auto payload = self(self, value.value, steps);
                return emit(MakeTagged{payload, result_case_index(value.tag)});
            },
            [&](TryResult attempt) -> Value {
                const auto subject = self(self, attempt.operand, steps);
                const auto& type = fn.expressions.at(attempt.operand).type;
                const auto& result = std::get<ResultType>(type);
                const TaggedBinding error_payload{Reg{ir.register_count++}, aggregate_value_type(result.error)};
                const TaggedBinding ok_payload{Reg{ir.register_count++}, expr.type};
                const auto err_case = result_case_index(ResultCase::Err);
                const auto ok_case = result_case_index(ResultCase::Ok);
                const TaggedCondition on_error{subject, type, error_payload, ok_payload, err_case, ok_case};
                Region error_return;
                error_return.result = ir.emit_value(error_return.body, fn.result_type, MakeTagged{error_payload.reg, err_case});
                steps.push_back({GuardReturn{on_error, std::move(error_return)}});
                return ok_payload.reg;
            },
            [&](const zen::MakeRecord& record) {
                std::vector<Value> fields(record.fields.size());
                for (const auto& field : record.fields) {
                    fields.at(field.index) = self(self, field.value, steps);
                }
                return emit(MakeRecord{std::move(fields)});
            },
            [&](const zen::ReadField& field) {
                if (const auto* borrow = std::get_if<RecordPtr>(&expr.type)) {
                    const auto address = [&](const auto& again, ExprId id) -> Value {
                        const auto& place = fn.expressions.at(id);
                        if (std::holds_alternative<RecordPtr>(place.type)) return self(self, id, steps);
                        const RecordPtr pointer{std::get<RecordType>(place.type), borrow->writable};
                        if (const auto* projection = std::get_if<zen::ReadField>(&place.node)) {
                            const auto parent = again(again, projection->receiver);
                            return ir.emit_value(steps, pointer,
                                ReadField{parent, projection->record, projection->index, true});
                        }
                        const auto* local = std::get_if<MutableLocalRef>(&place.node);
                        const auto storage = local ? mutable_locals.at(local->index).value()
                                                   : std::get<Reg>(self(self, id, steps));
                        return ir.emit_value(steps, pointer, BorrowLocal{storage});
                    };
                    const auto receiver = address(address, field.receiver);
                    return emit(ReadField{receiver, field.record, field.index, true});
                }
                const auto receiver = self(self, field.receiver, steps);
                const bool indirect = std::holds_alternative<RecordPtr>(fn.expressions.at(field.receiver).type);
                return emit(ReadField{receiver, field.record, field.index, indirect});
            },
            [&](zen::ReplaceRecord replace) {
                const auto receiver = self(self, replace.receiver, steps);
                const auto value = self(self, replace.value, steps);
                return emit(ReplaceRecord{receiver, value});
            },
            [&](LogicalExpr op) -> Value {
                const auto condition = self(self, op.left, steps);
                Choice choice{condition, {}, {}};
                auto& short_circuit = op.short_circuit_value ? choice.when_true : choice.when_false;
                auto& evaluate_right = op.short_circuit_value ? choice.when_false : choice.when_true;
                short_circuit.result = Constant{ScalarType::Bool, op.short_circuit_value};
                evaluate_right.result = self(self, op.right, evaluate_right.body);
                const auto index = ir.choices.size();
                ir.choices.push_back(std::move(choice));
                return emit(Select{index});
            },
            [&](LogicalNot op) {
                const auto operand = self(self, op.operand, steps);
                return emit(Binary{BinaryOp::Equal, operand, Constant{ScalarType::Bool, 0}, ScalarType::Bool});
            },
            [&](const MatchExpr& match) -> Value {
                const auto condition = self(self, match.subject, steps);
                const Reg dest{ir.register_count++};
                Choice choice{condition, {}, {}};
                choice.when_true.result = self(self, match.when_true, choice.when_true.body);
                choice.when_false.result = self(self, match.when_false, choice.when_false.body);
                steps.push_back({Instruction{dest, expr.type, Select{ir.choices.size()}}});
                ir.choices.push_back(std::move(choice));
                return dest;
            },
            [&](const TaggedMatch& match) -> Value {
                const auto subject = self(self, match.subject, steps);
                if (match.arms.empty()) return self(self, match.fallback->value, steps);
                const auto& subject_type = fn.expressions.at(match.subject).type;
                const auto lower_arm = [&](const TaggedMatchArm& arm, Region& region) {
                    region.result = self(self, arm.value, region.body);
                    if (arm.pattern.binding) locals.at(*arm.pattern.binding).reset();
                };
                const auto lower_case = [&](const auto& next, std::size_t index, Steps& into) -> Value {
                    const auto& arm = match.arms.at(index);
                    TaggedCondition condition{subject, subject_type, lower_binding(arm.pattern), std::nullopt,
                                              arm.pattern.case_index, std::nullopt};
                    Choice choice{condition, {}, {}};
                    lower_arm(arm, choice.when_true);
                    if (match.fallback && index + 1 == match.arms.size()) {
                        choice.when_false.result = self(self, match.fallback->value, choice.when_false.body);
                    } else if (!match.fallback && index + 2 == match.arms.size()) {
                        const auto& last = match.arms.back();
                        condition.second = lower_binding(last.pattern);
                        condition.second_case = last.pattern.case_index;
                        choice.condition = condition;
                        lower_arm(last, choice.when_false);
                    } else {
                        choice.when_false.result = next(next, index + 1, choice.when_false.body);
                    }
                    const Reg dest{ir.register_count++};
                    into.push_back({Instruction{dest, expr.type, Select{ir.choices.size()}}});
                    ir.choices.push_back(std::move(choice));
                    return dest;
                };
                return lower_case(lower_case, 0, steps);
            },
            [&](const MakeFixedVec& vec) {
                return emit(MakeVec{lower_arguments(vec.elements)});
            },
            [&](const BorrowByteVec& borrow) {
                if (const auto* local = std::get_if<MutableLocalRef>(&borrow.owner)) {
                    const auto storage = mutable_locals.at(local->index).value();
                    return emit(Borrow{VecBufferRef{storage, {ScalarType::U8, borrow.length}}, borrow.length});
                }
                const auto array = self(self, std::get<ExprId>(borrow.owner), steps);
                return emit(Borrow{array, borrow.length});
            },
            [&](BorrowHeapSlice slice) {
                const auto address = self(self, slice.address, steps);
                const auto length = self(self, slice.length, steps);
                return emit(MakeSlice{address, length});
            },
            [&](zen::StoreByte store) {
                const auto address = self(self, store.address, steps);
                const auto offset = self(self, store.offset, steps);
                const auto byte = self(self, store.byte, steps);
                return emit(StoreByte{address, offset, byte});
            },
            [&](zen::CopyBytes copy) {
                const auto destination = self(self, copy.destination, steps);
                const auto offset = self(self, copy.offset, steps);
                const auto source = self(self, copy.source, steps);
                const auto begin = self(self, copy.begin, steps);
                const auto count = self(self, copy.count, steps);
                return emit(CopyBytes{destination, offset, source, begin, count});
            },
            [&](zen::RecordBytes view) { return emit(RecordBytes{self(self, view.value, steps)}); },
            [&](zen::ReadRecord read) {
                const auto bytes = self(self, read.bytes, steps);
                return emit(ReadRecord{bytes, self(self, read.index, steps)});
            },
            [&](const SliceLength& length) {
                return emit(SliceLen{self(self, length.slice, steps)});
            },
            [&](const IndexExpr& index) {
                const auto buffer = buffer_ref(index.array);
                const auto array = buffer ? ValueOrBuffer{*buffer}
                                          : ValueOrBuffer{self(self, index.array, steps)};
                const auto subscript = self(self, index.index, steps);
                const auto* vec = std::get_if<VecType>(&fn.expressions.at(index.array).type);
                const auto length = vec ? std::optional{vec->length} : std::nullopt;
                const auto type = std::get<ScalarType>(fn.expressions.at(index.index).type);
                return emit(Index{array, subscript, length, type});
            },
        }, expr.node);
    };
    const auto lower_local_value = [&](ExprId id, const ValueType& type, Steps& steps) -> Value {
        const auto value = lower_expr(lower_expr, id, steps);
        if (fn.expressions.at(id).type == type) return value;
        const Reg widened{ir.register_count++};
        steps.push_back({Instruction{widened, type, ZeroExtend{value}}});
        return widened;
    };
    const auto lower_statements = [&](auto&& self, const std::vector<CheckedStmt>& statements,
                                      Steps& steps) -> void {
        for (const auto& stmt : statements) {
            std::visit(Overloaded{
                [&](ExprId id) { locals.at(id) = lower_expr(lower_expr, id, steps); },
                [&](const CheckedLet& let) { locals.at(let.value) = lower_expr(lower_expr, let.value, steps); },
                [&](const CheckedLocalDecl& decl) {
                    const auto value = lower_local_value(decl.value, decl.type, steps);
                    const Reg reg{ir.register_count++};
                    steps.push_back({Instruction{reg, decl.type, InitLocal{value}}});
                    mutable_locals.at(decl.local.index) = reg;
                },
                [&](const CheckedAssignment& assignment) {
                    const auto value = lower_local_value(assignment.value, assignment.type, steps);
                    steps.push_back({SetLocal{mutable_locals.at(assignment.local.index).value(), value}});
                },
                [&](ReturnGuard guard) {
                    const auto condition = lower_expr(lower_expr, guard.condition, steps);
                    GuardReturn lowered{condition, {}};
                    if (guard.pattern) {
                        lowered.condition = TaggedCondition{condition, fn.expressions.at(guard.condition).type,
                                                           lower_binding(*guard.pattern), std::nullopt,
                                                           guard.pattern->case_index, 1 - guard.pattern->case_index};
                    }
                    lowered.when_true.result = lower_expr(lower_expr, guard.value, lowered.when_true.body);
                    if (guard.pattern && guard.pattern->binding) locals.at(*guard.pattern->binding).reset();
                    steps.push_back({std::move(lowered)});
                },
                [&](const CheckedLoop& checked) {
                    Loop loop{};
                    loop.condition.result = lower_expr(lower_expr, checked.condition, loop.condition.body);
                    self(self, checked.body, loop.body);
                    steps.push_back({std::move(loop)});
                },
            }, stmt.node);
        }
    };
    auto& entry = ir.entry.emplace();
    lower_statements(lower_statements, fn.statements, entry.body);
    entry.result = lower_expr(lower_expr, *fn.tail, entry.body);
    return ir;
}

IrModule IrModule::lower(const CheckedModule& module) {
    IrModule ir;
    ir.records_ = module.records;
    ir.layout_order_ = module.layout_order;
    ir.variants_ = module.variants;
    ir.natives_ = module.natives;
    ir.functions_.reserve(module.functions.size());
    for (const auto& fn : module.functions) {
        ir.functions_.push_back(Function::lower(fn, module));
    }
    for (const auto& fn : ir.functions_) {
        fn.validate(ir);
    }
    return ir;
}

}
