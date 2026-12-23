#pragma once

namespace backage::gui {

class GuiApplication {
public:
    [[nodiscard]] int Run(void* instance, int show_command);
};

}  // namespace backage::gui
