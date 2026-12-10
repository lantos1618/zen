#include "sema_body.hpp"

#include "overloaded.hpp"

#include <algorithm>
#include <set>

namespace zen::sema_detail {
namespace {

std::size_t owner_parts(const ValueType& type, const CheckedModule& module) {
    if (std::holds_alternative<OwnedBytePtr>(type)) return 1;
    if (const auto* record = std::get_if<RecordType>(&type)) {
        const auto& definition = module.records.at(record->index);
        if (!definition.owns_storage) return 0;
        std::size_t count = 0;
        for (const auto& field : definition.fields) count += owner_parts(field.type, module);
        return count;
    }
    if (const auto* variant = std::get_if<VariantType>(&type)) return module.variants[variant->index].owns_storage;
    for (std::uint32_t index = 0; index < tagged_case_count(type, module.variants); ++index) {
        if (const auto payload = tagged_payload(type, module.variants, index);
            payload && owner_parts(*payload, module)) return 1;
    }
    return 0;
}

bool owns_storage(const ValueType& type, const CheckedModule& module) {
    return owner_parts(type, module) != 0;
}

using LiveOwners = std::set<std::pair<std::size_t, std::size_t>>;

struct RecordLoan {
    std::optional<std::size_t> owner;
    bool writable;
};

class OwnershipChecker {
public:
    OwnershipChecker(const Function& ast, const CheckedFunction& fn, const CheckedModule& module)
        : ast_(ast), fn_(fn), module_(module) {}

    void check() {
        LiveOwners live;
        for (std::size_t i = 0; i < fn_.parameters.size(); ++i) {
            add_owner(i, fn_.parameters[i], live);
        }
        statements(fn_.statements, live);
        check_return(*fn_.tail, live);
    }

private:
    const Function& ast_;
    const CheckedFunction& fn_;
    const CheckedModule& module_;
    std::vector<RecordLoan> loans_;

    std::size_t local(ExprId id) const { return fn_.parameters.size() + id; }

    void bind_owner(const TaggedArm& arm, LiveOwners& live) const {
        if (arm.binding && owns_storage(fn_.expressions.at(*arm.binding).type, module_)) {
            add_owner(local(*arm.binding), fn_.expressions.at(*arm.binding).type, live);
        }
    }

    void check_return(ExprId value, LiveOwners& live) {
        expression(value, live);
        require_no_live_owners(live);
    }

    void require_no_live_owners(const LiveOwners& live) const {
        if (live.empty()) return;
        const auto id = live.begin()->first;
        const auto span = id < fn_.parameters.size() ? ast_.parameters.at(id).name
            : fn_.expressions.at(id - fn_.parameters.size()).span;
        throw Diagnostic{DiagnosticCode::UnreleasedOwner, span};
    }

    bool add_owner(std::size_t slot, const ValueType& type, LiveOwners& live) const {
        const auto count = owner_parts(type, module_);
        for (std::size_t i = 0; i < count; ++i) {
            if (!live.insert({slot, i}).second) return false;
        }
        return true;
    }

    const ValueType& owner_type(std::size_t slot) const {
        if (slot < fn_.parameters.size()) return fn_.parameters[slot];
        return fn_.expressions.at(slot - fn_.parameters.size()).type;
    }

    void require_live(std::size_t slot, Span span, const LiveOwners& live,
                      std::size_t offset, std::size_t count) const {
        for (std::size_t i = offset; i < offset + count; ++i) {
            if (!live.count({slot, i})) throw Diagnostic{DiagnosticCode::UseAfterMove, span};
        }
    }

    void use_owner(std::size_t slot, Span span, LiveOwners& live, bool move,
                   std::size_t offset, std::size_t count) const {
        require_live(slot, span, live, offset, count);
        if (move) {
            for (std::size_t i = offset; i < offset + count; ++i) live.erase({slot, i});
        }
    }

