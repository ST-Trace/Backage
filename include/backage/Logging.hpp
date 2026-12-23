#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "backage/Log.hpp"

namespace backage::logging {

void Write(LogLevel level, std::string_view message);

// Initializes Quill with a file sink and, when available, a console sink.
// Console output is disabled in release builds to keep TUI output clean.
[[nodiscard]] bool Initialize(std::string_view application_name,
                              const std::filesystem::path& log_directory,
                              bool console);
void Shutdown() noexcept;
[[nodiscard]] bool IsInitialized() noexcept;

// RAII helper for application entry points.
class LoggingGuard {
public:
    LoggingGuard(std::string_view application_name,
                 std::filesystem::path log_directory, bool console);
    ~LoggingGuard();

    LoggingGuard(const LoggingGuard&) = delete;
    LoggingGuard& operator=(const LoggingGuard&) = delete;

    [[nodiscard]] bool Enabled() const noexcept { return enabled_; }

private:
    bool enabled_{};
};

}  // namespace backage::logging
