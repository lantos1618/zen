#include "package.hpp"

#include "driver.hpp"

#include <spawn.h>
#include <sys/wait.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <set>
#include <unordered_map>
#include <utility>

extern char** environ;

namespace zen {
namespace {

namespace fs = std::filesystem;

constexpr char c_source_extension[] = ".c";
constexpr char object_extension[] = ".o";
constexpr char archive_extension[] = ".a";
constexpr char archive_prefix[] = "lib";
constexpr char native_object_infix[] = ".native.";
constexpr char harness_object_suffix[] = ".harness";
constexpr char build_directory_name[] = "build";
constexpr char objects_directory_name[] = "obj";
constexpr char targets_directory_name[] = "targets";
constexpr char build_directory_template[] = "zen-package.XXXXXX";

enum class NativeLanguage { C, Cxx };
struct NativeSource { fs::path path; NativeLanguage language; };
struct TestPlan { fs::path harness; };

struct TargetPlan {
    std::string name;
    fs::path source;
    std::variant<StaticLibrary, Executable, TestPlan> kind;
    std::optional<fs::path> header;
    std::vector<std::size_t> dependencies;
    std::vector<NativeSource> native_sources;
    std::vector<fs::path> include_dirs;
};

struct BuildPlan {
    std::vector<TargetPlan> targets;
    std::vector<std::size_t> order;
};

void resolve_native_inputs(TargetPlan& entry, const NativeInputs& native,
                           std::string_view source, const fs::path& root) {
    std::set<fs::path> seen;
    for (const auto span : native.native_sources) {
        auto path = root / source_text(source, span);
        const auto extension = path.extension();
        const bool cxx = extension == ".cpp" || extension == ".cc" || extension == ".cxx";
        if (!cxx && extension != c_source_extension) throw Diagnostic{DiagnosticCode::InvalidPackageNativeSource, span};
        if (!fs::is_regular_file(path)) throw Diagnostic{DiagnosticCode::MissingPackageFile, span};
        if (!seen.insert(fs::canonical(path)).second) throw Diagnostic{DiagnosticCode::DuplicatePackageNativeSource, span};
        entry.native_sources.push_back({std::move(path), cxx ? NativeLanguage::Cxx : NativeLanguage::C});
    }
    for (const auto span : native.include_dirs) {
        auto path = root / source_text(source, span);
        if (!fs::is_directory(path)) throw Diagnostic{DiagnosticCode::MissingPackageIncludeDir, span};
        entry.include_dirs.push_back(std::move(path));
    }
}

BuildPlan resolve_package(const PackageTargets& declarations, std::string_view source, const fs::path& root) {
    BuildPlan plan;
    plan.targets.reserve(declarations.size());
    plan.order.reserve(declarations.size());
    std::unordered_map<std::string_view, std::size_t> names;
    for (std::size_t i = 0; i < declarations.size(); ++i) {
        const auto name = declarations[i].name;
        if (!names.emplace(source_text(source, name), i).second) {
            throw Diagnostic{DiagnosticCode::DuplicatePackageTarget, name};
        }
    }

    std::vector<std::vector<std::size_t>> dependents(declarations.size());
    std::vector<std::size_t> pending(declarations.size());
    for (std::size_t i = 0; i < declarations.size(); ++i) {
        const auto& target = declarations[i];
        TargetPlan entry{std::string(source_text(source, target.name)), root / source_text(source, target.source),
                         StaticLibrary{}, {}, {}, {}, {}};
        if (const auto* test = std::get_if<TestTarget>(&target.kind)) {
            entry.kind = TestPlan{root / source_text(source, test->harness)};
        } else if (std::holds_alternative<Executable>(target.kind)) {
            entry.kind = Executable{};
        }
        if (target.native.header) entry.header = root / source_text(source, *target.native.header);
        resolve_native_inputs(entry, target.native, source, root);
        std::set<std::size_t> seen;
        for (const auto dependency : target.dependencies) {
            const auto found = names.find(source_text(source, dependency));
            if (found == names.end()) throw Diagnostic{DiagnosticCode::UnknownPackageDependency, dependency};
            if (!seen.insert(found->second).second) {
                throw Diagnostic{DiagnosticCode::DuplicatePackageDependency, dependency};
            }
            entry.dependencies.push_back(found->second);
            dependents[found->second].push_back(i);
        }
        pending[i] = entry.dependencies.size();
        if (pending[i] == 0) plan.order.push_back(i);
        plan.targets.push_back(std::move(entry));
    }

    for (std::size_t i = 0; i < plan.order.size(); ++i) {
        for (const auto dependent : dependents[plan.order[i]]) {
            if (--pending[dependent] == 0) plan.order.push_back(dependent);
        }
    }
    if (plan.order.size() != declarations.size()) {
        throw Diagnostic{DiagnosticCode::PackageDependencyCycle, {}};
    }

    for (std::size_t i = 0; i < declarations.size(); ++i) {
        const auto& target = declarations[i];
        const auto& entry = plan.targets[i];
        for (std::size_t j = 0; j < entry.dependencies.size(); ++j) {
            if (std::holds_alternative<StaticLibrary>(entry.kind) ||
                !std::holds_alternative<StaticLibrary>(plan.targets[entry.dependencies[j]].kind)) {
                throw Diagnostic{DiagnosticCode::UnsupportedPackageDependency, target.dependencies[j]};
            }
        }
        if (!fs::is_regular_file(entry.source)) {
            throw Diagnostic{DiagnosticCode::MissingPackageFile, target.source};
        }
        if (entry.header && !fs::is_regular_file(*entry.header)) {
            throw Diagnostic{DiagnosticCode::MissingPackageFile, *target.native.header};
        }
        const auto* test = std::get_if<TestPlan>(&entry.kind);
        if (test && (test->harness.extension() != c_source_extension || !fs::is_regular_file(test->harness))) {
            throw Diagnostic{DiagnosticCode::MissingPackageFile, std::get<TestTarget>(target.kind).harness};
        }
    }
    return plan;
}

// Each invocation owns its artifacts so failures and concurrent builds cannot mix outputs.
struct BuildDirectory {
    explicit BuildDirectory(const fs::path& root) : path((root / build_directory_template).string()) {
        fs::create_directories(root);
        if (!::mkdtemp(path.data())) throw std::system_error(errno, std::generic_category(), path);
    }

