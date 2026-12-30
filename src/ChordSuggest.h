#pragma once
// INTEL-01: which chord could come next, and what could stand in for one, ranked from the project scale, the Song chord
// track and (for a replacement) the notes played over it. Rule-based and deterministic: the rules below are ordinary
// functional harmony, written for this project. Pure functions, message thread.
#include "MusicalContext.h"
#include <algorithm>
#include <bit>
#include <string>
#include <vector>

namespace alien::music {

struct ChordSuggestion {
    int root{};
    ChordType quality{ChordType::major};
    double score{};
    std::string reason;
};

// The key the suggestions work in: the project's seven-note scale, or else the major or minor key that holds most of the
// chord track (its first and last chord counting as a likely tonic).
struct SuggestKey {
    int tonic{};
    bool minor{};
    std::array<int, 7> degrees{};   // semitones above the tonic
    bool assumed{};                 // read from the chords, not set in the project
    std::uint16_t classes() const noexcept {
        std::uint16_t mask = 0;
        for (const int d : degrees) mask |= static_cast<std::uint16_t>(1u << ((tonic + d) % 12));
        return mask;
    }
    std::string name() const {
        return std::string(timeline::chordRootName(tonic)) + (minor ? " minor" : " major");
    }
};

namespace detail {
// Where each degree usually goes, strongest first.
inline constexpr int majorMoves[7][5]{{3, 4, 5, 1, 2}, {4, 6, 3, 0, -1}, {5, 3, 1, -1, -1}, {4, 0, 1, 5, -1},
                                      {0, 5, 3, 2, -1}, {1, 3, 4, 2, -1}, {0, 2, 4, -1, -1}};
inline constexpr int minorMoves[7][5]{{3, 5, 6, 4, 2}, {4, 0, 6, -1, -1}, {5, 3, 6, -1, -1}, {4, 6, 0, 5, -1},
                                      {0, 5, 3, -1, -1}, {2, 3, 1, 6, 4}, {2, 0, 5, -1, -1}};
inline SuggestKey keyFrom(int tonic, std::uint16_t mask, bool assumed) {
    SuggestKey key;
    key.tonic = tonic;
    key.assumed = assumed;
    std::size_t count = 0;
    for (int semitone = 0; semitone < 12 && count < 7; ++semitone)
        if ((mask >> semitone) & 1u) key.degrees[count++] = semitone;
    key.minor = (mask & (1u << 3)) != 0 && (mask & (1u << 4)) == 0;
    return key;
}

// The seventh chord the key builds on a degree (0 to 6).
inline ChordType diatonic(const SuggestKey& key, int degree, bool seventh) noexcept {
    const auto at = [&](int i) { return key.degrees[static_cast<std::size_t>(i % 7)] + (i / 7) * 12; };
    const int third = at(degree + 2) - at(degree), fifth = at(degree + 4) - at(degree), top = at(degree + 6) - at(degree);
    if (fifth == 6) return !seventh ? ChordType::diminished : top == 9 ? ChordType::diminished7 : ChordType::halfDiminished7;
    if (fifth == 8) return ChordType::augmented;
    if (third == 3) return !seventh ? ChordType::minor : top == 11 ? ChordType::minorMajor7 : ChordType::minor7;
    return !seventh ? ChordType::major : top == 11 ? ChordType::major7 : ChordType::dominant7;
}
inline int degreeRoot(const SuggestKey& key, int degree) noexcept { return (key.tonic + key.degrees[static_cast<std::size_t>(degree)]) % 12; }
inline int degreeOf(const SuggestKey& key, int root) noexcept {
    for (int d = 0; d < 7; ++d) if (degreeRoot(key, d) == root) return d;
    return -1;
}
inline const char* numeral(int degree, bool minorKey) noexcept {
    static constexpr const char* major[]{"I", "ii", "iii", "IV", "V", "vi", "vii"};
    static constexpr const char* minor[]{"i", "ii", "III", "iv", "v", "VI", "VII"};
    return (minorKey ? minor : major)[degree];
}
inline int sharedTones(std::uint16_t a, std::uint16_t b) noexcept { return std::popcount(static_cast<std::uint16_t>(a & b)); }

inline void offer(std::vector<ChordSuggestion>& list, int root, ChordType quality, double score, std::string reason) {
    root = ((root % 12) + 12) % 12;
    for (auto& s : list)
        if (s.root == root && s.quality == quality) {
            if (score > s.score) { s.score = score; s.reason = std::move(reason); }
            return;
        }
    list.push_back({root, quality, score, std::move(reason)});
}
inline std::vector<ChordSuggestion> best(std::vector<ChordSuggestion> list, std::size_t limit) {
    // Ties keep the order they were offered in, so the answer never depends on the sort.
    std::stable_sort(list.begin(), list.end(), [](const ChordSuggestion& a, const ChordSuggestion& b) { return a.score > b.score; });
    if (list.size() > limit) list.resize(limit);
    return list;
}
} // namespace detail

inline SuggestKey suggestKey(const ProjectMusicalScale& scale, const std::vector<timeline::SongChord>& chords) {
    if (scale.defined && scale.valid() && std::popcount(scaleMask(scale.type)) == 7)
        return detail::keyFrom(scale.rootPitchClass, scaleMask(scale.type), false);
    // A pentatonic or blues scale still names the tonic and leans major or minor.
    if (scale.defined && scale.valid() && scale.type != ScaleType::chromatic) {
        const bool minor = scale.type == ScaleType::minorPentatonic || scale.type == ScaleType::blues;
        return detail::keyFrom(scale.rootPitchClass, scaleMask(minor ? ScaleType::naturalMinor : ScaleType::major), false);
    }
    int bestScore = -1, bestTonic = 0;
    bool bestMinor = false;
    for (int tonic = 0; tonic < 12; ++tonic)
        for (const bool minor : {false, true}) {
            const auto classes = fromRoot(scaleMask(minor ? ScaleType::naturalMinor : ScaleType::major), tonic);
            const auto home = chordClasses(tonic, minor ? ChordType::minor : ChordType::major);
            int score = 0;
            for (const auto& c : chords) {
                const auto tones = chordClasses(c.root, c.quality);
                score += 4 * detail::sharedTones(tones, classes) - 4 * std::popcount(static_cast<std::uint16_t>(tones & ~classes));
            }
            if (!chords.empty()) {
                score += 3 * detail::sharedTones(chordClasses(chords.front().root, chords.front().quality), home);
                // A closing dominant seventh points at the key it resolves to.
                const auto& last = chords.back();
                if (last.quality == ChordType::dominant7 && (last.root + 5) % 12 == tonic) score += 12;
                else score += 2 * detail::sharedTones(chordClasses(last.root, last.quality), home);
            }
            if (score > bestScore) { bestScore = score; bestTonic = tonic; bestMinor = minor; }
        }
    return detail::keyFrom(bestTonic, scaleMask(bestMinor ? ScaleType::naturalMinor : ScaleType::major), true);
}

// What could follow the last chord of `chords` (in Song order). An empty list suggests ways to start.
inline std::vector<ChordSuggestion> suggestNextChords(const ProjectMusicalScale& scale, const std::vector<timeline::SongChord>& chords,
                                                      std::size_t limit) {
    const auto key = suggestKey(scale, chords);
    const auto in = std::string(" in ") + key.name() + (key.assumed ? " (read from your chords)" : "");
    std::vector<ChordSuggestion> list;
    const auto add = [&](int degree, double score, const std::string& why, bool seventh = false) {
        detail::offer(list, detail::degreeRoot(key, degree), detail::diatonic(key, degree, seventh), score,
                      std::string(detail::numeral(degree, key.minor)) + ": " + why + in);
    };

    if (chords.empty()) {
        add(0, 100, "start at home");
        if (key.minor) { add(5, 60, "a softer opening"); add(3, 55, "starts away from home"); add(6, 50, "a brighter opening"); }
        else { add(5, 60, "a softer opening"); add(3, 55, "starts away from home"); add(1, 45, "leads towards V"); }
        return detail::best(std::move(list), limit);
    }

    const auto& last = chords.back();
    const int degree = detail::degreeOf(key, last.root);
    const auto& moves = key.minor ? detail::minorMoves : detail::majorMoves;
    if (degree >= 0)
        for (int i = 0; i < 5 && moves[degree][i] >= 0; ++i)
            add(moves[degree][i], 90.0 - 8.0 * i, std::string("a usual step after ") + detail::numeral(degree, key.minor));
    else
        for (const int d : {0, 3, 4, 5}) add(d, 60.0 - d, "brings the music back into the key");

    // A dominant seventh wants to fall a fifth, wherever it is.
    if (last.quality == ChordType::dominant7 || last.quality == ChordType::dominant7sus4) {
        const int target = (last.root + 5) % 12, d = detail::degreeOf(key, target);
        if (d >= 0) add(d, 120, "resolves the dominant seventh");
    }
    // The minor key's major V, from its raised leading tone.
    if (key.minor && degree != 4)
        detail::offer(list, key.tonic + 7, ChordType::dominant7, degree == 3 || degree == 1 ? 88 : 62,
                      "V7: the raised leading tone pulls back to i" + in);
    // Colour from outside the key.
    if (!key.minor) {
        detail::offer(list, key.tonic + 5, ChordType::minor, degree == 3 ? 58 : 34, "iv borrowed from the parallel minor" + in);
        detail::offer(list, key.tonic + 10, ChordType::major, degree == 0 ? 40 : 30, "bVII borrowed from the parallel minor" + in);
    }
    add(4, 30, "sets up a return home", true);

    // Not the chord just played again, and a little less the one before it, so a suggestion moves on.
    const auto same = [](const ChordSuggestion& s, const timeline::SongChord& c) {
        return s.root == c.root && (s.quality == c.quality || chordClasses(s.root, s.quality) == chordClasses(c.root, c.quality));
    };
    std::erase_if(list, [&](const ChordSuggestion& s) { return same(s, last); });
    if (chords.size() > 1)
        for (auto& s : list)
            if (s.score < 110 && same(s, chords[chords.size() - 2])) s.score -= 12;
    return detail::best(std::move(list), limit);
}

// What could stand in for chord `chordId`. `melody` holds the pitch classes played over it (0 for none).
inline std::vector<ChordSuggestion> suggestReplacements(const ProjectMusicalScale& scale, const std::vector<timeline::SongChord>& chords,
                                                        std::uint32_t chordId, std::uint16_t melody, std::size_t limit) {
    const auto at = std::find_if(chords.begin(), chords.end(), [&](const auto& c) { return c.id == chordId; });
    if (at == chords.end()) return {};
    const auto original = *at;
    const auto key = suggestKey(scale, chords);
    const auto in = std::string(" in ") + key.name() + (key.assumed ? " (read from your chords)" : "");
    const auto tones = chordClasses(original.root, original.quality);
    std::vector<ChordSuggestion> list;
    const auto add = [&](int root, ChordType quality, double base, const std::string& why) {
        root = ((root % 12) + 12) % 12;
        if (root == original.root && quality == original.quality) return;
        const auto candidate = chordClasses(root, quality);
        double score = base + 6.0 * detail::sharedTones(candidate, tones) - 7.0 * std::popcount(static_cast<std::uint16_t>(candidate & ~key.classes()));
        score += 22.0 * detail::sharedTones(candidate, melody) - 16.0 * std::popcount(static_cast<std::uint16_t>(melody & ~candidate));
        if (at + 1 != chords.end() && (root + 5) % 12 == (at + 1)->root) score += 8;   // falls a fifth into what follows
        detail::offer(list, root, quality, score, why);
    };

    for (int d = 0; d < 7; ++d) {
        const int root = detail::degreeRoot(key, d);
        const int shared = detail::sharedTones(chordClasses(root, detail::diatonic(key, d, false)), tones);
        // With a melody, a diatonic chord that holds its notes counts even when it shares little with the original.
        if (root != original.root && (shared >= 2 || detail::sharedTones(chordClasses(root, detail::diatonic(key, d, false)), melody) > 0)) {
            add(root, detail::diatonic(key, d, false), 40, std::string(detail::numeral(d, key.minor)) + ": shares " + std::to_string(shared) + " notes" + in);
            add(root, detail::diatonic(key, d, true), 34, std::string(detail::numeral(d, key.minor)) + " with its seventh" + in);
        }
    }
    const int degree = detail::degreeOf(key, original.root);
    if (degree >= 0) {
        add(original.root, detail::diatonic(key, degree, true), 46, "the same chord with its seventh" + in);
        add(original.root, detail::diatonic(key, degree, false), 40, "the plain triad" + in);
    }
    // REQ-43: extended and altered stand-ins.
    if (original.quality == ChordType::major || original.quality == ChordType::major7) {
        add(original.root, ChordType::addNine, 24, "an added ninth for a brighter shine");
        add(original.root, ChordType::major9, 22, "a major ninth, lush and settled");
    }
    if (original.quality == ChordType::minor || original.quality == ChordType::minor7) {
        add(original.root, ChordType::minor9, 24, "a minor ninth, deeper colour");
        add(original.root, ChordType::minor11, 18, "a minor eleventh, wide and hazy");
    }
    if (original.quality == ChordType::dominant7) {
        add(original.root, ChordType::dominant9, 30, "the same pull with a ninth on top");
        add(original.root, ChordType::dominant13, 24, "a thirteenth, the jazz ending on a dominant");
        add(original.root, ChordType::dominant7flat9, 22, "a flat ninth, a darker pull home");
        add(original.root, ChordType::dominant7sharp9, 16, "a sharp ninth, gritty and bluesy");
    }
    add(original.root, ChordType::suspended4, 26, "suspends the third, for tension before release");
    add(original.root, ChordType::suspended2, 20, "an open sound with no third");
    if (original.quality == ChordType::major) {
        add(original.root, ChordType::major6, 28, "a sixth for a warmer ending");
        add(original.root, ChordType::minor, 18, "the parallel minor, a darker turn");
    }
    if (original.quality == ChordType::minor) add(original.root, ChordType::major, 18, "the parallel major, a brighter turn");
    if (original.quality == ChordType::dominant7) {
        add(original.root + 6, ChordType::dominant7, 56, "tritone substitute: the same guide tones, a half step above the target");
        add(original.root, ChordType::dominant7sus4, 30, "delays the third");
    }
    return detail::best(std::move(list), limit);
}

} // namespace alien::music