    bool use_field(ExprId id, const CheckedExpr& field, LiveOwners& live, bool move) {
        const auto count = owner_parts(field.type, module_);
        if (count == 0) return false;
        std::size_t offset = 0;
        const auto* root = &fn_.expressions.at(id);
        while (const auto* projection = std::get_if<ReadField>(&root->node)) {
            root = &fn_.expressions.at(projection->receiver);
            if (std::holds_alternative<RecordPtr>(root->type)) {
                if (move) throw Diagnostic{DiagnosticCode::MoveThroughBorrow, field.span};
                return false;
            }
            const auto& fields = module_.records.at(projection->record.index).fields;
            for (std::size_t i = 0; i < projection->index; ++i) offset += owner_parts(fields[i].type, module_);
        }

        std::optional<std::size_t> slot;
        if (const auto* param = std::get_if<ParameterRef>(&root->node)) slot = param->index;
        if (const auto* binding = std::get_if<LocalRef>(&root->node)) slot = local(binding->definition);
        if (const auto* binding = std::get_if<MutableLocalRef>(&root->node)) slot = local(binding->initializer);
        if (!slot) {
            if (move && count != owner_parts(root->type, module_)) {
                throw Diagnostic{DiagnosticCode::UnreleasedOwner, field.span};
            }
            return false;
        }
        use_owner(*slot, field.span, live, move, offset, count);
        return true;
    }

    std::optional<std::size_t> record_root(ExprId id) const {
        const auto& expr = fn_.expressions.at(id);
        if (const auto* borrow = std::get_if<BorrowRecord>(&expr.node)) {
            return std::visit(Overloaded{
                [](ParameterRef ref) { return static_cast<std::size_t>(ref.index); },
                [&](LocalRef ref) { return local(ref.definition); },
                [&](MutableLocalRef ref) { return local(ref.initializer); },
            }, borrow->source);
        }
        if (const auto* field = std::get_if<ReadField>(&expr.node)) return record_root(field->receiver);
        if (const auto* param = std::get_if<ParameterRef>(&expr.node)) return param->index;
        if (const auto* binding = std::get_if<MutableLocalRef>(&expr.node)) return local(binding->initializer);
        if (const auto* binding = std::get_if<LocalRef>(&expr.node)) {
            if (std::holds_alternative<RecordPtr>(expr.type)) return record_root(binding->definition);
            return local(binding->definition);
        }
        return std::nullopt;
    }

    std::optional<RecordLoan> record_loan(ExprId id) const {
        const auto& expr = fn_.expressions.at(id);
        if (const auto* pointer = std::get_if<RecordPtr>(&expr.type)) {
            return RecordLoan{record_root(id), pointer->writable};
        }
        if (!std::holds_alternative<ByteSliceType>(expr.type)) return std::nullopt;
        const auto* call = std::get_if<CheckedCall>(&expr.node);
        if (!call || call->arguments.count == 0) return std::nullopt;
        const auto first = fn_.arguments.at(call->arguments.begin);
        if (std::holds_alternative<RecordPtr>(fn_.expressions.at(first).type)) return record_loan(first);
        return std::nullopt;
    }

    void check_borrow(ExprId id, const LiveOwners& live) const {
        if (const auto loan = record_loan(id); loan && loan->owner) {
            const auto owner = *loan->owner;
            require_live(owner, fn_.expressions.at(id).span, live, 0, owner_parts(owner_type(owner), module_));
        }
    }

    void check_loan_conflict(RecordLoan loan, Span span) const {
        const auto overlaps = [&](RecordLoan active) {
            const bool same_storage = !active.owner || !loan.owner || active.owner == loan.owner;
            return same_storage && (active.writable || loan.writable);
        };
        if (std::any_of(loans_.begin(), loans_.end(), overlaps)) {
            throw Diagnostic{DiagnosticCode::ConflictingRecordBorrow, span};
        }
    }

    bool defer_receiver_loan(const CheckedCall& call) const {
        const auto arguments = call.arguments;
        if (!call.propagates) return false;
        if (arguments.count < 2) return false;
        const auto first = fn_.arguments.begin() + arguments.begin;
        const auto& receiver = fn_.expressions.at(*first);
        const auto* pointer = std::get_if<RecordPtr>(&receiver.type);
        if (!pointer || !pointer->writable || !std::holds_alternative<ParameterRef>(receiver.node)) return false;
        return std::none_of(first + 1, first + arguments.count, [&](ExprId id) {
            return contains_slice(fn_.expressions.at(id).type, module_);
        });
    }

