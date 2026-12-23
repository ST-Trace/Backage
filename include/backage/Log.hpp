#pragma once

#include <string_view>

namespace backage {

enum class LogLevel : unsigned char {
    trace = 0,
    debug,
    info,
    warning,
    error,
    off,
};

void set_log_level(LogLevel level) noexcept;
[[nodiscard]] LogLevel log_level() noexcept;

[[nodiscard]] std::string_view to_string(LogLevel level) noexcept;

void log(LogLevel level, std::string_view message);

}  // namespace backage
