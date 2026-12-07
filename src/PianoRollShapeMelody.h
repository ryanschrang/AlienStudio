#pragma once
// MIDI-05 Shape melody: a melody that follows a drawn contour (rise, fall, arch, valley or wave), written into a
// Piano Roll clip at the cursor as one undoable edit, keeping the notes already there.
//
// A note starts every `every` sixteenth cells for `steps` cells. Note i of n sits at position t = i / (n - 1) along the
// contour; its pitch is the allowed pitch nearest the contour's height over the octave and a fifth above `lowest`
// (the lower on a tie). The allowed set is every pitch, the project scale's, or the Song chord's tones at the note's
// step (the project scale, or every pitch, where there is no chord), as for Seed melody. Notes last until the next
// one less a short gap, and are louder toward the contour's peaks and on the beat. No randomness: the same settings
// always give the same melody.
#include "PianoRollSeedMelody.h"
#include <cmath>

namespace alien {

enum class ShapeContour { rise, fall, arch, valley, wave };
struct ShapeMelodySettings {
    int steps{16}, every{2}, lowest{60};
    ShapeContour contour{ShapeContour::arch};
    SeedMelodyPitches pitches{SeedMelodyPitches::chromatic};
};

// The contour's height, 0 to 1, at position t (0 to 1) along the melody.
inline double shapeContourHeight(ShapeContour contour, double t) noexcept {
    constexpr double pi = 3.14159265358979323846;
    switch (contour) {
        case ShapeContour::rise: return t;
        case ShapeContour::fall: return 1.0 - t;
        case ShapeContour::arch: return std::sin(pi * t);
        case ShapeContour::valley: return 1.0 - std::sin(pi * t);
        case ShapeContour::wave: return 0.5 - 0.5 * std::cos(4.0 * pi * t);
    }
    return 0;
}

inline SeedMelodyResult insertShapeMelody(PianoRollPattern& pattern, double start, const ShapeMelodySettings& settings,
                                          const ProjectMusicalScale& context = {},
                                          const std::vector<std::uint16_t>* stepClasses = nullptr) noexcept {
    SeedMelodyResult result;
    if (!pattern.valid() || !std::isfinite(start) || start < 0 || start > pattern.loopSteps || settings.steps < 1
        || settings.steps > 64 || settings.every < 1 || settings.every > 8 || settings.lowest < 0
        || settings.lowest + seedMelodySpan > 127 || static_cast<int>(settings.contour) < 0
        || static_cast<int>(settings.contour) > 4) return result;
    const std::uint16_t scale = seedMelodyScaleClasses(context);
    if (settings.pitches == SeedMelodyPitches::projectScale && scale == 0) { result.status = SeedMelodyStatus::noScale; return result; }
    const int firstTick = PianoRollPattern::toTicks(start);
    if (firstTick + settings.steps * PianoRollPattern::ticksPerStep > pattern.loopSteps * PianoRollPattern::ticksPerStep) {
        result.status = SeedMelodyStatus::outOfBounds; return result;
    }
    const int count = (settings.steps + settings.every - 1) / settings.every;
    if (pattern.notes.size() + static_cast<std::size_t>(count) > PianoRollPattern::maxNotes) {
        result.status = SeedMelodyStatus::capacityExceeded; return result;
    }
    auto candidate = pattern;
    for (int i = 0; i < count; ++i) {
        const int cell = i * settings.every;
        const int tick = firstTick + cell * PianoRollPattern::ticksPerStep;
        const auto step = static_cast<std::size_t>(tick / PianoRollPattern::ticksPerStep);
        std::uint16_t classes = 0x0fff;
        if (settings.pitches == SeedMelodyPitches::projectScale) classes = scale;
        if (settings.pitches == SeedMelodyPitches::songChords) {
            const std::uint16_t chord = stepClasses != nullptr && step < stepClasses->size() ? (*stepClasses)[step] : 0;
            classes = chord != 0 ? chord : scale != 0 ? scale : 0x0fff;
        }
        const double height = shapeContourHeight(settings.contour, count > 1 ? static_cast<double>(i) / (count - 1) : 0.0);
        const double target = settings.lowest + height * seedMelodySpan;
        int pitch = -1;
        for (int p = settings.lowest; p <= settings.lowest + seedMelodySpan; ++p)
            if (((classes >> (p % 12)) & 1u) != 0 && (pitch < 0 || std::abs(p - target) < std::abs(pitch - target) - 1e-9)) pitch = p;
        if (pitch < 0) return {};
        const int velocity = std::min(127, 80 + static_cast<int>(std::lround(32.0 * height)) + (cell % 4 == 0 ? 8 : 0));
        const double length = std::min(settings.every, settings.steps - cell) - 0.1;
        const auto id = candidate.add(pitch, PianoRollPattern::fromTicks(tick), length, static_cast<float>(velocity) / 127.0f);
        if (!id || !result.selection.add(id)) return {};
    }
    if (!candidate.valid()) return {};
    pattern = candidate; result.status = SeedMelodyStatus::generated;
    return result;
}

} // namespace alien