    void check_call(const CheckedCall& call, LiveOwners& live) {
        const auto* native = std::get_if<NativeFunctionId>(&call.callee);
        const auto [begin, count] = call.arguments;
        const auto outer_loans = loans_.size();
        const bool defer_receiver = defer_receiver_loan(call);
        bool staged_owner = false;
        // An earlier argument's view stays live while later arguments are evaluated.
        for (std::size_t i = 0; i < count; ++i) {
            const auto arg = fn_.arguments.at(begin + i);
            const auto& value = fn_.expressions.at(arg);
            if (staged_owner && propagates_error(value.node)) {
                throw Diagnostic{DiagnosticCode::TryAfterOwnedArgument, value.span};
            }
            const bool read_pointer = native &&
                std::holds_alternative<NativeReadPointer>(module_.natives.at(native->index).parameters[i]);
            expression(arg, live, !read_pointer);
            staged_owner = staged_owner || (call.propagates && !read_pointer && owns_storage(value.type, module_));
            // A forwarded receiver's loan can wait for argument evaluation if it cannot leave a view.
            if (i == 0 && defer_receiver) continue;
            if (const auto loan = record_loan(arg)) {
                check_loan_conflict(*loan, fn_.expressions.at(arg).span);
                loans_.push_back(*loan);
            }
        }
        if (defer_receiver) {
            const auto receiver = fn_.arguments.at(begin);
            check_loan_conflict(*record_loan(receiver), fn_.expressions.at(receiver).span);
        }
        for (std::size_t i = 0; i < count; ++i) check_borrow(fn_.arguments.at(begin + i), live);
        loans_.resize(outer_loans);
    }

    void statements(const std::vector<CheckedStmt>& body, LiveOwners& live) {
        for (const auto& stmt : body) {
            std::visit(Overloaded{
                [&](ExprId id) {
                    expression(id, live);
                    const auto& expr = fn_.expressions.at(id);
                    if (owns_storage(expr.type, module_)) throw Diagnostic{DiagnosticCode::UnreleasedOwner, expr.span};
                },
                [&](const CheckedLet& binding) {
                    expression(binding.value, live);
                    add_owner(local(binding.value), fn_.expressions.at(binding.value).type, live);
                },
                [&](const CheckedLocalDecl& binding) {
                    expression(binding.value, live);
                    add_owner(local(binding.value), binding.type, live);
                },
                [&](const CheckedAssignment& assignment) {
                    expression(assignment.value, live);
                    if (!owns_storage(assignment.type, module_)) return;
                    if (!add_owner(local(assignment.local.initializer), assignment.type, live)) {
                        throw Diagnostic{DiagnosticCode::OverwriteLiveOwner, fn_.expressions.at(assignment.value).span};
                    }
                },
                [&](ReturnGuard guard) {
                    expression(guard.condition, live);
                    auto returning = live;
                    if (guard.pattern) bind_owner(*guard.pattern, returning);
                    check_return(guard.value, returning);
                },
                [&](const CheckedLoop& loop) {
                    auto iteration = live;
                    expression(loop.condition, iteration);
                    const auto span = fn_.expressions.at(loop.condition).span;
                    if (iteration != live) throw Diagnostic{DiagnosticCode::InconsistentOwnership, span};
                    statements(loop.body, iteration);
                    if (iteration != live) throw Diagnostic{DiagnosticCode::InconsistentOwnership, span};
                },
            }, stmt.node);
        }
    }

