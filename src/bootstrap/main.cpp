#include "driver.hpp"

#include "diagnostic.hpp"
#include "package.hpp"

#include <exception>
#include <iostream>
#include <new>
#include <optional>
#include <string_view>
#include <system_error>

namespace {

constexpr auto package_manifest = "Package.z";
constexpr auto usage = "usage: zen --emit=ir|c|zh input.z [-o output] [--interfaces dir] [--header file.zh] "
                       "[--host posix|browser]\n"
                       "       zen build|test [Package.z] [-o dir] [-- CFLAGS [-- LDFLAGS [-- CXXFLAGS]]]";

std::optional<zen::DriverOptions> parse_options(int argc, char** argv) {
    if (argc < 3 || (argc - 3) % 2 != 0) return std::nullopt;
    const char* output = nullptr;
    const char* interfaces = nullptr;
    const char* header = nullptr;
    std::optional<zen::HostTarget> host;
    for (int i = 3; i < argc; i += 2) {
        const std::string_view flag = argv[i];
        if (flag == "-o" && !output) output = argv[i + 1];
        else if (flag == "--interfaces" && !interfaces) interfaces = argv[i + 1];
        else if (flag == "--header" && !header) header = argv[i + 1];
        else if (flag == "--host" && !host) {
            const std::string_view value = argv[i + 1];
            if (value == "posix") host = zen::HostTarget::Posix;
            else if (value == "browser") host = zen::HostTarget::Browser;
            else return std::nullopt;
        }
        else return std::nullopt;
    }

    const std::string_view option = argv[1];
    const auto target = host.value_or(zen::HostTarget::Posix);
    if (option == "--emit=ir") return zen::DriverOptions{zen::Emit::Ir, argv[2], output, interfaces, header, target};
    if (option == "--emit=c") return zen::DriverOptions{zen::Emit::C, argv[2], output, interfaces, header, target};
    if (option == "--emit=zh") return zen::DriverOptions{zen::HeaderOutput{}, argv[2], output, interfaces, header, target};
    return std::nullopt;
}

std::optional<zen::PackageOptions> parse_package_options(int argc, char** argv, zen::PackageAction action) {
    zen::PackageOptions options{action, nullptr, nullptr, {"-O2", "-Wall", "-Wextra"}, {}};
    int i = 2;
    for (; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--") break;
        if (arg == "-o" && !options.output_root && i + 1 < argc) options.output_root = argv[++i];
        else if (!arg.empty() && arg.front() != '-' && !options.manifest) options.manifest = argv[i];
        else return std::nullopt;
    }
    if (!options.manifest) options.manifest = package_manifest;
    if (i == argc) return options;

    options.c_flags.clear();
    for (++i; i < argc && std::string_view(argv[i]) != "--"; ++i) options.c_flags.emplace_back(argv[i]);
    for (++i; i < argc && std::string_view(argv[i]) != "--"; ++i) options.link_flags.emplace_back(argv[i]);
    if (i < argc) {
        options.cxx_flags.clear();
        for (++i; i < argc; ++i) options.cxx_flags.emplace_back(argv[i]);
    }
    return options;
}

}

int main(int argc, char** argv) try {
    if (argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
        std::cout << usage << '\n';
        return 0;
    }

    const std::string_view command = argc > 1 ? argv[1] : "";
    if (command == "build" || command == "test") {
        const auto action = command == "build" ? zen::PackageAction::Build : zen::PackageAction::Test;
        if (const auto options = parse_package_options(argc, argv, action)) return zen::build_package(*options);
    } else if (const auto options = parse_options(argc, argv)) {
        return zen::compile(*options);
    }

    std::cerr << "zen: " << usage << '\n';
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
