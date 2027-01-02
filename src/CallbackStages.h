#pragma once
// LIVE-04: where the audio callback's time goes, for the capacity report's stage table only.
// Nothing here exists unless ALIEN_STAGE_TIMING is defined, which only the RackStageReport target does;
// in the app and every other target ALIEN_STAGE compiles to nothing.
#if defined(ALIEN_STAGE_TIMING)
#include <array>
#include <chrono>

namespace alien::stages {
// In the order the callback reaches them. Each mark closes the stage named.
enum Stage { setup, sources, modulation, instruments, padsAndClips, trackEffects, mixer, buses, returns, master, count };

// One report thread runs the callbacks it times, so these are plain values.
struct Totals {
    std::array<double, count> microseconds{};
    std::chrono::steady_clock::time_point last{};
};
inline Totals totals;
inline void begin() noexcept { totals.last = std::chrono::steady_clock::now(); }
inline void mark(Stage stage) noexcept {
    const auto now = std::chrono::steady_clock::now();
    totals.microseconds[stage] += std::chrono::duration<double, std::micro>(now - totals.last).count();
    totals.last = now;
}
}
#define ALIEN_STAGE_BEGIN() alien::stages::begin()
#define ALIEN_STAGE(name) alien::stages::mark(alien::stages::name)
#else
#define ALIEN_STAGE_BEGIN() ((void)0)
#define ALIEN_STAGE(name) ((void)0)
#endif
