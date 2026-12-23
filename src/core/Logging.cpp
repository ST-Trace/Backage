#include "backage/Logging.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <quill/Backend.h>
#include <quill/Frontend.h>
#include <quill/LogMacros.h>
#include <quill/Logger.h>
#include <quill/backend/BackendOptions.h>
#include <quill/sinks/ConsoleSink.h>
#include <quill/sinks/FileSink.h>
#include <quill/sinks/Sink.h>

#include "backage/Log.hpp"

namespace backage::logging {
namespace {

std::mutex g_mutex;
quill::Logger* g_logger = nullptr;
bool g_initialized = false;

[[nodiscard]] std::string SafeApplicationName(std::string_view name) {
    std::string result;
    result.reserve(name.size());
    for (char character : name) {
        const bool allowed =
            (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') ||
            (character >= '0' && character <= '9') || character == '-' ||
            character == '_';
        result.push_back(allowed ? character : '_');
    }
    return result.empty() ? "Backage" : result;
}

[[nodiscard]] std::string TimestampForFilename() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm local_time{};
#if defined(_WIN32)
    localtime_s(&local_time, &time);
#else
    localtime_r(&time, &local_time);
#endif

    std::ostringstream text;
    text << std::put_time(&local_time, "%Y%m%d_%H%M%S");

    const auto milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()) %
        1000;
    text << '_' << std::setfill('0') << std::setw(3) << milliseconds.count();
    return text.str();
}

[[nodiscard]] unsigned long CurrentProcessId() {
#if defined(_WIN32)
    return GetCurrentProcessId();
#else
    return static_cast<unsigned long>(getpid());
#endif
}

[[nodiscard]] std::optional<LogLevel> ParseLevel(std::string_view text) {
    std::string lower(text);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(std::tolower(c));
                   });

    if (lower == "trace") {
        return LogLevel::trace;
    }
    if (lower == "debug") {
        return LogLevel::debug;
    }
    if (lower == "info") {
        return LogLevel::info;
    }
    if (lower == "warning" || lower == "warn") {
        return LogLevel::warning;
    }
    if (lower == "error") {
        return LogLevel::error;
    }
    if (lower == "off") {
        return LogLevel::off;
    }
    return std::nullopt;
}

[[nodiscard]] std::string EnvironmentValue(const char* name) {
#if defined(_WIN32)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    std::string result(value);
    std::free(value);
    return result;
#else
    const char* value = std::getenv(name);
    return value != nullptr ? std::string(value) : std::string{};
#endif
}

[[maybe_unused]] bool EnvironmentFlag(const char* name, bool fallback) {
    const std::string value = EnvironmentValue(name);
    if (value.empty()) {
        return fallback;
    }
    return value != "0";
}

}  // namespace

bool Initialize(std::string_view application_name,
                const std::filesystem::path& log_directory, bool console) {
    std::lock_guard lock(g_mutex);
    if (g_initialized) {
        return true;
    }

    std::filesystem::path effective_directory = log_directory;
    const std::string configured_directory =
        EnvironmentValue("BACKAGE_LOG_DIR");
    if (!configured_directory.empty()) {
        effective_directory = configured_directory;
    }

    std::error_code error;
    std::filesystem::create_directories(effective_directory, error);
    if (error) {
        return false;
    }

    const std::string name = SafeApplicationName(application_name);
    const auto log_path =
        effective_directory /
        (name + "_" + TimestampForFilename() + "_" +
         std::to_string(CurrentProcessId()) + ".log");
    const std::string file_sink_name = log_path.string();

    try {
        // Quill's default printable-character check treats every non-ASCII
        // byte as non-printable and rewrites UTF-8 strings as \xNN sequences.
        // Keep control characters escaped, but let valid UTF-8 bytes through so
        // Chinese user names and IDs remain readable in the log.
        quill::BackendOptions backend_options;
        backend_options.check_printable_char = [](char character) {
            const auto byte = static_cast<unsigned char>(character);
            return (byte >= 0x20U && byte < 0x7FU) ||
                   character == '\n' || character == '\r' ||
                   character == '\t' || byte >= 0x80U;
        };
        quill::Backend::start(backend_options);

        quill::FileSinkConfig file_config;
        file_config.set_open_mode('w');
        auto file_sink = quill::Frontend::create_or_get_sink<quill::FileSink>(
            file_sink_name, file_config);

        std::vector<std::shared_ptr<quill::Sink>> sinks;
        sinks.push_back(std::move(file_sink));

#if !defined(NDEBUG)
        if (EnvironmentFlag("BACKAGE_LOG_CONSOLE", console)) {
            auto console_sink =
                quill::Frontend::create_or_get_sink<quill::ConsoleSink>(
                    name + "-console");
            sinks.push_back(std::move(console_sink));
        }
#else
        (void)console;
#endif

        const quill::PatternFormatterOptions formatter{
            "%(time) [%(log_level:<7)] %(message)",
            "%Y-%m-%d %H:%M:%S.%Qms",
            quill::Timezone::LocalTime};
        g_logger = quill::Frontend::create_or_get_logger(
            name, std::move(sinks), formatter);
        if (g_logger == nullptr) {
            return false;
        }
        g_logger->set_log_level(quill::LogLevel::TraceL3);
        g_initialized = true;

        LogLevel minimum_level =
#if !defined(NDEBUG)
            LogLevel::debug;
#else
            LogLevel::info;
#endif
        if (const std::string configured_level =
                EnvironmentValue("BACKAGE_LOG_LEVEL");
            !configured_level.empty()) {
            if (const auto parsed = ParseLevel(configured_level)) {
                minimum_level = *parsed;
            }
        }
        set_log_level(minimum_level);
        return true;
    } catch (const std::exception& exception) {
        std::cerr << "logging initialization failed: " << exception.what()
                  << '\n';
        return false;
    }
}

void Shutdown() noexcept {
    std::lock_guard lock(g_mutex);
    if (!g_initialized) {
        return;
    }
    g_logger = nullptr;
    g_initialized = false;
    quill::Backend::stop();
}

bool IsInitialized() noexcept {
    std::lock_guard lock(g_mutex);
    return g_initialized && g_logger != nullptr;
}

void Write(LogLevel level, std::string_view message) {
    if (level == LogLevel::off || level < log_level()) {
        return;
    }

    quill::Logger* logger = nullptr;
    {
        std::lock_guard lock(g_mutex);
        logger = g_logger;
    }
    if (logger == nullptr) {
        return;
    }

    switch (level) {
        case LogLevel::trace:
            LOG_TRACE_L1(logger, "{}", message);
            break;
        case LogLevel::debug:
            LOG_DEBUG(logger, "{}", message);
            break;
        case LogLevel::info:
            LOG_INFO(logger, "{}", message);
            break;
        case LogLevel::warning:
            LOG_WARNING(logger, "{}", message);
            break;
        case LogLevel::error:
            LOG_ERROR(logger, "{}", message);
            break;
        case LogLevel::off:
            break;
    }
}

LoggingGuard::LoggingGuard(std::string_view application_name,
                           std::filesystem::path log_directory, bool console)
    : enabled_(Initialize(application_name, log_directory, console)) {}

LoggingGuard::~LoggingGuard() {
    if (enabled_) {
        Shutdown();
    }
}

}  // namespace backage::logging
