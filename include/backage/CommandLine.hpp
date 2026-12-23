#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>

namespace backage {

struct Endpoint {
    std::string host{"127.0.0.1"};
    std::uint16_t port{27015};
};

struct CommandLineOptions {
    bool help{};
    bool version{};
    Endpoint endpoint{};
};

[[nodiscard]] std::expected<CommandLineOptions, std::string>
parse_command_line(std::span<const std::string_view> arguments,
                   CommandLineOptions defaults = {});

[[nodiscard]] std::string make_usage(std::string_view program_name,
                                     std::string_view description);

}  // namespace backage
