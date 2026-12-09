#include "MidiClockSync.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <algorithm>
#include <utility>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

struct Commands {
    std::array<alien::SyncCommand, 64> values{};
    std::size_t count{};
    void operator()(const alien::SyncCommand& value) noexcept {
        if (count < values.size()) values[count++] = value;
    }
    const alien::SyncCommand* last(alien::SyncAction action) const noexcept {
        for (std::size_t i = count; i > 0; --i)
            if (values[i - 1].action == action) return &values[i - 1];
        return nullptr;
    }
};

int main() {
    using namespace alien;
    MidiClockSync sync;
    Commands commands;
    constexpr std::uint64_t generation = 7;
    require(sync.process(0xfa, 1000.0, generation, commands), "MIDI Start is recognized");
    require(sync.running() && sync.beatPosition() == 0.0, "Start resets phase to origin");
    require(commands.last(SyncAction::start) && commands.last(SyncAction::setPosition),
        "Start publishes position and transport actions");
    require(!sync.process(0xf9, 1001.0, generation, commands), "unsupported realtime status is rejected");
    require(!sync.process(0xf8, 1002.0, 0, commands), "invalid generation is rejected");

    constexpr double pulseMs = 60000.0 / (120.0 * 24.0);
    for (int i = 0; i < 9; ++i)
        require(sync.process(0xf8, 1010.0 + i * pulseMs, generation, commands), "clock pulse is accepted");
    require(std::abs(sync.tempo() - 120.0) < 0.001, "24 PPQN interval estimates 120 BPM");
    require(std::abs(sync.beatPosition() - 9.0 / 24.0) < 1.0e-9, "running clock advances phase once per pulse");
    require(commands.last(SyncAction::setTempo) != nullptr && std::abs(commands.last(SyncAction::setTempo)->tempo - 120.0) < 0.001
        && commands.last(SyncAction::setBeatPhase) != nullptr,
        "clock publishes tempo and beat phase");

    const double priorTempo = sync.tempo();
    sync.process(0xf8, 2000.0, generation, commands);
    sync.process(0xf8, 2300.0, generation, commands); // Implausibly slow interval clears the estimator window.
    require(sync.tempo() == priorTempo, "implausible pulse interval does not create a tempo jump");
    require(sync.process(0xfc, 2301.0, generation, commands) && !sync.running(), "Stop clears running state");
    const double heldPosition = sync.beatPosition();
    require(sync.process(0xfb, 2310.0, generation, commands) && sync.running()
        && sync.beatPosition() == heldPosition, "Continue preserves beat position");
    require(sync.process(0xfa, 2320.0, generation, commands) && sync.beatPosition() == 0.0,
        "a new Start returns to the configured origin");

    const auto renderPulses = [](const std::array<int, 5>& blocks) {
        MidiClockOutputScheduler scheduler; scheduler.startAt(0.0);
        std::array<int, 64> samples{}; std::size_t count = 0; int global = 0, blockIndex = 0;
        while (global < 24001) {
            const int blockSize = std::min(blocks[static_cast<std::size_t>(blockIndex++ % blocks.size())], 24001 - global);
            for (int i = 0; i < blockSize; ++i) {
                const double beat = static_cast<double>(global + i) / 24000.0;
                scheduler.processBeat(beat, i, [&](int offset) noexcept { samples[count++] = global + offset; });
            }
            global += blockSize;
        }
        return std::pair{samples, count};
    };
    const auto regular = renderPulses({256, 256, 256, 256, 256});
    const auto irregular = renderPulses({127, 511, 73, 1024, 31});
    require(regular.second == 24 && irregular.second == regular.second,
        "24 PPQN output count is independent of audio block sizes");
    for (std::size_t i = 0; i < regular.second; ++i)
        require(regular.first[i] == static_cast<int>((i + 1) * 1000) && regular.first[i] == irregular.first[i],
            "clock pulses retain sample positions across block-size changes");
    sync.reset();
    require(!sync.running() && sync.beatPosition() == 0.0 && sync.tempo() == 120.0,
        "reset clears estimator and transport state");
    return 0;
}
