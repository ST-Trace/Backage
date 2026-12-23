#pragma once

#include <string_view>

namespace backage::gui {

// Implemented by GuiWindow.cpp on Windows.
[[nodiscard]] int RunWindow(void* instance, int show_command,
                            std::string_view details);

}  // namespace backage::gui
