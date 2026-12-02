#pragma once

namespace sr::board_clock {
// Shared oscillator and sound-board E rate. They do not describe the main
// CPU's E duty cycle: the VGG PROM and its hold circuit control that output.
inline constexpr unsigned master_hz = 24'000'000;
inline constexpr unsigned sound_e_hz = 2'000'000;
inline constexpr unsigned microseconds_per_second = 1'000'000;
inline constexpr unsigned master_ticks_per_microsecond = master_hz / microseconds_per_second;
inline constexpr unsigned master_ticks_per_sound_cycle = master_hz / sound_e_hz;
}
