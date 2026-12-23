#if defined(_WIN32)
#include <windows.h>

#include "GuiApplication.hpp"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show_command) {
    backage::gui::GuiApplication application;
    return application.Run(instance, show_command);
}
#else

#include "GuiApplication.hpp"

int main() {
    backage::gui::GuiApplication application;
    return application.Run(nullptr, 0);
}

#endif
