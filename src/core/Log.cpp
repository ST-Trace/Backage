#include "backage/Log.hpp"

#include <atomic>
#include <string>
#include <string_view>

#include "backage/Logging.hpp"

namespace backage {
namespace {

std::atomic<LogLevel> g_minimum_level{LogLevel::info};

}  // namespace

void set_log_level(LogLevel level) noexcept {
    g_minimum_level.store(level, std::memory_order_relaxed);
}

LogLevel log_level() noexcept {
    return g_minimum_level.load(std::memory_order_relaxed);
}

std::string_view to_string(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::trace:
            return "TRACE";
        case LogLevel::debug:
            return "DEBUG";
        case LogLevel::info:
            return "INFO";
        case LogLevel::warning:
            return "WARN";
        case LogLevel::error:
            return "ERROR";
        case LogLevel::off:
            return "OFF";
    }
    return "UNKNOWN";
}

void log(LogLevel level, std::string_view message) {
    logging::Write(level, message);
}

}  // namespace backage
