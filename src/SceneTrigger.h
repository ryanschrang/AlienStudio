#pragma once
// Scene tempo and time-signature triggers (7.4 part 3, format 96; any project tempo from format 112): launching a scene can change the live tempo and the
// Session's bar length. Pure rules here; the controller applies them when the scene really starts and puts the project's
// tempo and 4/4 back when the Session stops.
#include "Timeline.h"
#include <string>

namespace alien {

struct SceneTrigger {
    static constexpr double minTempo = timeline::minTempo, maxTempo = timeline::maxTempo;
    static constexpr int maxNumerator = 32;
    double tempo{};                    // BPM the scene starts at, to two decimals; 0 leaves the tempo as it is
    int numerator{}, denominator{4};   // beats per bar of a 1/denominator note; numerator 0 leaves the bar length as it is
    bool operator==(const SceneTrigger&) const = default;
    bool isDefault() const noexcept { return *this == SceneTrigger{}; }
    bool hasTempo() const noexcept { return tempo != 0; }
    bool hasMeter() const noexcept { return numerator != 0; }
    static bool validDenominator(int d) noexcept { return d == 2 || d == 4 || d == 8 || d == 16; }
    bool valid() const noexcept {
        if (tempo != 0 && !timeline::validTempo(tempo)) return false;
        if (numerator == 0) return denominator == 4;
        return numerator >= 1 && numerator <= maxNumerator && validDenominator(denominator);
    }
    // Formats 96 to 111 hold only a whole number from 30 to 300.
    bool fitsFormat96() const noexcept { return tempo == 0 || (tempo >= 30 && tempo <= 300 && tempo == static_cast<int>(tempo)); }
    // The Session counts sixteenth steps: a bar of n/d holds n * 16 / d of them (a whole number for every valid d).
    int stepsPerBar() const noexcept { return hasMeter() ? numerator * 16 / denominator : 16; }
    double beatsPerBar() const noexcept { return hasMeter() ? numerator * 4.0 / denominator : 4.0; }
};

inline std::string sceneMeterText(const SceneTrigger& t) { return std::to_string(t.numerator) + "/" + std::to_string(t.denominator); }

} // namespace alien
