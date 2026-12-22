#pragma once

#include "ir.hpp"

#include <iosfwd>
#include <string>

namespace zen {

class CEmitter {
public:
    [[nodiscard]] static bool write(std::ostream& out, const IrModule& module);

private:
    explicit CEmitter(const IrModule& module);

    std::string specialization_prefix_;

    std::ostream& write_function_symbol(std::ostream& out, const IrModule& module, FunctionId id) const;
    static std::ostream& write_c_type(std::ostream& out, const ValueType& type, const IrModule& module);
    static void write_return_type(std::ostream& out, const ValueType& type, const IrModule& module);

    struct PreludeRequirements;
    static void write_prelude(std::ostream& out, const IrModule& module);
    static void write_prelude_headers(std::ostream& out, const PreludeRequirements& requirements);
    static void write_native_imports(std::ostream& out, const IrModule& module);
    static void write_type_layouts(std::ostream& out, const IrModule& module, const PreludeRequirements& requirements);

    struct FunctionOutput;
    void write_call(FunctionOutput& body, const IrModule& module, const IrModule::Call& call) const;
    void write_signature(std::ostream& out, const IrModule& module, FunctionId id) const;
    void write_function(std::ostream& out, const IrModule& module, FunctionId id) const;
    void write_region(FunctionOutput& body, const IrModule& module, const IrModule::Function& fn,
                      const IrModule::Region& region, std::size_t indent, std::optional<IrModule::Reg> into) const;
    bool write_steps(FunctionOutput& body, const IrModule& module, const IrModule::Function& fn,
                     const IrModule::Steps& steps, std::size_t indent) const;
    void write_loop(FunctionOutput& body, const IrModule& module, const IrModule::Function& fn,
                    const IrModule::Loop& loop, std::size_t indent) const;
    bool write_instruction(FunctionOutput& body, const IrModule& module, const IrModule::Function& fn,
                           const IrModule::Instruction& instruction, std::size_t indent) const;
    static void write_condition(FunctionOutput& body, const IrModule& module,
                                const IrModule::Condition& condition, std::size_t indent);
    static void write_tagged_binding(FunctionOutput& body, const IrModule& module,
                                     const IrModule::TaggedCondition& condition, bool first_case, std::size_t indent);
    static bool write_bounds_check(FunctionOutput& body, std::size_t indent,
                                   const IrModule::Value& value, std::uint32_t bound);
};

}
