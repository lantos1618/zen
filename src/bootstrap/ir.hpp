#pragma once

#include "sema.hpp"

#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace zen {

enum class Emit { Ir, C };

class IrModule {
public:
    [[nodiscard]] static IrModule lower(const CheckedModule& module);
    [[nodiscard]] bool write(std::ostream& out, Emit emit) const;

private:
    friend class IrWriter;
    friend class CEmitter;

    struct Reg { std::size_t id; };
    struct Constant { ScalarType type; std::uint64_t value; bool negative = false; };
    struct FloatImmediate { ScalarType type; double value; };
    using Value = std::variant<Reg, Constant, FloatImmediate, UnitValue>;
    struct Binary { BinaryOp op; Value left; Value right; ScalarType operand_type; };
    struct UnaryNegation { Value operand; };
    struct ZeroExtend { Value from; };
    struct VecBufferRef { Reg storage; VecType type; };
    using ValueOrBuffer = std::variant<Value, VecBufferRef>;
    struct Call { CallTarget callee; std::vector<ValueOrBuffer> arguments; };
    struct Select { std::size_t index; };
    struct MakeVec { std::vector<Value> elements; };
    struct Borrow { ValueOrBuffer array; std::uint32_t length; };
    // The caller supplies a live address and initialized length, or null with length zero.
    struct MakeSlice { Value address; Value length; };
    // Writes within a live allocation and yields the same owner.
    struct StoreByte { Value address; Value offset; Value byte; };
    // Copies between disjoint in-bounds byte ranges and yields the destination owner.
    struct CopyBytes { Value destination; Value offset; Value source; Value begin; Value count; };
    struct RecordBytes { Value value; };
    struct ReadRecord { Value bytes; Value index; };
    struct SliceLen { Value slice; };
    struct MakeTagged { std::optional<Value> payload; std::uint32_t case_index; };
    struct MakeRecord { std::vector<Value> fields; };  // Declaration order.
    struct ReadField { Value receiver; RecordType type; std::uint32_t index; bool indirect; };
    struct ReplaceRecord { Value receiver; Value value; };
    struct BorrowLocal { Reg local; };
    struct InitLocal { Value value; };
    struct ReadLocal { Reg local; };
    struct Index {
        ValueOrBuffer array;
        Value index;
        std::optional<std::uint32_t> length;  // Slice lengths are read at runtime.
        ScalarType index_type;
    };
    using Operation = std::variant<Binary, UnaryNegation, ZeroExtend, Call, Select, MakeVec, StaticBytes, Borrow, MakeSlice, SliceLen,
                                   StoreByte, CopyBytes, RecordBytes, ReadRecord, MakeTagged, MakeRecord,
                                   ReadField, ReplaceRecord, Index,
                                   InitLocal, ReadLocal, BorrowLocal>;
    struct Instruction {
        Reg dest;
        ValueType type;
        Operation node;
    };
    struct Step;
    using Steps = std::vector<Step>;
    struct Region {
        Steps body;
        Value result;
    };
    struct TaggedBinding { Reg reg; ValueType type; };
    struct TaggedCondition {
        Value subject;
        ValueType subject_type;
        std::optional<TaggedBinding> first;
        std::optional<TaggedBinding> second;
        std::uint32_t first_case;
        std::optional<std::uint32_t> second_case;
    };
    using Condition = std::variant<Value, TaggedCondition>;
    struct SetLocal { Reg local; Value value; };
    struct GuardReturn { Condition condition; Region when_true; };
    enum class TrapReason { DivisionByZero, IntegerOverflow };
    struct TrapIf { Value condition; TrapReason reason; };
    struct Loop { Region condition; Steps body; };
    struct Step { std::variant<Instruction, SetLocal, GuardReturn, TrapIf, Loop> node; };
    struct Choice {
        Condition condition;
        Region when_true;
        Region when_false;
    };
    struct RegisterState { ValueType type; bool writable = false; };
    using RegisterTypes = std::vector<std::optional<RegisterState>>;

    // Parameters get the first registers. Arm definitions stay inside their region.
    struct Function {
        std::string name;
        bool exported;
        bool is_specialization;
        std::vector<ValueType> parameters;
        ValueType result_type;
        std::optional<Region> entry;
        std::vector<Choice> choices;
        std::size_t register_count;

        [[nodiscard]] static Function lower(const CheckedFunction& fn, const CheckedModule& module);
        [[nodiscard]] Value emit_value(Steps& steps, ValueType type, Operation operation);
        [[nodiscard]] Value lower_integer_division(Steps& steps, const Binary& op);
        void validate(const IrModule& module) const;
        static const RegisterState& register_state(Reg reg, const RegisterTypes& registers);
        static ValueType value_type(const Value& value, const RegisterTypes& registers);
        static bool valid_buffer(VecBufferRef buffer, const RegisterTypes& registers, bool writable);
        static void release_steps(const Steps& steps, RegisterTypes& registers);
        void validate_steps(const IrModule& module, const Steps& steps, RegisterTypes& registers) const;
        void validate_instruction(const IrModule& module, const Instruction& instruction,
                                  RegisterTypes& registers) const;
        static void validate_call(const IrModule& module, const Call& call, const ValueType& result,
                                  const RegisterTypes& registers);
        void validate_region(const IrModule& module, const Region& region,
                             const ValueType& result, RegisterTypes& registers) const;
        void validate_tagged_arm(const IrModule& module, const TaggedCondition& condition, bool first_case,
                                 const Region& region, const ValueType& result, RegisterTypes& registers,
                                 std::optional<Reg> destination = {}) const;
    };

    std::vector<Function> functions_;
    std::vector<RecordDefinition> records_;
    std::vector<AggregateType> layout_order_;
    std::vector<VariantDefinition> variants_;
    std::vector<NativeFunction> natives_;

    IrModule() = default;
};

}
