#pragma once

#include "diagnostic.hpp"

#include <tree_sitter/api.h>

#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace zen {

struct NativeInputs {
    std::optional<Span> header;
    std::vector<Span> native_sources;
    std::vector<Span> include_dirs;
};
struct StaticLibrary {};
struct Executable {};
struct TestTarget { Span harness; };

struct PackageTarget {
    Span name;
    Span source;
    std::vector<Span> dependencies;
    std::variant<StaticLibrary, Executable, TestTarget> kind;
    NativeInputs native;
};

using PackageTargets = std::vector<PackageTarget>;

enum class PackageAction { Build, Test };

struct PackageOptions {
    PackageAction action;
    const char* manifest;
    const char* output_root;
    std::vector<std::string> c_flags;
    std::vector<std::string> link_flags;
    std::vector<std::string> cxx_flags{"-O2", "-Wall", "-Wextra"};
};

[[nodiscard]] std::variant<PackageTargets, Diagnostic> read_package(std::string_view source, TSNode root);
[[nodiscard]] int build_package(const PackageOptions& options);
[[nodiscard]] int execute_package(const PackageOptions& options, std::string_view source,
                                  const PackageTargets& targets);

}
