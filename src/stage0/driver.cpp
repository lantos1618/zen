#include "driver.hpp"

#include "diagnostic.hpp"
#include "emit_header.hpp"
#include "package.hpp"
#include "../host/zen_std.h"

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <variant>

extern "C" const TSLanguage* tree_sitter_zen();

namespace zen {

std::optional<std::string> standard_interface(std::string_view name) {
    const auto* root = zen_std_root();
    if (!root) return std::nullopt;
    const auto path = (std::filesystem::path(root) / name).replace_extension(interface_extension);
    if (!std::filesystem::is_regular_file(path)) return std::nullopt;
    return path.string();
}

namespace {

constexpr auto implementation_extension = ".z";
constexpr auto package_declarations = "packages.z";
constexpr std::string_view header_separator = "\n";
constexpr std::string_view entry_name = "main";
constexpr std::string_view standard_output = "stdout";
constexpr std::string_view entry_adapter = R"c(
int main(void) {
#if defined(ZENRT_USES_FLOATS)
#if !defined(__linux__) || !defined(__aarch64__)
#error "Zen float executables require the Linux AArch64 entry profile"
#endif
    uint64_t fpcr, fpsr, active;
    __asm__ volatile("mrs %0, fpcr\n\tmrs %1, fpsr" : "=r"(fpcr), "=r"(fpsr));
    __asm__ volatile("msr fpcr, xzr\n\tmsr fpsr, xzr\n\tisb" ::: "memory");
    __asm__ volatile("mrs %0, fpcr" : "=r"(active));
    uint8_t (*volatile entry)(void) = zen_main;
    const int status = active == 0 ? entry() : 1;
    __asm__ volatile("msr fpcr, %0\n\tmsr fpsr, %1\n\tisb" :: "r"(fpcr), "r"(fpsr) : "memory");
    return status;
#else
    return zen_main();
#endif
}
)c";

std::string read_source(const char* path) {
    std::ifstream input;
    errno = 0;
    input.open(path, std::ios::binary);
    if (!input) fail_io(IoOperation::OpenInput, path, {errno, std::generic_category()});
    try {
        return std::string(std::istreambuf_iterator<char>(input), {});
    } catch (const std::ios_base::failure& error) {
        fail_io(IoOperation::ReadInput, path, error.code());
    }
}

using Parser = std::unique_ptr<TSParser, decltype(&ts_parser_delete)>;
using Tree = std::unique_ptr<TSTree, decltype(&ts_tree_delete)>;
constexpr auto max_source_size = std::numeric_limits<std::uint32_t>::max();

Parser make_parser() {
    Parser parser(ts_parser_new(), ts_parser_delete);
    if (!parser) throw std::bad_alloc();
    if (!ts_parser_set_language(parser.get(), tree_sitter_zen())) {
        fail_internal(InternalErrorCode::ParserInitializationFailed);
    }
    return parser;
}

Tree parse_tree(TSParser* parser, std::string_view source, const TSRange* range = nullptr) {
    if (range && !ts_parser_set_included_ranges(parser, range, 1)) {
        fail_internal(InternalErrorCode::ParserInitializationFailed);
    }
    Tree tree(
        ts_parser_parse_string(parser, nullptr, source.data(),
                               static_cast<std::uint32_t>(source.size())),
        ts_tree_delete);
    if (range) ts_parser_set_included_ranges(parser, nullptr, 0);
    if (!tree) fail_internal(InternalErrorCode::MissingSyntaxTree);
    return tree;
}

template <typename Source, typename ReadSyntax>
auto parse_source(TSParser* parser, Source&& source, ReadSyntax read)
    -> decltype(read(std::forward<Source>(source), TSNode{})) {
    if (source.size() > max_source_size) return Diagnostic{DiagnosticCode::SourceTooLarge, {}};
    const auto tree = parse_tree(parser, source);
    return read(std::forward<Source>(source), ts_tree_root_node(tree.get()));
}

struct ModuleFiles {
    const char* input = nullptr;
    const char* header = nullptr;
    TargetOs target_os;
    IoOperation header_conflict = IoOperation::OverwriteExplicitHeader;
    std::uint32_t header_start = 0;
    Tree header_tree{nullptr, ts_tree_delete};

