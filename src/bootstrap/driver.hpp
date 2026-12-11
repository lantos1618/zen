#pragma once

#include "ir.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace zen {

inline constexpr char interface_extension[] = ".zh";

struct HeaderOutput {};
struct LibraryOutput { const char* header; };
struct ExecutableOutput {};
struct InterfaceFile { std::string_view module; std::string path; };

struct DriverOptions {
    std::variant<Emit, HeaderOutput, LibraryOutput, ExecutableOutput> emit;
    const char* input;
    const char* output;  // Null writes to standard output.
    const char* interfaces;  // Null loads sibling implementations.
    const char* header = nullptr;  // Explicit interface path. Null looks for an adjacent .zh.
    HostTarget host = HostTarget::Posix;
    std::optional<std::vector<InterfaceFile>> package_interfaces = std::nullopt;
};

[[nodiscard]] int compile(const DriverOptions& options);

}
