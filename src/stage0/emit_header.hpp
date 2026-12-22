#pragma once

#include "sema.hpp"

namespace zen {

[[nodiscard]] std::variant<std::string, Diagnostic> make_header(const Ast& ast, const CheckedModule& module);

}
