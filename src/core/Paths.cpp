#include "backage/Paths.hpp"

#include <cstdint>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace backage {

std::filesystem::path GetExecutableDirectory() {
#if defined(_WIN32)
    std::vector<wchar_t> buffer(MAX_PATH);
    while (true) {
        const DWORD length = GetModuleFileNameW(
            nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            break;
        }
        if (static_cast<std::size_t>(length) < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer.data()).parent_path();
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size + 1, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) == 0) {
        std::error_code error;
        const auto executable =
            std::filesystem::weakly_canonical(buffer.data(), error);
        if (!error) {
            return executable.parent_path();
        }
    }
#else
    std::error_code link_error;
    const auto executable =
        std::filesystem::read_symlink("/proc/self/exe", link_error);
    if (!link_error) {
        return executable.parent_path();
    }
#endif

    std::error_code error;
    const auto current = std::filesystem::current_path(error);
    return error ? std::filesystem::path{"."} : current;
}

}  // namespace backage
