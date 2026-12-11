#pragma once
#include "PianoRollProcessing.h"
#include <optional>

namespace alien::groove {

// A repeating 16-sixteenth template. Empty cells contribute no offset or
// accent. Each occupied cell stores the mean note onset and velocity accent.
struct Template {
    static constexpr int cells = 16;
    struct Cell {
        int timingTicks{};
        double velocityDelta{};
    };
    std::array<Cell, cells> grid{};
};

struct Settings {
    int timingPercent{100};
    int velocityPercent{100};
    int randomPercent{};
    int amountPercent{100};
    std::uint32_t seed{1};

    bool valid() const noexcept {
        const auto percent = [](int value) { return value >= 0 && value <= 100; };
        return percent(timingPercent) && percent(velocityPercent) && percent(randomPercent) && percent(amountPercent);
    }
};

inline int nearestSixteenth(int tick) noexcept {
    return (tick + PianoRollPattern::ticksPerStep / 2) / PianoRollPattern::ticksPerStep;
}

inline std::optional<Template> extract(const PianoRollPattern& source) noexcept {
    if (!source.valid() || source.notes.empty()) return std::nullopt;
    struct Accumulator { int timing{}, count{}; double velocity{}; };
    std::array<Accumulator, Template::cells> cells{};
    double totalVelocity = 0.0;
    for (const auto& note : source.notes) {
        const int tick = source.toTicks(note.startStep);
        const int step = nearestSixteenth(tick);
        auto& cell = cells[static_cast<std::size_t>(step % Template::cells)];
        cell.timing += tick - step * source.ticksPerStep;
        cell.velocity += note.velocity;
        ++cell.count;
        totalVelocity += note.velocity;
    }
    const double mean = totalVelocity / static_cast<double>(source.notes.size());
    Template result;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const auto& cell = cells[i];
        if (cell.count == 0) continue;
        result.grid[i] = {static_cast<int>(std::lround(static_cast<double>(cell.timing) / cell.count)),
                          cell.velocity / cell.count - mean};
    }
    return result;
}

// Returns a message-thread copy suitable for preview or commit. Stable note IDs
// seed humanization so rendering again, sorting notes, or committing gives the
// same musical result. At full random strength the limits are +/-30 ticks and
// +/-8 MIDI velocity units.
inline std::optional<PianoRollPattern> apply(const PianoRollPattern& source, const Template& groove, Settings settings) {
    using namespace piano_roll_processing_detail;
    if (!source.valid() || !settings.valid()) return std::nullopt;
    for (const auto& cell : groove.grid) {
        if (cell.timingTicks < -source.ticksPerStep / 2 || cell.timingTicks > source.ticksPerStep / 2
            || !within(cell.velocityDelta, -1.0, 1.0)) return std::nullopt;
    }

    auto result = source;
    const double amount = settings.amountPercent / 100.0;
    const double timing = amount * settings.timingPercent / 100.0;
    const double velocity = amount * settings.velocityPercent / 100.0;
    const double humanize = amount * settings.randomPercent / 100.0;
    for (auto& note : result.notes) {
        const int tick = source.toTicks(note.startStep);
        const auto& cell = groove.grid[static_cast<std::size_t>(nearestSixteenth(tick) % Template::cells)];
        Random random(settings.seed ^ (note.id * 0x9e3779b9u));
        const int timingOffset = static_cast<int>(std::lround(cell.timingTicks * timing + random.signedUnit() * 30.0 * humanize));
        const double velocityOffset = cell.velocityDelta * velocity + random.signedUnit() * (8.0 / 127.0) * humanize;
        setStart(note, tick + timingOffset, source);
        if (velocityOffset != 0.0)
            note.velocity = static_cast<float>(std::clamp(note.velocity + velocityOffset, 1.0 / 127.0, 1.0));
    }
    return result;
}

} // namespace alien::groove
