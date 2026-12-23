#include "backage/CommandLine.hpp"

#include <charconv>
#include <format>
#include <string>
#include <system_error>

#include "backage/Version.hpp"

namespace backage {
namespace {

std::expected<std::string_view, std::string>
take_value(std::span<const std::string_view> arguments, std::size_t& index,
           std::string_view option) {
    if (index + 1 >= arguments.size()) {
        return std::unexpected(std::format("option {} requires a value", option));
    }
    ++index;
    return arguments[index];
}

std::expected<std::uint16_t, std::string> parse_port(std::string_view text) {
    unsigned int value = 0;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto [end, error] = std::from_chars(first, last, value);

    if (error != std::errc{} || end != last || value == 0 || value > 65535) {
        return std::unexpected(
            std::format("invalid port '{}': expected 1..65535", text));
    }

    return static_cast<std::uint16_t>(value);
}

std::expected<std::string, std::string> require_host(std::string_view value) {
    if (value.empty()) {
        return std::unexpected("host must not be empty");
    }
    return std::string(value);
}

}  // namespace

std::expected<CommandLineOptions, std::string>
parse_command_line(std::span<const std::string_view> arguments,
                   CommandLineOptions defaults) {
    CommandLineOptions result = defaults;

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string_view argument = arguments[index];

        if (argument == "-h" || argument == "--help") {
            result.help = true;
            continue;
        }

        if (argument == "-V" || argument == "--version") {
            result.version = true;
            continue;
        }

        if (argument == "--host") {
            auto value = take_value(arguments, index, argument);
            if (!value) {
                return std::unexpected(value.error());
            }
            auto host = require_host(*value);
            if (!host) {
                return std::unexpected(host.error());
            }
            result.endpoint.host = std::move(*host);
            continue;
        }

        if (argument.starts_with("--host=")) {
            auto host = require_host(argument.substr(7));
            if (!host) {
                return std::unexpected(host.error());
            }
            result.endpoint.host = std::move(*host);
            continue;
        }

        if (argument == "--port") {
            auto value = take_value(arguments, index, argument);
            if (!value) {
                return std::unexpected(value.error());
            }
            auto port = parse_port(*value);
            if (!port) {
                return std::unexpected(port.error());
            }
            result.endpoint.port = *port;
            continue;
        }

        if (argument.starts_with("--port=")) {
            auto port = parse_port(argument.substr(7));
            if (!port) {
                return std::unexpected(port.error());
            }
            result.endpoint.port = *port;
            continue;
        }

        if (argument.starts_with("-")) {
            return std::unexpected(std::format("unknown option '{}'", argument));
        }

        return std::unexpected(
            std::format("unexpected positional argument '{}'", argument));
    }

    return result;
}

std::string make_usage(std::string_view program_name,
                       std::string_view description) {
    return std::format(
        "{} {}\n\n"
        "{}\n\n"
        "Usage: {} [options]\n\n"
        "Options:\n"
        "  -h, --help          Show this help message and exit\n"
        "  -V, --version       Print version information and exit\n"
        "  --host <host>       Server host (default: 127.0.0.1)\n"
        "  --port <port>       Server port, 1..65535 (default: 27015)\n",
        kProjectName, kVersion, description, program_name);
}

}  // namespace backage