    void report(std::string_view source, Diagnostic error) const {
        if (header_start && error.span.begin >= header_start) {
            error.span.begin -= header_start;
            error.span.end -= header_start;
            write_diagnostic(std::cerr, header, source.substr(header_start), error);
        } else {
            if (header_start) source = source.substr(0, header_start - header_separator.size());
            write_diagnostic(std::cerr, input, source, error);
        }
    }
};

TSPoint advance_point(TSPoint point, std::string_view text) {
    for (const char ch : text) {
        if (ch == '\n') point = {point.row + 1, 0};
        else ++point.column;
    }
    return point;
}

std::variant<Ast, Diagnostic> parse_module(TSParser* parser, ModuleFiles& files, std::string& source,
                                           SourceKind kind) {
    if (!files.header) {
        return parse_source(parser, std::move(source), [kind, os = files.target_os](std::string&& text, TSNode root) {
            return read_ast(std::move(text), root, kind, os);
        });
    }
    const auto header = read_source(files.header);
    constexpr auto max_payload = max_source_size - header_separator.size();
    if (source.size() > max_payload || header.size() > max_payload - source.size()) {
        return Diagnostic{DiagnosticCode::SourceTooLarge, {}};
    }

    // Parse separate ranges so either file's spans can index the same backing string.
    const TSRange body_range{{}, advance_point({}, source), 0, static_cast<std::uint32_t>(source.size())};
    const auto header_begin = advance_point(body_range.end_point, header_separator);
    source += header_separator;
    files.header_start = static_cast<std::uint32_t>(source.size());
    source += header;
    const TSRange header_range{header_begin, advance_point(header_begin, header), files.header_start,
                               static_cast<std::uint32_t>(source.size())};
    const auto body = parse_tree(parser, source, &body_range);
    files.header_tree = parse_tree(parser, source, &header_range);
    return read_ast(std::move(source), ts_tree_root_node(body.get()), kind, files.target_os,
                    ts_tree_root_node(files.header_tree.get()));
}

std::shared_ptr<const Ast> parse_file(TSParser* parser, ModuleFiles& files,
                                      SourceKind kind = SourceKind::Implementation) {
    auto source = read_source(files.input);
    auto parsed = parse_module(parser, files, source, kind);
    if (const auto* error = std::get_if<Diagnostic>(&parsed)) {
        files.report(source, *error);
        return {};
    }
    return std::make_shared<const Ast>(std::get<Ast>(std::move(parsed)));
}

std::optional<CheckedModule> check_file(const std::shared_ptr<const Ast>& source, const ModuleFiles& files,
                                        CheckedModule siblings,
                                        const std::vector<ModuleRange>& imports = {}) {
    auto checked = check(source, std::move(siblings), imports);
    if (const auto* error = std::get_if<Diagnostic>(&checked)) {
        files.report(source->source, *error);
        return std::nullopt;
    }
    return std::get<CheckedModule>(std::move(checked));
}

std::string sibling_path(const char* input, std::string_view name) {
    auto source = std::filesystem::path(input).parent_path() / name;
    return source.replace_extension(implementation_extension).string();
}

std::string adjacent_header(const char* input) {
    std::filesystem::path path(input);
    if (path.extension() != implementation_extension) return {};
    path.replace_extension(interface_extension);
    return std::filesystem::is_regular_file(path) ? path.string() : std::string{};
}

std::optional<std::string> module_header(TSParser* parser, const ModuleFiles& files,
                                         const Ast& ast, const CheckedModule& checked) {
    auto generated = make_header(ast, checked);
    if (const auto* error = std::get_if<Diagnostic>(&generated)) {
        files.report(ast.source, *error);
        return std::nullopt;
    }
    auto& text = std::get<std::string>(generated);
    if (!files.header) return std::move(text);
    const auto authored = std::string_view(ast.source).substr(files.header_start);
    const auto declarations = [os = files.target_os](std::string_view source, TSNode root) {
        return read_interface_declarations(source, root, os);
    };
    const auto declared = declarations(ast.source, ts_tree_root_node(files.header_tree.get()));
    if (const auto* error = std::get_if<Diagnostic>(&declared)) {
        files.report(ast.source, *error);
        return std::nullopt;
    }
    const auto exports = parse_source(parser, text, declarations);
    const auto* actual = std::get_if<InterfaceDeclarations>(&exports);
    if (!actual) fail_internal(InternalErrorCode::InvalidGeneratedHeader);
    if (*actual == std::get<InterfaceDeclarations>(declared)) return std::string(authored);
    write_diagnostic(std::cerr, files.header, authored, {DiagnosticCode::HeaderMismatch, {}});
    return std::nullopt;
}

class ImportLoader {
public:
    ImportLoader(TSParser* parser, const DriverOptions& options)
        : parser_(parser), options_(options),
          interface_only_(options.interfaces || options.package_import) {}

    std::optional<std::vector<ModuleRange>> load(const Ast& ast, const ModuleFiles& files) {
        std::vector<ModuleRange> imports;
        imports.reserve(ast.imports.size());
        for (const auto& imported : ast.imports) {
            const auto range = load_one(ast, files, imported);
            if (!range) return std::nullopt;
            imports.push_back(*range);
        }
        return imports;
    }

