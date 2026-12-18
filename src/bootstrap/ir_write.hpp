#pragma once

#include "ir.hpp"

#include <ostream>
#include <string_view>

namespace zen {

namespace writer_text {

inline constexpr std::string_view bytes_member = "bytes";
inline constexpr std::string_view length_member = "len";

inline constexpr std::string_view list_separator = ", ";
inline constexpr std::string_view declaration_end = "\n\n";
inline constexpr std::string_view assignment = " = ";
inline constexpr std::string_view else_branch = "} else {\n";
inline constexpr std::string_view return_prefix = "return ";

template <typename WriteItem>
void write_comma_list(std::ostream& out, std::size_t count, WriteItem write_item) {
    for (std::size_t i = 0; i < count; ++i) {
        if (i != 0) out << list_separator;
        write_item(i);
    }
}

}  // namespace writer_text

class IrWriter {
public:
    [[nodiscard]] static bool write(std::ostream& out, const IrModule& module);

private:
    friend class CEmitter;

    static std::ostream& write_ir_type(std::ostream& out, const ValueType& type, const IrModule& module);
    static std::ostream& write_function_name(std::ostream& out, const IrModule& module, FunctionId id);
    static void write_function(std::ostream& out, const IrModule& module, FunctionId id);
    static void write_region(std::ostream& out, const IrModule& module,
                             const IrModule::Function& fn, const IrModule::Region& region,
                             std::size_t indent, std::string_view terminator);
    static void write_steps(std::ostream& out, const IrModule& module, const IrModule::Function& fn,
                            const IrModule::Steps& steps, std::size_t indent);
    static void write_instruction(std::ostream& out, const IrModule& module, const IrModule::Function& fn,
                                  const IrModule::Instruction& instruction, std::size_t indent);
    static void write_condition(std::ostream& out, const IrModule& module, const IrModule::Condition& condition);
    static std::ostream& write_indent(std::ostream& out, std::size_t spaces);
    static std::ostream& write_register(std::ostream& out, std::size_t id);
    static std::ostream& write_value(std::ostream& out, const IrModule::Value& value,
                                     Emit emit = Emit::Ir);
    static std::ostream& write_array(std::ostream& out, const IrModule::ValueOrBuffer& array,
                                     Emit emit = Emit::Ir);
    static void write_values(std::ostream& out, const std::vector<IrModule::Value>& values,
                             Emit emit = Emit::Ir);
    static void write_bytes(std::ostream& out, std::string_view bytes);
    static void write_call(std::ostream& out, const IrModule& module, const IrModule::Call& call);
};

}  // namespace zen
