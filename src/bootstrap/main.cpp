#include "driver.hpp"

#include "diagnostic.hpp"
#include "package.hpp"
#include "../host/zen_std.h"

#include <exception>
#include <filesystem>
#include <iostream>
#include <new>
#include <optional>
#include <string_view>
#include <system_error>

namespace {

constexpr auto package_manifest = "Package.z";
constexpr auto build_manifest = "build.z";

namespace flag {
constexpr std::string_view emit = "--emit=";
constexpr std::string_view target_os = "--target-os=";
constexpr std::string_view library = "--pkg=";
constexpr std::string_view output = "-o";
constexpr std::string_view separator = "--";
constexpr std::string_view interfaces = "--interfaces";
constexpr std::string_view header = "--header";
constexpr std::string_view host = "--host";
constexpr std::string_view help = "--help";
constexpr std::string_view short_help = "-h";
}

namespace option {
constexpr std::string_view ir = "ir";
constexpr std::string_view header = "zh";
constexpr std::string_view c = "c";
constexpr std::string_view browser = "browser";
constexpr std::string_view posix = "posix";
constexpr std::string_view build = "build";
constexpr std::string_view test = "test";
}

namespace usage {
constexpr std::string_view start = "usage: zen ";
constexpr std::string_view compilation = "ir|c|zh input.z [-o output] [--interfaces dir] [--header file.zh] [";
constexpr std::string_view separator = "|";
constexpr std::string_view package = "] [--host posix|browser]\n       zen build|test [";
constexpr std::string_view flags = " | directory] [--target os_arch] [--pkg=name] [-o dir] [-- CFLAGS [-- LDFLAGS [-- CXXFLAGS]]]\n";
}

void write_usage(std::ostream& out) {
    out << usage::start << flag::emit << usage::compilation << flag::target_os;
    std::string_view separator;
    for (const auto& target : zen::target_os_names) {
        if (target.option.empty()) continue;
        out << separator << target.option;
        separator = usage::separator;
    }
    out << usage::package << package_manifest << usage::flags;
}

std::optional<zen::TargetOs> parse_target_os(std::string_view name) {
    if (name.empty()) return std::nullopt;
    for (const auto& target : zen::target_os_names)
        if (target.option == name) return target.os;
    return std::nullopt;
}

std::optional<zen::DriverOptions> parse_options(int argc, char** argv) {
    zen::DriverOptions options{zen::Emit::C, nullptr, nullptr, nullptr};
    bool has_output_kind = false;
    bool has_host = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg.find(flag::emit) == 0 && !has_output_kind) {
            const auto kind = arg.substr(flag::emit.size());
            if (kind == option::ir) options.emit = zen::Emit::Ir;
            else if (kind == option::header) options.emit = zen::HeaderOutput{};
            else if (kind != option::c) return std::nullopt;
            has_output_kind = true;
        } else if (arg.find(flag::target_os) == 0) {
            const auto os = parse_target_os(arg.substr(flag::target_os.size()));
            if (!os) return std::nullopt;
            options.target_os = *os;
        } else if (!arg.empty() && arg.front() != '-' && !options.input) options.input = argv[i];
        else if (i + 1 == argc) return std::nullopt;
        else if (arg == flag::output && !options.output) options.output = argv[++i];
        else if (arg == flag::interfaces && !options.interfaces) options.interfaces = argv[++i];
        else if (arg == flag::header && !options.header) options.header = argv[++i];
        else if (arg == flag::host && !has_host) {
            const std::string_view value = argv[++i];
            if (value == option::browser) options.host = zen::HostTarget::Browser;
            else if (value != option::posix) return std::nullopt;
            has_host = true;
        } else return std::nullopt;
    }
    if (!has_output_kind || !options.input) return std::nullopt;
    return options;
}

std::optional<zen::PackageOptions> parse_package_options(int argc, char** argv, zen::PackageAction action) {
    zen::PackageOptions options{action};
    int i = 2;
    bool targeted = false;
    for (; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == flag::separator) break;
        if (arg == flag::output && !options.output_root && i + 1 < argc) options.output_root = argv[++i];
        else if (arg.find(flag::library) == 0 && !options.library && arg.size() > flag::library.size())
            options.library = argv[i] + flag::library.size();
        else if (!targeted && arg == "--target" && i + 1 < argc) {
            if (std::string_view(argv[++i]) != zen_host_target()) return std::nullopt;
            targeted = true;
        } else if (!arg.empty() && arg.front() != '-' && !options.manifest) options.manifest = argv[i];
        else return std::nullopt;
    }
    if (!options.manifest) options.manifest = std::filesystem::exists(build_manifest) ? build_manifest : package_manifest;
    for (auto* group : {&options.c_flags, &options.link_flags}) {
        if (i == argc) return options;
        const int start = ++i;
        while (i < argc && std::string_view(argv[i]) != flag::separator) ++i;
        group->assign(argv + start, argv + i);
    }
    if (i < argc) options.cxx_flags.assign(argv + i + 1, argv + argc);
    return options;
}

}

int main(int argc, char** argv) try {
    const std::string_view command = argc > 1 ? argv[1] : std::string_view{};
    if (argc == 2 && (command == flag::help || command == flag::short_help)) {
        write_usage(std::cout);
        return 0;
    }

    const bool build = command == option::build;
    if (build || command == option::test) {
        const auto action = build ? zen::PackageAction::Build : zen::PackageAction::Test;
        if (auto options = parse_package_options(argc, argv, action)) {
            std::filesystem::path path = options->manifest;
            if (std::filesystem::is_directory(path))
                path /= std::filesystem::exists(path / build_manifest) ? build_manifest : package_manifest;
            options->manifest = path.c_str();
            return zen::build_package(*options);
        }
    } else if (const auto options = parse_options(argc, argv)) {
        return zen::compile(*options);
    }

    std::cerr << zen::driver_prefix;
    write_usage(std::cerr);
    return 1;
} catch (const std::system_error& error) {
    zen::write_driver_error(std::cerr, zen::DriverError::Io, error.what());
    return 1;
} catch (const std::bad_alloc&) {
    zen::write_driver_error(std::cerr, zen::DriverError::OutOfMemory);
    return 1;
} catch (const std::exception& error) {
    zen::write_driver_error(std::cerr, zen::DriverError::Internal, error.what());
    return 1;
}
