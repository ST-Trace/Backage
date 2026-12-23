#include "GuiApplication.hpp"

#include <format>
#include <iostream>
#include <string>

#include "GuiWindow.hpp"
#include "backage/Logging.hpp"
#include "backage/Version.hpp"
#include "backage/client/Client.hpp"
#include "backage/client/Paths.hpp"

namespace backage::gui {

int GuiApplication::Run(void* instance, int show_command) {
    const auto executable_directory = client::GetExecutableDirectory();
    const logging::LoggingGuard logging(
        "BackageClientGui", executable_directory / "logs", false);

#if defined(_WIN32)
    const client::Client client({});
    const std::string details = std::format(
        "Backage {}\n\n"
        "Endpoint     {}\n"
        "Protocol     BackageHeader (16 bytes)\n"
        "Runtime      static libraries + static CRT\n"
        "Toolchain    {}  |  {}\n\n"
        "This is the GUI build scaffold. Add a static GUI or network\n"
        "library under thirdparty/ and wire it through Backage::ThirdParty.",
        kVersion, client.Endpoint(), compiler_description(), kCppStandard);
    return RunWindow(instance, show_command, details);
#else
    (void)instance;
    (void)show_command;
    std::cout << build_summary() << "\n\n"
              << "BackageClientGui requires Win32. This fallback build only\n"
              << "verifies the GUI target's CMake wiring on this platform.\n";
    return 0;
#endif
}

}  // namespace backage::gui