    CheckedModule checked;
    std::vector<std::string> paths;

private:
    std::optional<std::string> resolve(ImportScope scope, std::string_view name, const char* input) const {
        if (options_.package_import) return options_.package_import(scope, name, input);
        if (scope == ImportScope::Standard) return standard_interface(name);
        if (scope != ImportScope::Local) return std::nullopt;
        if (interface_only_) {
            return (std::filesystem::path(options_.interfaces) / name).replace_extension(interface_extension).string();
        }
        return sibling_path(input, name);
    }

    ModuleIndex end() const {
        return {checked.records.size(), checked.traits.size(), checked.functions.size(),
                checked.templates.size(), checked.generic_functions.size(), checked.variants.size(),
                checked.constants.size()};
    }

    std::optional<ModuleRange> load_one(const Ast& ast, const ModuleFiles& files, const ImportDecl& imported) {
        const auto name_span = imported.module;
        const auto name = source_text(ast.source, name_span);
        const auto path = resolve(imported.scope, name, files.input);
        if (!path) {
            files.report(ast.source, {DiagnosticCode::UndeclaredPackageImport, name_span});
            return std::nullopt;
        }
        if (imported.scope == ImportScope::Aggregate) {
            // An aggregate projects to one local import per provider.
            const auto module = std::filesystem::path(*path).stem().string();
            for (const auto& named : ast.imports) {
                if (named.scope == ImportScope::Aggregate || source_text(ast.source, named.module) != module) continue;
                const bool paired = (named.module.begin < files.header_start) != (name_span.begin < files.header_start);
                if (paired && named.scope == ImportScope::Local) continue;
                files.report(ast.source, {DiagnosticCode::DuplicateImportedModule, name_span});
                return std::nullopt;
            }
        }
        if (std::filesystem::exists(*path) && std::filesystem::equivalent(files.input, *path)) {
            files.report(ast.source, {DiagnosticCode::ImportSelf, name_span});
            return std::nullopt;
        }

        // Standalone siblings and standard interfaces share a module catalog.
        // A transitive standard import cannot replace a sibling of the same name.
        if (!interface_only_) {
            const auto [origin, added] = origins_.try_emplace(std::string(name), imported.scope);
            if (!added && origin->second != imported.scope) {
                files.report(ast.source, {DiagnosticCode::DuplicateImportedModule, name_span});
                return std::nullopt;
            }
        }
        const auto key = std::filesystem::weakly_canonical(*path).string();
        auto [position, inserted] = loaded_.try_emplace(key);
        auto& range = position->second;
        if (!inserted) {
            if (!range) files.report(ast.source, {DiagnosticCode::ImportCycle, name_span});
            return range;
        }

        const bool interface = interface_only_ || imported.scope == ImportScope::Standard;
        auto header = interface ? std::string{} : adjacent_header(path->c_str());
        ModuleFiles library{path->c_str(), header.empty() ? nullptr : header.c_str(), options_.target_os};
        const auto kind = interface ? SourceKind::Interface : SourceKind::Implementation;
        const auto source = parse_file(parser_, library, kind);
        if (!source) return std::nullopt;
        if (!interface || imported.scope == ImportScope::Standard) {
            for (const auto& dependency : source->imports) {
                if (dependency.scope == ImportScope::Standard) continue;
                const auto code = interface ? DiagnosticCode::UndeclaredPackageImport
                                            : DiagnosticCode::UnsupportedImportedModule;
                library.report(source->source, {code, dependency.module});
                return std::nullopt;
            }
        }
        if (interface && !source->natives.empty()) {
            files.report(ast.source, {DiagnosticCode::UnsupportedImportedInterface, name_span});
            return std::nullopt;
        }
        const auto dependencies = load(*source, library);
        if (!dependencies) return std::nullopt;
        const auto begin = end();
        auto result = check_file(source, library, std::move(checked), *dependencies);
        if (!result || (library.header && !module_header(parser_, library, *source, *result))) return std::nullopt;
        checked = std::move(*result);
        range = ModuleRange{begin, end()};
        if (!header.empty()) paths.push_back(std::move(header));
        paths.push_back(*path);
        return range;
    }

