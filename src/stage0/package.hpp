#pragma once

#include "diagnostic.hpp"

#include <tree_sitter/api.h>

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace zen {

inline constexpr std::array default_compile_flags{"-O2", "-Wall", "-Wextra"};

struct NativeInputs {
    std::optional<Span> header;
    std::vector<Span> native_sources;
    std::vector<Span> include_dirs;
    std::vector<Span> libraries;
};
struct StaticLibrary {};
struct Executable {};
struct TestTarget { Span harness; };
struct GitPackage { Span url; Span commit; };

struct PackageTarget {
    Span name;
    Span source;
    std::vector<Span> dependencies;
    std::variant<StaticLibrary, Executable, TestTarget> kind;
    NativeInputs native;
    std::optional<Span> local;
    bool fetch = false;
    std::optional<GitPackage> git;
};

using PackageTargets = std::vector<PackageTarget>;
struct Manifest {
    std::string source;
    PackageTargets targets;
};

enum class PackageAction { Build, Test };

struct PackageOptions {
    PackageAction action;
    const char* manifest = nullptr;
    const char* output_root = nullptr;
    char* library = nullptr;
    std::vector<std::string> c_flags{default_compile_flags.begin(), default_compile_flags.end()};
    std::vector<std::string> link_flags{};
    std::vector<std::string> cxx_flags = c_flags;
};

[[nodiscard]] std::variant<PackageTargets, Diagnostic> read_package(std::string_view source, TSNode root, bool external);
[[nodiscard]] std::vector<std::string> module_exports(const char* input);
[[nodiscard]] int build_package(const PackageOptions& options);
[[nodiscard]] int execute_package(const PackageOptions& options, const Manifest& build, const Manifest& packages,
                                  const std::filesystem::path& root);

}
