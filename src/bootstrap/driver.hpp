#pragma once

#include "ir.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace zen {

inline constexpr char interface_extension[] = ".zh";

struct HeaderOutput {};
struct LibraryOutput { const char* header; bool injected = false; };
struct ExecutableOutput {};
using PackageResolver = std::function<std::optional<std::string>(ImportScope, std::string_view, const char*)>;

struct DriverOptions {
    std::variant<Emit, HeaderOutput, LibraryOutput, ExecutableOutput> emit;
    const char* input;
    const char* output;  // Null writes to standard output.
    const char* interfaces;  // Null loads sibling implementations.
    const char* header = nullptr;  // Explicit interface path. Null looks for an adjacent .zh.
    HostTarget host = HostTarget::Posix;
    TargetOs target_os = TargetOs::Posix;
    PackageResolver package_import = {};
};

[[nodiscard]] std::optional<std::string> standard_interface(std::string_view name);
[[nodiscard]] int compile(const DriverOptions& options);

}