    TSParser* parser_;
    const DriverOptions& options_;
    bool interface_only_;
    std::unordered_map<std::string, ImportScope> origins_;
    std::unordered_map<std::string, std::optional<ModuleRange>> loaded_;
};

std::optional<Diagnostic> check_executable_main(const Ast& ast, const CheckedModule& checked) {
    auto function_index = checked.first_local_function;
    for (const auto& function : ast.functions) {
        if (!function.type_parameters.empty()) continue;
        const auto& fn = checked.functions[function_index++];
        if (fn.name != entry_name) continue;
        if (fn.exported && fn.tail && fn.parameters.empty() && fn.result_type == ScalarType::U8) return std::nullopt;
        return Diagnostic{DiagnosticCode::ExpectedExecutableMain, function.name};
    }
    return Diagnostic{DiagnosticCode::ExpectedExecutableMain, {}};
}

template <typename Write>
void write_output(const ModuleFiles& input, const std::vector<std::string>& import_paths, const char* output, Write write) {
    if (!output) {
        errno = 0;
        if (write(std::cout)) {
            std::cout.flush();
        }
        if (!std::cout) fail_io(IoOperation::WriteOutput, standard_output, {errno, std::generic_category()});
        return;
    }
    if (std::filesystem::exists(output)) {
        const auto protect = [output](const char* path, IoOperation operation) {
            if (path && std::filesystem::equivalent(path, output))
                fail_io(operation, output, std::make_error_code(std::errc::invalid_argument));
        };
        protect(input.input, IoOperation::OverwriteSource);
        protect(input.header, input.header_conflict);
        for (const auto& path : import_paths) protect(path.c_str(), IoOperation::OverwriteSource);
    }
    std::ofstream file;
    errno = 0;
    file.open(output, std::ios::binary);
    if (!file) fail_io(IoOperation::OpenOutput, output, {errno, std::generic_category()});
    errno = 0;
    if (!write(file)) {
        fail_io(IoOperation::WriteOutput, output, {errno, std::generic_category()});
    }
    errno = 0;
    file.close();
    if (!file) fail_io(IoOperation::CloseOutput, output, {errno, std::generic_category()});
}

}  // namespace

int compile(const DriverOptions& options) {
    const auto parser = make_parser();
    const auto inferred = options.header ? std::string{} : adjacent_header(options.input);
    ModuleFiles input{options.input, inferred.empty() ? options.header : inferred.c_str(), options.target_os};
    if (!inferred.empty()) input.header_conflict = IoOperation::OverwriteAdjacentHeader;
    const auto* output = std::get_if<LibraryOutput>(&options.emit);
    const auto kind = output && output->injected ? SourceKind::PackageModule : SourceKind::Implementation;
    const auto ast = parse_file(parser.get(), input, kind);
    if (!ast) return 1;

    ImportLoader loader(parser.get(), options);
    const auto imports = loader.load(*ast, input);
    if (!imports) return 1;
    const auto checked = check_file(ast, input, std::move(loader.checked), *imports);
    if (!checked) return 1;
    const bool executable = std::holds_alternative<ExecutableOutput>(options.emit);
    const auto write_ir = [&](Emit emit) {
        const auto ir = IrModule::lower(*checked);
        write_output(input, loader.paths, options.output, [&](std::ostream& out) {
            if (!ir.write(out, emit)) return false;
            if (executable) out << entry_adapter;
            return static_cast<bool>(out);
        });
    };
    if (executable) {
        if (const auto error = check_executable_main(*ast, *checked)) {
            input.report(ast->source, *error);
            return 1;
        }
    }
    const auto* emit = std::get_if<Emit>(&options.emit);
    if (emit || executable) {
        if (input.header && !module_header(parser.get(), input, *ast, *checked)) return 1;
        write_ir(executable ? Emit::C : *emit);
        return 0;
    }

    const auto text = module_header(parser.get(), input, *ast, *checked);
    if (!text) return 1;
    write_output(input, loader.paths, output ? output->header : options.output, [&](std::ostream& out) {
        return static_cast<bool>(out << *text);
    });
    if (output) write_ir(Emit::C);
    return 0;
}

std::vector<std::string> module_exports(const char* input) {
    const auto header = adjacent_header(input);
    const auto text = read_source(header.empty() ? input : header.c_str());
    if (text.size() > max_source_size) return {};
    const auto parser = make_parser();
    const auto tree = parse_tree(parser.get(), text);
    return exported_names(text, ts_tree_root_node(tree.get()));
}

static bool load_manifest(TSParser* parser, const char* path, Manifest& file, bool external) {
    file.source = read_source(path);
    auto parsed = parse_source(parser, file.source, [external](std::string_view source, TSNode root) {
        return read_package(source, root, external);
    });
    if (const auto* error = std::get_if<Diagnostic>(&parsed)) {
        write_diagnostic(std::cerr, path, file.source, *error);
        return false;
    }
    file.targets = std::get<PackageTargets>(std::move(parsed));
    return true;
}

int build_package(const PackageOptions& options) {
    const auto parser = make_parser();
    Manifest build, packages;
    if (!load_manifest(parser.get(), options.manifest, build, false)) return 1;
    const auto root = std::filesystem::canonical(options.manifest).parent_path();
    if (std::any_of(build.targets.begin(), build.targets.end(), [](const auto& target) { return target.fetch; })) {
        const auto path = root / package_declarations;
        if (!load_manifest(parser.get(), path.c_str(), packages, true)) return 1;
    }
    return execute_package(options, build, packages, root);
}

}  // namespace zen