    BuildDirectory(const BuildDirectory&) = delete;
    BuildDirectory& operator=(const BuildDirectory&) = delete;

    ~BuildDirectory() {
        if (!keep) {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    }

    std::string path;
    bool keep = false;
};

const char* tool(const char* variable, const char* fallback) {
    const auto* value = std::getenv(variable);
    return value && *value ? value : fallback;
}

const char* compiler(NativeLanguage language) {
    return language == NativeLanguage::Cxx ? tool("CXX", "c++") : tool("CC", "cc");
}

bool run(std::vector<std::string> command) {
    std::vector<char*> argv;
    for (auto& word : command) argv.push_back(word.data());
    argv.push_back(nullptr);

    pid_t pid;
    const auto error = ::posix_spawnp(&pid, argv.front(), nullptr, nullptr, argv.data(), environ);
    if (error) throw std::system_error(error, std::generic_category(), command.front());

    int status;
    while (::waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) throw std::system_error(errno, std::generic_category(), command.front());
    }
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) return true;
    const auto reason = WIFEXITED(status) ? " exited with status " + std::to_string(WEXITSTATUS(status))
                                         : " did not exit normally";
    write_driver_error(std::cerr, DriverError::Build, command.front() + reason);
    return false;
}

bool compile_object(const PackageOptions& options, NativeLanguage language, const fs::path& source,
                    const fs::path& object, const std::vector<fs::path>& include_dirs) {
    const bool cxx = language == NativeLanguage::Cxx;
    const auto& flags = cxx ? options.cxx_flags : options.c_flags;
    std::vector<std::string> command{compiler(language)};
    command.insert(command.end(), flags.begin(), flags.end());
    command.emplace_back(cxx ? "-std=c++17" : "-std=c11");
    for (const auto& dir : include_dirs) {
        command.emplace_back("-I");
        command.push_back(dir.string());
    }
    command.insert(command.end(), {"-c", source.string(), "-o", object.string()});
    return run(std::move(command));
}

bool uses_cxx(const TargetPlan& target) {
    return std::any_of(target.native_sources.begin(), target.native_sources.end(),
                       [](const NativeSource& source) { return source.language == NativeLanguage::Cxx; });
}

bool link_binary(const PackageOptions& options, NativeLanguage language, const std::vector<fs::path>& inputs,
                 const fs::path& executable) {
    std::vector<std::string> command{compiler(language)};
    if (language == NativeLanguage::C) command.insert(command.end(), options.c_flags.begin(), options.c_flags.end());
    for (const auto& input : inputs) command.push_back(input.string());
    command.insert(command.end(), {"-o", executable.string()});
    command.insert(command.end(), options.link_flags.begin(), options.link_flags.end());
    return run(std::move(command));
}

fs::path archive_path(const fs::path& directory, const TargetPlan& target) {
    return directory / (archive_prefix + target.name + archive_extension);
}

struct BuildPaths {
    fs::path objects;
    fs::path targets;
};

std::optional<std::vector<fs::path>> compile_target_objects(const PackageOptions& options, const BuildPlan& plan,
                                                           const TargetPlan& target, const BuildPaths& paths) {
    const auto output = paths.targets / target.name;
    fs::create_directory(output);
    const auto c = output / (target.name + c_source_extension);
    const auto header = output / (target.name + interface_extension);
    DriverOptions compile_options{Emit::C, target.source.c_str(), c.c_str(), nullptr};
    auto& interfaces = compile_options.package_interfaces.emplace();
    for (const auto dependency : target.dependencies) {
        const auto& item = plan.targets[dependency];
        const auto directory = paths.targets / item.name;
        interfaces.push_back({item.name, (directory / (item.name + interface_extension)).string()});
    }
    if (std::holds_alternative<StaticLibrary>(target.kind)) compile_options.emit = LibraryOutput{header.c_str()};
    if (std::holds_alternative<Executable>(target.kind)) compile_options.emit = ExecutableOutput{};
    if (target.header) compile_options.header = target.header->c_str();
    if (compile(compile_options) != 0) return std::nullopt;

    const auto object = paths.objects / (target.name + object_extension);
    if (!compile_object(options, NativeLanguage::C, c, object, target.include_dirs)) return std::nullopt;
    std::vector<fs::path> inputs{object};
    for (std::size_t i = 0; i < target.native_sources.size(); ++i) {
        const auto& native = target.native_sources[i];
        const auto native_object = paths.objects / (target.name + native_object_infix + std::to_string(i) + object_extension);
        if (!compile_object(options, native.language, native.path, native_object, target.include_dirs)) return std::nullopt;
        inputs.push_back(native_object);
    }
    if (const auto* test = std::get_if<TestPlan>(&target.kind)) {
        const auto harness = paths.objects / (target.name + harness_object_suffix + object_extension);
        if (!compile_object(options, NativeLanguage::C, test->harness, harness, {})) return std::nullopt;
        inputs.insert(inputs.begin(), harness);
    }
    return inputs;
}

bool link_target(const PackageOptions& options, const BuildPlan& plan, const TargetPlan& target,
                 const fs::path& targets, std::vector<fs::path> inputs) {
    const auto output = targets / target.name;
    if (std::holds_alternative<StaticLibrary>(target.kind)) {
        std::vector<std::string> archiver{tool("AR", "ar"), "rcs", archive_path(output, target).string()};
        for (const auto& input : inputs) archiver.push_back(input.string());
        return run(std::move(archiver));
    }
    bool cxx = uses_cxx(target);
    for (const auto dependency : target.dependencies) {
        const auto& item = plan.targets[dependency];
        inputs.push_back(archive_path(targets / item.name, item));
        cxx |= uses_cxx(item);
    }
    const auto language = cxx ? NativeLanguage::Cxx : NativeLanguage::C;
    return link_binary(options, language, inputs, output / target.name);
}

int run_plan(const PackageOptions& options, const BuildPlan& plan, const fs::path& package_root) {
    const bool testing = options.action == PackageAction::Test;
    const bool keep = options.output_root || !testing;
    const auto root = options.output_root ? fs::absolute(options.output_root)
        : testing ? fs::temp_directory_path() : package_root / build_directory_name;
    BuildDirectory directory(root);
    const fs::path build = directory.path;
    const BuildPaths paths{build / objects_directory_name, build / targets_directory_name};
    fs::create_directory(paths.objects);
    fs::create_directory(paths.targets);
    std::vector<fs::path> tests;
    for (const auto index : plan.order) {
        const auto& target = plan.targets[index];
        auto inputs = compile_target_objects(options, plan, target, paths);
        if (!inputs || !link_target(options, plan, target, paths.targets, std::move(*inputs))) return 1;
        if (testing && std::holds_alternative<TestPlan>(target.kind)) {
            tests.push_back(paths.targets / target.name / target.name);
        }
    }
    for (const auto& test : tests) {
        if (!run({test.string()})) return 1;
    }
    directory.keep = keep;
    if (keep) std::cout << directory.path << '\n';
    return 0;
}

}  // namespace

int execute_package(const PackageOptions& options, std::string_view source, const PackageTargets& targets) try {
    const auto root = fs::absolute(options.manifest).parent_path();
    const auto plan = resolve_package(targets, source, root);
    return run_plan(options, plan, root);
} catch (const Diagnostic& error) {
    write_diagnostic(std::cerr, options.manifest, source, error);
    return 1;
}

}  // namespace zen
