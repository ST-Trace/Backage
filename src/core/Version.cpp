#include "backage/Version.hpp"

#include <format>

namespace backage {

std::string compiler_description() {
#if defined(_MSC_VER)
    return std::format("MSVC {}.{:02}", _MSC_VER / 100, _MSC_VER % 100);
#elif defined(__clang__)
    return std::format("Clang {}.{}.{}", __clang_major__, __clang_minor__,
                       __clang_patchlevel__);
#elif defined(__GNUC__)
    return std::format("GCC {}.{}.{}", __GNUC__, __GNUC_MINOR__,
                       __GNUC_PATCHLEVEL__);
#else
    return "unknown compiler";
#endif
}

std::string build_summary() {
    return std::format("{} {} | {} | {}", kProjectName, kVersion,
                       compiler_description(), kCppStandard);
}

}  // namespace backage
