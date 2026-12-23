#pragma once

namespace backage::console {

// Enables ANSI escape processing on Windows Terminal / modern conhost.
void enable_ansi_escape_sequences() noexcept;

void clear_screen() noexcept;

}  // namespace backage::console
