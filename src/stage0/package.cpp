#include "package.hpp"

#include "driver.hpp"
#include "../host/zen_host_git.h"
#include "../host/zen_host_tools.h"
#include "../host/zen_std.h"

#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

extern char** environ;

namespace zen {
namespace {

namespace fs = std::filesystem;

constexpr char c_source_extension[] = ".c";
constexpr char assembly_extension[] = ".S";

TargetOs package_os() {
    const std::string_view target = zen_host_target();
    const auto os = target.substr(0, target.find('_'));
    for (const auto& entry : target_os_names)
        if (entry.option == os) return entry.os;
    return TargetOs::Posix;
}
constexpr char zen_source_extension[] = ".z";
constexpr char modules_directory[] = "modules";
constexpr char standard_directory[] = "std";
constexpr char math_module[] = "math";
constexpr char math_library[] = "-lm";
constexpr char native_directory[] = "native";
constexpr char fetch_prefix[] = ".fetch-";
constexpr char fetch_error[] = "could not fetch pinned package ";
constexpr char ambiguous_import[] = "ambiguous package import ";
constexpr char cyclic_import[] = "package dependency cycle at ";
constexpr std::string_view identifier_characters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789";
constexpr const char* cxx_source_extensions[] = {".cpp", ".cc", ".cxx"};
constexpr char object_extension[] = ".o";
constexpr char archive_extension[] = ".a";
constexpr char archive_prefix[] = "lib";
constexpr char native_object_infix[] = ".native.";
constexpr char harness_object_suffix[] = ".harness";
constexpr char build_directory_name[] = "build/packages";
constexpr char objects_directory_name[] = "obj";
constexpr char targets_directory_name[] = "targets";
constexpr char build_directory_template[] = "zen-package.XXXXXX";
constexpr char output_flag[] = "-o";
constexpr char compile_flag[] = "-c";
constexpr char include_flag[] = "-I";
constexpr char cxx_standard[] = "-std=c++17";
constexpr char c_standard[] = "-std=c11";
constexpr char archive_flags[] = "rcs";
constexpr char exit_status[] = " exited with status ";
constexpr char abnormal_exit[] = " did not exit normally";

struct Tool { const char* environment; const char* fallback; };
constexpr Tool cxx_compiler{"CXX", "c++"};
constexpr Tool c_compiler{"CC", "cc"};
constexpr Tool archive_tool{"AR", "ar"};

enum class NativeLanguage { C, Cxx };
struct NativeSource { fs::path path; NativeLanguage language; };
struct TestPlan { fs::path harness; };

struct TargetPlan {
    std::string name;
    fs::path source;
    std::variant<StaticLibrary, Executable, TestPlan> kind;
    std::optional<fs::path> header;
    std::vector<std::size_t> dependencies;
    std::vector<std::size_t> libraries;
    std::set<fs::path> standard;
    std::vector<NativeSource> native_sources;
    std::vector<fs::path> include_dirs;
    std::vector<std::string> system_libraries;
    std::optional<fs::path> local;
    bool fetch;
};

using Packages = std::map<std::string, fs::path, std::less<>>;
struct BuildPlan {
    std::vector<TargetPlan> targets;
    std::vector<std::size_t> order;
    Packages packages;
};

void resolve_native_inputs(TargetPlan& entry, const NativeInputs& native,
                           std::string_view source, const fs::path& root) {
    std::set<fs::path> seen;
    for (const auto span : native.native_sources) {
        auto path = root / source_text(source, span);
        const auto extension = path.extension();
        const bool cxx = std::any_of(std::begin(cxx_source_extensions), std::end(cxx_source_extensions),
                                     [&](const char* suffix) { return extension == suffix; });
        if (!cxx && extension != c_source_extension && extension != assembly_extension) throw Diagnostic{DiagnosticCode::InvalidPackageNativeSource, span};
        if (!fs::is_regular_file(path)) throw Diagnostic{DiagnosticCode::MissingPackageFile, span};
        if (!seen.insert(fs::canonical(path)).second) throw Diagnostic{DiagnosticCode::DuplicatePackageNativeSource, span};
        entry.native_sources.push_back({std::move(path), cxx ? NativeLanguage::Cxx : NativeLanguage::C});
    }
    for (const auto span : native.include_dirs) {
        auto path = root / source_text(source, span);
        if (!fs::is_directory(path)) throw Diagnostic{DiagnosticCode::MissingPackageIncludeDir, span};
        entry.include_dirs.push_back(std::move(path));
    }
    for (const auto span : native.libraries) entry.system_libraries.emplace_back(source_text(source, span));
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
        TargetPlan entry{};
        entry.name = source_text(source, target.name);
        entry.source = root / source_text(source, target.source);
        entry.fetch = target.fetch;
        if (target.local) {
            entry.local = root / source_text(source, *target.local);
            if (!fs::is_directory(*entry.local)) throw Diagnostic{DiagnosticCode::MissingPackageIncludeDir, *target.local};
        }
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
            if (!std::holds_alternative<StaticLibrary>(plan.targets[entry.dependencies[j]].kind)) {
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
    // Source visibility follows direct edges. Linkers need every reachable
    // archive once, with consumers before their providers (also for diamonds).
    for (const auto index : plan.order) {
        auto& target = plan.targets[index];
        if (target.dependencies.empty()) continue;
        std::set<std::size_t> reachable;
        for (const auto dependency : target.dependencies) {
            const auto& library = plan.targets[dependency];
            reachable.insert(dependency);
            reachable.insert(library.libraries.begin(), library.libraries.end());
        }
        for (auto it = plan.order.rbegin(); it != plan.order.rend(); ++it) {
            if (reachable.count(*it)) target.libraries.push_back(*it);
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

const char* tool(Tool command) {
    const auto* value = std::getenv(command.environment);
    return value && *value ? value : command.fallback;
}

const char* compiler(NativeLanguage language) {
    return language == NativeLanguage::Cxx ? tool(cxx_compiler) : tool(c_compiler);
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
    const auto reason = WIFEXITED(status) ? exit_status + std::to_string(WEXITSTATUS(status))
                                         : abnormal_exit;
    write_driver_error(std::cerr, DriverError::Build, command.front() + reason);
    return false;
}

struct TargetFlags {
    const PackageOptions& options;
    c_package packages{};
    bool link_math = false;

    explicit TargetFlags(const PackageOptions& options) : options(options) {}
    TargetFlags(const TargetFlags&) = delete;
    TargetFlags& operator=(const TargetFlags&) = delete;
    ~TargetFlags() { release_c_package(&packages); }

    bool discover(BuildPlan& plan, TargetPlan& target) {
        std::vector<char*> names;
        if (options.library) names.push_back(options.library);
        const auto append = [&](TargetPlan& item) {
            for (auto& library : item.system_libraries) names.push_back(library.data());
        };
        append(target);
        for (const auto dependency : target.libraries) append(plan.targets[dependency]);
        names.push_back(nullptr);
        return discover_c_packages(&packages, names.data());
    }
};

bool compile_object(const TargetFlags& target, NativeLanguage language, const fs::path& source,
                    const fs::path& object, const std::vector<fs::path>& include_dirs) {
    const bool cxx = language == NativeLanguage::Cxx;
    const auto& flags = cxx ? target.options.cxx_flags : target.options.c_flags;
    std::vector<std::string> command{compiler(language)};
    command.insert(command.end(), flags.begin(), flags.end());
    command.emplace_back(cxx ? cxx_standard : c_standard);
    for (auto arg = target.packages.cflags; arg && *arg; ++arg) command.emplace_back(*arg);
    for (const auto& dir : include_dirs) {
        command.emplace_back(include_flag);
        command.push_back(dir.string());
    }
    command.insert(command.end(), {compile_flag, source.string(), output_flag, object.string()});
    return run(std::move(command));
}

bool uses_cxx(const TargetPlan& target) {
    return std::any_of(target.native_sources.begin(), target.native_sources.end(),
                       [](const NativeSource& source) { return source.language == NativeLanguage::Cxx; });
}

bool link_binary(const TargetFlags& target, NativeLanguage language, const std::vector<fs::path>& inputs,
                 const fs::path& executable) {
    const auto& options = target.options;
    std::vector<std::string> command{compiler(language)};
    if (language == NativeLanguage::C) command.insert(command.end(), options.c_flags.begin(), options.c_flags.end());
    for (const auto& input : inputs) command.push_back(input.string());
    command.insert(command.end(), {output_flag, executable.string()});
    if (target.link_math) command.emplace_back(math_library);
    command.insert(command.end(), options.link_flags.begin(), options.link_flags.end());
    for (auto arg = target.packages.libs; arg && *arg; ++arg) command.emplace_back(*arg);
    return run(std::move(command));
}

fs::path archive_path(const fs::path& directory, const TargetPlan& target) {
    return directory / (archive_prefix + target.name + archive_extension);
}

struct BuildPaths {
    fs::path objects;
    fs::path targets;

    fs::path interface_for(const TargetPlan& target) const {
        return targets / target.name / (target.name + interface_extension);
    }
};

std::optional<std::string> use_standard(std::string_view name, std::set<fs::path>& headers) {
    auto path = standard_interface(name);
    if (path) headers.emplace(*path);
    return path;
}

// Standard imports always use the installed interface, even when an explicit
// library already provides the implementation. Cache compiled files per build.
class StandardObjects {
    struct Object { fs::path path; std::set<fs::path> imports; };
    std::map<fs::path, Object> compiled_;
    TargetFlags flags_;
    fs::path directory_;

    bool build(Object& object, const fs::path& source, const fs::path& native) {
        auto c = source;
        if (source.extension() == zen_source_extension) {
            c = directory_ / (source.stem().string() + c_source_extension);
            DriverOptions options{Emit::C, source.c_str(), c.c_str(), nullptr};
            options.target_os = package_os();
            options.package_import = [&](ImportScope scope, std::string_view name, const char*) {
                return scope == ImportScope::Standard ? use_standard(name, object.imports) : std::nullopt;
            };
            if (compile(options)) return false;
        }
        object.path = directory_ / (source.filename().string() + object_extension);
        return compile_object(flags_, NativeLanguage::C, c, object.path, {native});
    }

public:
    StandardObjects(const PackageOptions& options, const BuildPaths& paths)
        : flags_(options), directory_(paths.objects / standard_directory) {}

    bool append(const TargetPlan& target, const BuildPlan& plan, std::vector<fs::path>& inputs, TargetFlags& flags) {
        std::set<fs::path> required = target.standard;
        for (const auto dependency : target.libraries) {
            const auto& headers = plan.targets[dependency].standard;
            required.insert(headers.begin(), headers.end());
        }
        if (required.empty()) return true;
        fs::create_directory(directory_);
        std::set<fs::path> provided;
        const auto record = [&](const TargetPlan& item) {
            provided.insert(fs::canonical(item.source));
            for (const auto& file : item.native_sources) provided.insert(fs::canonical(file.path));
        };
        record(target);
        for (const auto dependency : target.libraries) record(plan.targets[dependency]);

        // A .zh may be provided entirely by another module's native source.
        std::vector<fs::path> queue(required.begin(), required.end());
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const auto native = queue[i].parent_path() / native_directory;
            const auto name = queue[i].stem().string();
            if (name == math_module && package_os() == TargetOs::Linux) flags.link_math = true;
            for (const auto& source : {queue[i].parent_path() / (name + zen_source_extension),
                                       native / (name + c_source_extension), native / (name + assembly_extension)}) {
                if (!fs::is_regular_file(source)) continue;
                const auto key = fs::canonical(source);
                if (!provided.insert(key).second) continue;
                auto [item, inserted] = compiled_.try_emplace(key);
                auto& object = item->second;
                if (inserted && !build(object, source, native)) return false;
                if (!std::holds_alternative<StaticLibrary>(target.kind)) inputs.push_back(object.path);
                for (const auto& dependency : object.imports) {
                    if (required.insert(dependency).second) queue.push_back(dependency);
                }
            }
        }
        return true;
    }
};

// A target owns its import bindings. An imported source is compiled once,
// on first use, and publishes its interface only after compilation succeeds.
class PackageImports {
    struct Module { fs::path source; bool remote; bool ready = false; };
    const TargetFlags& flags_;
    const BuildPlan& plan_;
    TargetPlan& target_;
    const BuildPaths& paths_;
    fs::path directory_;
    std::map<std::string, Module, std::less<>> modules_;
    using Sources = std::multimap<std::string, fs::path, std::less<>>;
    Sources local_;
    std::optional<Sources> exports_;

    std::optional<fs::path> local_source(ImportScope scope, std::string_view name, const char* caller) {
        std::optional<fs::path> found;
        const bool aggregate = scope == ImportScope::Aggregate;
        if (aggregate && !exports_) {
            exports_.emplace();
            for (const auto& [module, path] : local_) {
                for (const auto& symbol : module_exports(path.c_str())) exports_->emplace(symbol, path);
            }
        }
        auto [first, last] = (aggregate ? *exports_ : local_).equal_range(name);
        for (; first != last; ++first) {
            if (aggregate && fs::equivalent(first->second, caller)) continue;
            if (found) return ambiguous(name);
            found = first->second;
        }
        return found;
    }

    static std::nullopt_t ambiguous(std::string_view name) {
        write_driver_error(std::cerr, DriverError::Build, ambiguous_import + std::string(name));
        return std::nullopt;
    }

    std::optional<std::string> load(const std::string& name, const fs::path& source, bool remote) {
        const auto header = directory_ / (name + interface_extension);
        auto [position, inserted] = modules_.try_emplace(name, Module{source, remote});
        auto& module = position->second;
        if (!inserted) {
            if (module.source != source || module.remote != remote) return ambiguous(name);
            if (module.ready) return header.string();
            write_driver_error(std::cerr, DriverError::Build, cyclic_import + name);
            return std::nullopt;
        }
        // A declared dependency already owns its logical interface name.
        for (auto dependency : target_.dependencies) {
            if (plan_.targets[dependency].name == name) return ambiguous(name);
        }
        if (fs::exists(header)) return ambiguous(name);
        fs::create_directory(directory_);
        const auto c = directory_ / (name + c_source_extension);
        const auto object = directory_ / (name + object_extension);
        DriverOptions options{LibraryOutput{header.c_str(), true}, source.c_str(), c.c_str(), nullptr};
        options.target_os = package_os();
        options.package_import = [this, remote](ImportScope scope, std::string_view symbol, const char* caller) {
            if (remote && scope != ImportScope::Standard) return std::optional<std::string>{};
            return resolve(scope, symbol, caller);
        };
        if (compile(options) || !compile_object(flags_, NativeLanguage::C, c, object, target_.include_dirs))
            return std::nullopt;
        objects.push_back(object);
        module.ready = true;
        return header.string();
    }

public:
    std::vector<fs::path> objects;

    PackageImports(const TargetFlags& flags, const BuildPlan& plan, TargetPlan& target, const BuildPaths& paths)
        : flags_(flags), plan_(plan), target_(target), paths_(paths),
          directory_(paths.targets / target.name / modules_directory) {
        if (!target.local) return;
        for (const auto& entry : fs::recursive_directory_iterator(*target.local)) {
            if (entry.is_symlink() || entry.path().extension() != zen_source_extension || !entry.is_regular_file()) continue;
            const auto name = entry.path().stem().string();
            if (name.empty() || ('0' <= name.front() && name.front() <= '9') ||
                name.find_first_not_of(identifier_characters) != std::string::npos)
                continue;
            if (!fs::equivalent(entry.path(), target.source)) local_.emplace(name, entry.path());
        }
    }

    std::optional<std::string> resolve(ImportScope scope, std::string_view name, const char* caller) {
        if (scope == ImportScope::Standard) return use_standard(name, target_.standard);
        if (scope == ImportScope::Remote) {
            const auto package = plan_.packages.find(name);
            if (!target_.fetch || package == plan_.packages.end()) return std::nullopt;
            return load(package->first, package->second, true);
        }
        if (scope == ImportScope::Local) {
            // A published interface is checked in the declaring library's
            // dependency scope. Its dependencies do not leak to the importer.
            const auto* owner = &target_;
            for (const auto index : target_.libraries) {
                if (paths_.interface_for(plan_.targets[index]) != caller) continue;
                owner = &plan_.targets[index];
                break;
            }
            for (const auto dependency : owner->dependencies) {
                const auto& item = plan_.targets[dependency];
                if (item.name == name) return paths_.interface_for(item).string();
            }
            if (owner != &target_) return std::nullopt;
        }
        const auto source = local_source(scope, name, caller);
        if (!source) return std::nullopt;
        return load(source->stem().string(), *source, false);
    }
};

std::optional<std::vector<fs::path>> compile_target_objects(const TargetFlags& flags, const BuildPlan& plan,
                                                           TargetPlan& target, const BuildPaths& paths) {
    const auto output = paths.targets / target.name;
    fs::create_directory(output);
    const auto c = output / (target.name + c_source_extension);
    const auto header = paths.interface_for(target);
    DriverOptions compile_options{Emit::C, target.source.c_str(), c.c_str(), nullptr};
    compile_options.target_os = package_os();
    PackageImports imports(flags, plan, target, paths);
    compile_options.package_import = [&](ImportScope scope, std::string_view symbol, const char* caller) {
        return imports.resolve(scope, symbol, caller);
    };
    if (std::holds_alternative<StaticLibrary>(target.kind)) compile_options.emit = LibraryOutput{header.c_str()};
    if (std::holds_alternative<Executable>(target.kind)) compile_options.emit = ExecutableOutput{};
    if (target.header) compile_options.header = target.header->c_str();
    if (compile(compile_options) != 0) return std::nullopt;

    const auto object = paths.objects / (target.name + object_extension);
    if (!compile_object(flags, NativeLanguage::C, c, object, target.include_dirs)) return std::nullopt;
    auto inputs = std::move(imports.objects);
    inputs.push_back(object);
    for (std::size_t i = 0; i < target.native_sources.size(); ++i) {
        const auto& native = target.native_sources[i];
        const auto native_object = paths.objects / (target.name + native_object_infix + std::to_string(i) + object_extension);
        if (!compile_object(flags, native.language, native.path, native_object, target.include_dirs)) return std::nullopt;
        inputs.push_back(native_object);
    }
    if (const auto* test = std::get_if<TestPlan>(&target.kind)) {
        const auto harness = paths.objects / (target.name + harness_object_suffix + object_extension);
        if (!compile_object(flags, NativeLanguage::C, test->harness, harness, {})) return std::nullopt;
        inputs.insert(inputs.begin(), harness);
    }
    return inputs;
}

bool link_target(const TargetFlags& flags, const BuildPlan& plan, const TargetPlan& target,
                 const fs::path& targets, std::vector<fs::path> inputs) {
    const auto output = targets / target.name;
    if (std::holds_alternative<StaticLibrary>(target.kind)) {
        std::vector<std::string> archiver{tool(archive_tool), archive_flags, archive_path(output, target).string()};
        for (const auto& input : inputs) archiver.push_back(input.string());
        return run(std::move(archiver));
    }
    bool cxx = uses_cxx(target);
    for (const auto dependency : target.libraries) {
        const auto& item = plan.targets[dependency];
        inputs.push_back(archive_path(targets / item.name, item));
        cxx |= uses_cxx(item);
    }
    const auto language = cxx ? NativeLanguage::Cxx : NativeLanguage::C;
    return link_binary(flags, language, inputs, output / target.name);
}

bool fetch_packages(Packages& packages, const Manifest& external, const fs::path& root, const fs::path& build) {
    const auto word = [&](Span span) { return std::string(source_text(external.source, span)); };
    for (const auto& item : external.targets) {
        const auto name = word(item.name);
        const auto source = word(item.source);
        auto path = root / source;
        if (packages.count(name)) {
            write_driver_error(std::cerr, DriverError::Build, ambiguous_import + name);
            return false;
        }
        if (item.git) {
            path = build / (fetch_prefix + std::to_string(packages.size()) + zen_source_extension);
            if (!zen_fetch_package(path.c_str(), word(item.git->url).c_str(), word(item.git->commit).c_str(), source.c_str())) {
                write_driver_error(std::cerr, DriverError::Build, fetch_error + name);
                return false;
            }
        }
        if (!fs::is_regular_file(path)) {
            write_driver_error(std::cerr, DriverError::Build, path.string());
            return false;
        }
        packages.emplace(name, std::move(path));
    }
    return true;
}

int run_plan(const PackageOptions& options, BuildPlan& plan, const fs::path& package_root, const Manifest& external) {
    const bool testing = options.action == PackageAction::Test;
    const bool keep = options.output_root || !testing;
    const auto root = options.output_root ? fs::absolute(options.output_root)
        : testing ? fs::temp_directory_path() : package_root / build_directory_name;
    BuildDirectory directory(root);
    const fs::path build = directory.path;
    if (!fetch_packages(plan.packages, external, package_root, build)) return 1;
    const BuildPaths paths{build / objects_directory_name, build / targets_directory_name};
    fs::create_directory(paths.objects);
    fs::create_directory(paths.targets);
    StandardObjects standard(options, paths);
    std::vector<fs::path> tests;
    for (const auto index : plan.order) {
        auto& target = plan.targets[index];
        TargetFlags flags(options);
        if (!flags.discover(plan, target)) return 1;
        auto inputs = compile_target_objects(flags, plan, target, paths);
        if (!inputs || !standard.append(target, plan, *inputs, flags) ||
            !link_target(flags, plan, target, paths.targets, std::move(*inputs))) return 1;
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

int execute_package(const PackageOptions& options, const Manifest& build, const Manifest& packages,
                    const std::filesystem::path& root) try {
    auto plan = resolve_package(build.targets, build.source, root);
    return run_plan(options, plan, root, packages);
} catch (const Diagnostic& error) {
    write_diagnostic(std::cerr, options.manifest, build.source, error);
    return 1;
}

}  // namespace zen
