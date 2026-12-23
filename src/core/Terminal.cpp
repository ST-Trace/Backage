#include "backage/Terminal.hpp"

#include <iostream>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace backage::console {

void enable_ansi_escape_sequences() noexcept {
#if defined(_WIN32)
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output == nullptr || output == INVALID_HANDLE_VALUE) {
        return;
    }

    DWORD mode = 0;
    if (GetConsoleMode(output, &mode) != 0) {
        SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }
#endif
}

void clear_screen() noexcept {
    std::cout << "\x1b[2J\x1b[H" << std::flush;
}

}  // namespace backage::console