    void expression(ExprId id, LiveOwners& live, bool move = true) {
        const auto& expr = fn_.expressions.at(id);
        const auto use = [&](std::size_t slot) {
            use_owner(slot, expr.span, live, move, 0, owner_parts(expr.type, module_));
        };
        if (!move && !std::holds_alternative<ParameterRef>(expr.node) &&
            !std::holds_alternative<LocalRef>(expr.node) && !std::holds_alternative<MutableLocalRef>(expr.node) &&
            !std::holds_alternative<ReadField>(expr.node)) {
            throw Diagnostic{DiagnosticCode::UnreleasedOwner, expr.span};
        }
        const auto arguments = [&](ArgumentRange range) {
            for (std::size_t i = 0; i < range.count; ++i) expression(fn_.arguments.at(range.begin + i), live);
        };
        std::visit(Overloaded{
            [&](ParameterRef ref) { use(ref.index); },
            [&](LocalRef ref) { use(local(ref.definition)); },
            [&](MutableLocalRef ref) { use(local(ref.initializer)); },
            [&](BorrowRecord) { check_borrow(id, live); },
            [](IntegerConstant) {}, [](FloatConstant) {}, [](StaticBytes const&) {},
            [](BooleanLiteral) {}, [](UnitValue) {}, [](const BorrowByteVec&) {},
            [&](const BinaryExpr& binary) { expression(binary.left, live); expression(binary.right, live); },
            [&](Negate negate) { expression(negate.operand, live); },
            [&](LogicalExpr op) {
                expression(op.left, live);
                auto right = live;
                expression(op.right, right);
                if (right != live) throw Diagnostic{DiagnosticCode::InconsistentOwnership, expr.span};
            },
            [&](LogicalNot op) { expression(op.operand, live); },
            [&](Widen widen) { expression(widen.value, live); },
            [&](const CheckedCall& call) { check_call(call, live); },
            [&](const TaggedValue& value) { if (value.payload) expression(*value.payload, live); },
            [&](ResultValue value) { expression(value.value, live); },
            [&](TryResult attempt) {
                expression(attempt.operand, live);
                require_no_live_owners(live);
            },
            [&](const MatchExpr& match) {
                expression(match.subject, live);
                auto yes = live;
                expression(match.when_true, yes);
                expression(match.when_false, live);
                if (yes != live) throw Diagnostic{DiagnosticCode::InconsistentOwnership, expr.span};
            },
            [&](const TaggedMatch& match) {
                expression(match.subject, live);
                const auto& type = fn_.expressions.at(match.subject).type;
                std::vector<bool> handled(match.fallback ? tagged_case_count(type, module_.variants) : 0);
                const auto require_discardable = [&](std::uint32_t index, Span pattern) {
                    const auto payload = tagged_payload(type, module_.variants, index);
                    if (payload && owns_storage(*payload, module_)) {
                        throw Diagnostic{DiagnosticCode::UnreleasedOwner, pattern};
                    }
                };
                std::optional<LiveOwners> after;
                const auto check_arm = [&](ExprId value, LiveOwners branch) {
                    expression(value, branch);
                    if (after && *after != branch) {
                        throw Diagnostic{DiagnosticCode::InconsistentOwnership, expr.span};
                    }
                    after = std::move(branch);
                };
                for (const auto& arm : match.arms) {
                    if (match.fallback) handled.at(arm.pattern.case_index) = true;
                    if (arm.pattern.ignores_payload) require_discardable(arm.pattern.case_index, arm.pattern.tag);
                    auto branch = live;
                    bind_owner(arm.pattern, branch);
                    check_arm(arm.value, std::move(branch));
                }
                if (match.fallback) {
                    for (std::uint32_t index = 0; index < handled.size(); ++index) {
                        if (!handled[index]) require_discardable(index, match.fallback->pattern);
                    }
                    check_arm(match.fallback->value, live);
                }
                live = std::move(*after);
            },
            [&](const MakeFixedVec& vec) { arguments(vec.elements); },
            [&](BorrowHeapSlice slice) {
                expression(slice.address, live, false);
                expression(slice.length, live);
            },
            [&](StoreByte store) {
                expression(store.address, live);
                expression(store.offset, live);
                expression(store.byte, live);
            },
            [&](CopyBytes copy) {
                expression(copy.destination, live);
                expression(copy.offset, live);
                expression(copy.source, live);
                expression(copy.begin, live);
                expression(copy.count, live);
                check_borrow(copy.source, live);
            },
            [&](RecordBytes view) { expression(view.value, live); },
            [&](ReadRecord read) {
                expression(read.bytes, live);
                expression(read.index, live);
                check_borrow(read.bytes, live);
            },
            [&](SliceLength slice) { expression(slice.slice, live); },
            [&](const MakeRecord& record) {
                for (const auto& field : record.fields) expression(field.value, live);
            },
            [&](ReadField field) {
                const auto& receiver = fn_.expressions.at(field.receiver);
                if (use_field(id, expr, live, move)) return;
                const bool inspect = owns_storage(receiver.type, module_) &&
                                     (!move || !owns_storage(expr.type, module_));
                expression(field.receiver, live, !inspect);
            },
            [&](ReplaceRecord replace) {
                expression(replace.receiver, live);
                expression(replace.value, live);
                check_borrow(replace.receiver, live);
                if (const auto loan = record_loan(replace.receiver)) check_loan_conflict(*loan, expr.span);
            },
            [&](IndexExpr index) { expression(index.array, live); expression(index.index, live); },
        }, expr.node);
    }
};

}  // namespace

void check_ownership(const Function& ast, const CheckedFunction& function, const CheckedModule& module) {
    const auto tracked = [&](const ValueType& type) {
        return owns_storage(type, module) || std::holds_alternative<RecordPtr>(type);
    };
    if (!std::any_of(function.parameters.begin(), function.parameters.end(), tracked) &&
        !std::any_of(function.expressions.begin(), function.expressions.end(),
                     [&](const CheckedExpr& expr) { return tracked(expr.type); })) return;
    OwnershipChecker(ast, function, module).check();
}

}  // namespace zen::sema_detail
