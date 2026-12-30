#pragma once
// INTEL-01: whole progressions for the chord assistant, worked out on this computer. A row has one chord a bar in one of
// three flavours: Safe (plain chords of the key), Colour (richer chords of the key) and Bold (at least one chord from
// outside it). Each bar's options are scored for how well they hold the melody, how usual the step from the chord before
// is, and the part and mood asked for; the best path through the bars wins. The rules are ordinary functional harmony,
// written for this project. Deterministic: another take number gives another row. Pure functions, message thread.
#include "ChordSuggest.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <string>
#include <vector>

namespace alien::music {

enum class IdeaKind { safe, colour, bold };
enum class IdeaPart { any, intro, verse, chorus, bridge };
enum class IdeaMood { any, happy, sad, dreamy, tense, hopeful, dark, uplifting };
enum class IdeaStyle { any, pop, rock, house, hipHop, jazz };
// REQ-43: the row's second half moves to a key this many semitones higher.
enum class IdeaLift { none, halfStep, wholeStep };
inline constexpr int maxIdeaBars = 64;

inline const char* ideaKindName(IdeaKind kind) noexcept {
    return kind == IdeaKind::safe ? "Safe" : kind == IdeaKind::colour ? "Colour" : "Bold";
}

// What the Song holds where the chords will go.
struct IdeaContext {
    ProjectMusicalScale scale;
    std::vector<timeline::SongChord> chords;   // the whole chord track
    std::int64_t start{};                      // the Song tick of the first bar
    std::vector<std::uint16_t> melody;         // the pitch classes heard in each bar from there, 0 for none
};
struct IdeaRequest {
    IdeaContext song;
    IdeaPart part{IdeaPart::any};
    IdeaMood mood{IdeaMood::any};
    int bars{8};
    std::uint32_t take{1};
    IdeaStyle style{IdeaStyle::any};
    bool passing{};                    // REQ-43: two chords in a bar where a passing chord leads into the next
    IdeaLift lift{IdeaLift::none};
};
struct IdeaChord {
    int bar{1}, bars{1}, root{};               // bar 1 is the first bar of the row
    ChordType quality{ChordType::major};
    bool locked{};
    std::string reason;
    // REQ-43: a passing chord taking the second half of this chord's last bar; -1 for none.
    int passRoot{-1};
    ChordType passQuality{ChordType::major};
};

// "Am", "Fmaj7": the short names musicians write.
inline std::string chordSymbol(int root, ChordType quality) {
    static constexpr const char* suffix[timeline::chordQualityCount]{"", "m", "dim", "aug", "sus2", "sus4", "7", "maj7", "m7", "6", "m6", "dim7", "m7b5", "m(maj7)", "7sus4",
        "9", "maj9", "m9", "add9", "6/9", "11", "m11", "13", "maj13", "7b9", "7#9", "7b5", "7#5", "maj7#11"};
    return std::string(timeline::chordRootName(root)) + (timeline::validChordQuality(quality) ? suffix[static_cast<int>(quality)] : "?");
}

namespace detail {

struct IdeaOption {
    int root{};
    ChordType quality{ChordType::major};
    int degree{-1};      // the job it does in the key, 0 for home; -1 for a chord that only leads to `target`
    int target{-1};      // the root it has to move to, or -1
    bool outside{};      // borrowed from outside the key, as a listener would hear it
    std::string why;
    bool plain() const noexcept {
        return quality == ChordType::major || quality == ChordType::minor || quality == ChordType::diminished || quality == ChordType::augmented;
    }
};

inline std::string degreeWhy(int degree, bool minor) {
    static constexpr const char* major[]{"The home chord: the music settles here.", "A gentle step that wants to move on.", "A softer relative of the home chord.",
        "Moves away from home and opens things up.", "Leans back towards the home chord.", "The home chord's sadder relative.", "Restless: it wants to move on."};
    static constexpr const char* minors[]{"The home chord: the music settles here.", "Restless: it wants to move on.", "The home chord's brighter relative.",
        "Moves away from home and deepens the mood.", "Leans gently back towards the home chord.", "A warm lift away from home.", "Bright, and points back towards home."};
    return (minor ? minors : major)[degree];
}

inline std::vector<IdeaOption> ideaOptions(const SuggestKey& key, IdeaKind kind) {
    std::vector<IdeaOption> list;
    const auto add = [&](int root, ChordType quality, int degree, std::string why, bool outside = false, int target = -1) {
        root = ((root % 12) + 12) % 12;
        if (std::none_of(list.begin(), list.end(), [&](const auto& o) { return o.root == root && o.quality == quality; }))
            list.push_back({root, quality, degree, target, outside, std::move(why)});
    };
    const auto inKey = [&](int root, ChordType quality) { return (chordClasses(root % 12, quality) & ~key.classes()) == 0; };
    for (int d = 0; d < 7; ++d) {
        const auto quality = diatonic(key, d, false);
        if (quality == ChordType::major || quality == ChordType::minor) add(degreeRoot(key, d), quality, d, degreeWhy(d, key.minor));
    }
    // A minor key borrows its major fifth chord so often that it counts as its own.
    const std::string hardPull = "Pulls strongly back towards the home chord.";
    if (key.minor) add(key.tonic + 7, ChordType::major, 4, hardPull);
    if (kind == IdeaKind::safe) return list;

    for (int d = 0; d < 7; ++d)
        if (const auto quality = diatonic(key, d, true); quality != ChordType::augmented && quality != ChordType::diminished7)
            add(degreeRoot(key, d), quality, d, degreeWhy(d, key.minor) + " Its extra note makes it richer.");
    if (key.minor) add(key.tonic + 7, ChordType::dominant7, 4, hardPull);
    for (const int d : {0, 3, 4}) {
        const int root = degreeRoot(key, d);
        const std::string open = " Left open, neither happy nor sad.";
        if (inKey(root, ChordType::suspended2)) add(root, ChordType::suspended2, d, degreeWhy(d, key.minor) + open);
        if (inKey(root, ChordType::suspended4)) add(root, ChordType::suspended4, d, degreeWhy(d, key.minor) + open);
        const auto sixth = diatonic(key, d, false) == ChordType::minor ? ChordType::minor6 : ChordType::major6;
        if (d != 4 && inKey(root, sixth)) add(root, sixth, d, degreeWhy(d, key.minor) + " Its extra note makes it warmer.");
    }
    if (inKey(key.tonic + 7, ChordType::dominant7sus4)) add(key.tonic + 7, ChordType::dominant7sus4, 4, "Holds back before the return home.");
    // REQ-43: ninths where the key holds them.
    for (const int d : {0, 1, 3, 4, 5}) {
        const int root = degreeRoot(key, d);
        const auto triad = diatonic(key, d, false);
        if (triad == ChordType::major && inKey(root, ChordType::addNine)) add(root, ChordType::addNine, d, degreeWhy(d, key.minor) + " An added ninth lets it shine.");
        if (triad == ChordType::minor && inKey(root, ChordType::minor9)) add(root, ChordType::minor9, d, degreeWhy(d, key.minor) + " Its ninth gives it depth.");
    }
    if (kind == IdeaKind::colour) return list;

    if (key.minor) {
        add(key.tonic + 5, ChordType::major, 3, "A bright surprise from outside the key.", true);
        add(key.tonic + 1, ChordType::major, 1, "Dark and dramatic, from just above home.", true);
    } else {
        add(key.tonic + 5, ChordType::minor, 3, "Borrowed from the minor key: a wistful turn.", true);
        add(key.tonic + 10, ChordType::major, 6, "Borrowed from the minor key: a bold, open sound.", true);
        add(key.tonic + 8, ChordType::major, 5, "Borrowed from the minor key: a dramatic lift.", true);
        add(key.tonic + 3, ChordType::major, 2, "Borrowed from the minor key: a sudden change of light.", true);
    }
    for (int d = 1; d < 7; ++d) {
        const auto quality = diatonic(key, d, false);
        if (quality != ChordType::major && quality != ChordType::minor) continue;
        const int target = degreeRoot(key, d);
        if (!inKey(target + 7, ChordType::dominant7)) add(target + 7, ChordType::dominant7, -1, "From outside the key: pulls strongly into the next chord.", true, target);
    }
    for (const int d : {0, 1, 4}) {
        const int target = degreeRoot(key, d);
        if (!inKey(target + 1, ChordType::dominant7)) add(target + 1, ChordType::dominant7, -1, "From outside the key: slides down a half step into the next chord.", true, target);
    }
    return list;
}

// A chord that may be none of the options: one kept from the online assistant, or from before the key changed.
inline IdeaOption ideaOptionFor(const SuggestKey& key, int root, ChordType quality) {
    for (auto& o : ideaOptions(key, IdeaKind::bold)) if (o.root == root && o.quality == quality) return o;
    IdeaOption o{root, quality, degreeOf(key, root), -1, (chordClasses(root, quality) & ~key.classes()) != 0, {}};
    o.why = o.outside ? "Has a note from outside the key, for surprise." : "Uses only notes from the key.";
    return o;
}

// A repeatable number from 0 up to 1 (splitmix64's finaliser over the mixed-in values).
inline double ideaChance(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d) noexcept {
    std::uint64_t x = a * 0x9e3779b97f4a7c15ull ^ (b + 1) * 0xbf58476d1ce4e5b9ull ^ (c + 1) * 0x94d049bb133111ebull ^ (d + 1) * 0xd6e8feb86659fd93ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return static_cast<double>((x ^ (x >> 31)) >> 11) * 0x1.0p-53;
}

inline constexpr double dangling = -200.0;

// How well an option suits bar `index` (from 0) on its own.
inline double ideaFit(const IdeaRequest& r, const IdeaOption& o, int index, const SuggestKey& key) noexcept {
    double score = 0.0;
    // The melody weighs heaviest: a chord that holds all of its notes gains as much as one that holds none loses.
    if (const auto melody = static_cast<std::size_t>(index) < r.song.melody.size() ? r.song.melody[static_cast<std::size_t>(index)] : std::uint16_t{0}; melody != 0) {
        const int all = std::popcount(melody), held = sharedTones(melody, chordClasses(o.root, o.quality));
        score += 90.0 * (2 * held - all) / all;
    }
    if (o.quality == ChordType::halfDiminished7) score -= 8.0;
    if (!key.minor && o.degree == 2) score -= 4.0;
    // Open chords are a spice: a row of them has no shape.
    if (o.quality == ChordType::suspended2 || o.quality == ChordType::suspended4) score -= 14.0;
    if (o.quality == ChordType::dominant7sus4 || o.quality == ChordType::minor6) score -= 8.0;

    const bool major = o.quality == ChordType::major || o.quality == ChordType::major7 || o.quality == ChordType::major6;
    const bool minor = o.quality == ChordType::minor || o.quality == ChordType::minor7 || o.quality == ChordType::minor6;
    const bool open = o.quality == ChordType::major7 || o.quality == ChordType::suspended2 || o.quality == ChordType::suspended4 || o.quality == ChordType::minor7;
    switch (r.mood) {
    case IdeaMood::any: break;
    case IdeaMood::happy: score += major ? 9.0 : minor ? -5.0 : 0.0; break;
    case IdeaMood::sad: score += minor ? 9.0 : major ? -5.0 : 0.0; break;
    case IdeaMood::dreamy: score += (open ? 9.0 : 0.0) + (o.degree == 3 || o.degree == 5 ? 5.0 : 0.0); break;
    case IdeaMood::tense: score += (minor || o.quality == ChordType::dominant7 || o.quality == ChordType::halfDiminished7 ? 8.0 : 0.0) + (o.degree == 0 ? -6.0 : 0.0); break;
    case IdeaMood::hopeful: score += (major ? 5.0 : 0.0) + (o.degree == 3 || o.degree == 4 ? 5.0 : 0.0); break;
    case IdeaMood::dark: score += (minor || o.quality == ChordType::halfDiminished7 || o.quality == ChordType::diminished ? 10.0 : major ? -6.0 : 0.0)
                                  + (o.degree == 5 || o.degree == 3 ? 3.0 : 0.0); break;
    case IdeaMood::uplifting: score += (major ? 8.0 : minor ? -3.0 : 0.0) + (o.degree == 3 || o.degree == 4 ? 7.0 : 0.0); break;
    }
    // REQ-34: what a style of music usually leans on.
    const bool seventh = o.quality == ChordType::major7 || o.quality == ChordType::minor7 || o.quality == ChordType::dominant7;
    const bool main = o.degree == 0 || o.degree == 3 || o.degree == 4 || o.degree == 5;
    switch (r.style) {
    case IdeaStyle::any: break;
    case IdeaStyle::pop: score += (o.plain() ? 5.0 : -3.0) + (main ? 6.0 : 0.0); break;
    case IdeaStyle::rock: score += (seventh ? -8.0 : 0.0) + (major ? 4.0 : 0.0) + (o.degree == 3 || o.degree == 4 || o.degree == 6 ? 6.0 : 0.0); break;
    case IdeaStyle::house: score += o.quality == ChordType::minor7 || o.quality == ChordType::major7 ? 9.0 : minor ? 6.0 : 0.0; break;
    case IdeaStyle::hipHop: score += (minor ? 7.0 : 0.0) + (seventh ? 6.0 : 0.0); break;
    case IdeaStyle::jazz: score += (seventh || o.quality == ChordType::halfDiminished7 ? 10.0 : -4.0) + (o.degree == 1 || o.degree == 4 ? 8.0 : 0.0); break;
    }

    const bool first = index == 0, last = index == r.bars - 1;
    if (first) {
        if (r.part == IdeaPart::bridge) score += o.degree == 0 ? -20.0 : o.degree == 3 || o.degree == 5 || o.degree == 1 ? 12.0 : 0.0;
        else score += o.degree == 0 ? (r.part == IdeaPart::chorus ? 45.0 : 20.0) : o.degree == 5 || o.degree == 3 ? 8.0 : 0.0;
        if (o.outside) score -= 15.0;
    } else if (index % 4 == 0 && o.degree == 0) score += 8.0;   // a new phrase
    if (last) {
        switch (r.part) {
        case IdeaPart::any: score += o.degree == 4 ? 10.0 : o.degree == 0 ? 4.0 : 0.0; break;
        case IdeaPart::intro: score += o.degree == 4 || o.degree == 0 ? 12.0 : 0.0; break;
        case IdeaPart::verse: score += o.degree == 4 ? 28.0 : o.degree == 3 ? 16.0 : o.degree == 0 ? -25.0 : 0.0; break;
        case IdeaPart::chorus: score += o.degree == 0 ? 18.0 : o.degree == 4 ? 12.0 : 0.0; break;
        case IdeaPart::bridge: score += o.degree == 4 ? 32.0 : o.degree == 0 ? -20.0 : 0.0; break;
        }
        if (o.target >= 0) score += dangling;   // nothing for it to lead to
    }
    return score;
}

// How well `to` follows `from`.
inline double ideaStep(const IdeaOption& from, const IdeaOption& to, const SuggestKey& key) noexcept {
    if (from.target >= 0) return to.root == from.target && to.target < 0 ? 22.0 : dangling;
    if (from.root == to.root) {
        const bool settles = (from.quality == ChordType::suspended2 || from.quality == ChordType::suspended4 || from.quality == ChordType::dominant7sus4)
                             && to.quality != from.quality && to.degree == from.degree;
        return settles ? 6.0 : -35.0;
    }
    if (to.target >= 0) return 2.0;
    double score = -4.0;
    if (from.degree >= 0 && to.degree >= 0) {
        const auto& moves = (key.minor ? minorMoves : majorMoves)[from.degree];
        for (int i = 0; i < 5 && moves[i] >= 0; ++i) if (moves[i] == to.degree) score = 20.0 - 4.0 * i;
    }
    if (from.outside && to.outside) score -= 15.0;
    return score;
}

inline std::string melodyWhy(const IdeaRequest& r, int index, int root, ChordType quality) {
    const auto melody = index >= 0 && static_cast<std::size_t>(index) < r.song.melody.size() ? r.song.melody[static_cast<std::size_t>(index)] : std::uint16_t{0};
    if (melody == 0) return {};
    return " Holds " + std::to_string(sharedTones(melody, chordClasses(root, quality))) + " of the " + std::to_string(std::popcount(melody))
         + (std::popcount(melody) == 1 ? " melody note here." : " melody notes here.");
}

} // namespace detail

// The key the ideas are in: the project's, else the one read from the chord track, else the one read from the melody.
inline SuggestKey ideaKey(const IdeaContext& song) {
    const auto key = suggestKey(song.scale, song.chords);
    if (!key.assumed || !song.chords.empty()) return key;
    int bestScore = 0, tonic = 0;
    bool minor = false;
    const auto first = std::find_if(song.melody.begin(), song.melody.end(), [](auto m) { return m != 0; });
    if (first == song.melody.end()) return key;
    const auto last = std::find_if(song.melody.rbegin(), song.melody.rend(), [](auto m) { return m != 0; });
    bool any = false;
    for (int t = 0; t < 12; ++t)
        for (const bool isMinor : {false, true}) {
            const auto classes = fromRoot(scaleMask(isMinor ? ScaleType::naturalMinor : ScaleType::major), t);
            const auto home = chordClasses(t, isMinor ? ChordType::minor : ChordType::major);
            int score = 2 * detail::sharedTones(*first, home) + 2 * detail::sharedTones(*last, home);
            for (const auto m : song.melody) score += 2 * detail::sharedTones(m, classes) - 4 * std::popcount(static_cast<std::uint16_t>(m & ~classes));
            if (!any || score > bestScore) { any = true; bestScore = score; tonic = t; minor = isMinor; }
        }
    return detail::keyFrom(tonic, scaleMask(minor ? ScaleType::naturalMinor : ScaleType::major), true);
}
inline std::string ideaKeyText(const IdeaContext& song) {
    const auto key = ideaKey(song);
    const bool melody = std::any_of(song.melody.begin(), song.melody.end(), [](auto m) { return m != 0; });
    return key.name() + (!key.assumed ? "" : !song.chords.empty() ? " (read from your chords)" : melody ? " (read from your melody)" : " (no key set)");
}

// REQ-43: the key change of a finished row: its second half moves up. Locked chords keep their pitch.
inline bool liftsAt(const IdeaRequest& request, std::size_t rowSize, std::size_t index) noexcept {
    return request.lift != IdeaLift::none && rowSize >= 4 && index >= rowSize / 2;
}

// Why the chord at `index` is there, in plain words.
inline std::string ideaReason(const IdeaRequest& request, const std::vector<IdeaChord>& row, std::size_t index) {
    if (index >= row.size()) return {};
    const auto& c = row[index];
    const bool lifted = liftsAt(request, row.size(), index) && !c.locked;
    const int back = lifted ? 12 - static_cast<int>(request.lift) : 0;
    auto o = detail::ideaOptionFor(ideaKey(request.song), (c.root + back) % 12, c.quality);
    // A pull into a chord that is not there would be a false reason.
    if (o.target >= 0 && (index + 1 >= row.size() || (row[index + 1].root + back) % 12 != o.target)) o.why = "Has a note from outside the key, for surprise.";
    std::string extra = lifted ? " Here the row has moved to a higher key." : "";
    if (c.passRoot >= 0) extra += " Then " + chordSymbol(c.passRoot, c.passQuality) + " leads into the next chord.";
    return o.why + (lifted ? std::string() : detail::melodyWhy(request, c.bar - 1, c.root, c.quality)) + extra;
}

namespace detail {
// REQ-43: the chord that leads from `from` into `to`, by the row's flavour. Nothing when the two are the same chord.
inline bool passingChord(IdeaKind kind, const IdeaChord& from, const IdeaChord& to, int& root, ChordType& quality) noexcept {
    if (from.root == to.root && from.quality == to.quality) return false;
    if (kind == IdeaKind::safe) { root = (to.root + 7) % 12; quality = ChordType::dominant7; }          // its own V7
    else if (kind == IdeaKind::colour) { root = (to.root + 11) % 12; quality = ChordType::diminished7; }   // a half step below
    else { root = (to.root + 1) % 12; quality = ChordType::dominant7; }                                 // the tritone substitute
    return root != from.root || quality != from.quality;
}
} // namespace detail

// REQ-43: the key change of a finished row: its second half moves up. Locked chords keep their pitch.
inline void liftIdea(const IdeaRequest& request, std::vector<IdeaChord>& row) {
    for (std::size_t i = 0; i < row.size(); ++i)
        if (liftsAt(request, row.size(), i) && !row[i].locked) row[i].root = (row[i].root + static_cast<int>(request.lift)) % 12;
}
// REQ-43: the passing chords of a row. The bar before a key change always gets the new key's dominant, so the change is
// prepared; `passing` adds one wherever the chord changes.
inline void passingChords(const IdeaRequest& request, IdeaKind kind, std::vector<IdeaChord>& row) {
    for (auto& c : row) c.passRoot = -1;
    for (std::size_t i = 0; i + 1 < row.size(); ++i) {
        auto& c = row[i];
        int root = 0;
        ChordType quality{};
        if (!liftsAt(request, row.size(), i) && liftsAt(request, row.size(), i + 1)) {
            c.passRoot = (ideaKey(request.song).tonic + static_cast<int>(request.lift) + 7) % 12;
            c.passQuality = ChordType::dominant7;
        } else if (request.passing && detail::passingChord(kind, c, row[i + 1], root, quality)) {
            c.passRoot = root;
            c.passQuality = quality;
        }
    }
}

// One row. The chords of `keep` that are locked stay in their bars.
inline std::vector<IdeaChord> chordIdea(const IdeaRequest& asked, IdeaKind kind, const std::vector<IdeaChord>& keep = {}) {
    auto request = asked;
    request.bars = std::clamp(request.bars, 1, maxIdeaBars);
    const auto key = ideaKey(request.song);
    const auto options = detail::ideaOptions(key, kind);
    const auto bars = static_cast<std::size_t>(request.bars);

    std::vector<std::vector<detail::IdeaOption>> choices(bars, options);
    std::vector<bool> locked(bars, false);
    for (const auto& c : keep)
        for (int b = c.bar; c.locked && b < c.bar + c.bars; ++b)
            if (b >= 1 && b <= request.bars) {
                choices[static_cast<std::size_t>(b - 1)] = {detail::ideaOptionFor(key, c.root, c.quality)};
                locked[static_cast<std::size_t>(b - 1)] = true;
            }
    const timeline::SongChord* before = nullptr;
    for (const auto& c : request.song.chords) if (c.end <= request.song.start) before = &c;

    // The best path through the bars. Paths that have shown what makes the row Colour or Bold are kept apart from those
    // that have not, so the row can be made to have it.
    struct Cell { double score[2]; int from[2]; int fromShown[2]; };
    constexpr double none = -1e18;
    const auto shows = [&](const detail::IdeaOption& o) { return kind == IdeaKind::safe || (kind == IdeaKind::colour ? !o.plain() : o.outside); };
    const auto solve = [&](std::uint64_t salt) {
        std::vector<std::vector<Cell>> best(bars);
        for (std::size_t b = 0; b < bars; ++b)
            for (const auto& o : choices[b]) {
                Cell cell{{none, none}, {-1, -1}, {0, 0}};
                double own = detail::ideaFit(request, o, static_cast<int>(b), key) + (kind == IdeaKind::colour && !o.plain() ? 14.0 : kind == IdeaKind::bold && !o.plain() && !o.outside ? -6.0 : 0.0)
                           - (o.outside ? 6.0 : 0.0)
                           // The same bar of each phrase leans the same way, so a long row sounds like phrases.
                           + 24.0 * detail::ideaChance(request.take + 1000 * salt, static_cast<std::uint64_t>(kind), b % 4,
                                                       static_cast<std::uint64_t>(o.root * timeline::chordQualityCount + static_cast<int>(o.quality)));
                const int now = shows(o) ? 1 : 0;
                if (b == 0) {
                    if (before != nullptr) own += 0.5 * std::max(-40.0, detail::ideaStep(detail::ideaOptionFor(key, before->root, before->quality), o, key));
                    cell.score[now] = own;
                } else
                    for (std::size_t p = 0; p < best[b - 1].size(); ++p) {
                        const double step = detail::ideaStep(choices[b - 1][p], o, key);
                        for (int shown = 0; shown < 2; ++shown) {
                            if (best[b - 1][p].score[shown] <= none) continue;
                            const double score = best[b - 1][p].score[shown] + step + own;
                            const int s = shown | now;
                            if (score > cell.score[s]) { cell.score[s] = score; cell.from[s] = static_cast<int>(p); cell.fromShown[s] = shown; }
                        }
                    }
                best[b].push_back(cell);
            }
        int shown = 0, at = -1;
        for (int s = 1; s >= 0 && at < 0; --s) {
            double top = none;
            for (std::size_t i = 0; i < best.back().size(); ++i)
                if (best.back()[i].score[s] > top) { top = best.back()[i].score[s]; at = static_cast<int>(i); shown = s; }
        }
        std::vector<IdeaChord> row(bars);
        for (std::size_t b = bars; b-- > 0;) {
            const auto& o = choices[b][static_cast<std::size_t>(at)];
            row[b] = {static_cast<int>(b) + 1, 1, o.root, o.quality, locked[b], {}};
            const auto& cell = best[b][static_cast<std::size_t>(at)];
            at = cell.from[shown];
            shown = cell.fromShown[shown];
        }
        return row;
    };
    // A row that only goes back and forth between two chords is asked for again; a melody or kept chords may leave no choice.
    std::vector<IdeaChord> row;
    for (std::uint64_t salt = 0; salt < 8; ++salt) {
        row = solve(salt);
        std::vector<int> different;
        for (const auto& c : row) {
            const int name = c.root * timeline::chordQualityCount + static_cast<int>(c.quality);
            if (std::find(different.begin(), different.end(), name) == different.end()) different.push_back(name);
        }
        if (different.size() >= std::min<std::size_t>(3, bars)) break;
    }
    liftIdea(request, row);
    passingChords(request, kind, row);
    for (std::size_t i = 0; i < row.size(); ++i) row[i].reason = ideaReason(request, row, i);
    return row;
}

// What could take the place of the chord at `index`, best first: chords of every flavour that suit its neighbours and
// the melody.
inline std::vector<ChordSuggestion> ideaSwaps(const IdeaRequest& request, const std::vector<IdeaChord>& row, std::size_t index, std::size_t limit) {
    if (index >= row.size()) return {};
    const auto key = ideaKey(request.song);
    const auto& now = row[index];
    std::vector<ChordSuggestion> list;
    for (const auto& o : detail::ideaOptions(key, IdeaKind::bold)) {
        if (o.root == now.root && o.quality == now.quality) continue;
        double score = detail::ideaFit(request, o, now.bar - 1, key) - (o.outside ? 6.0 : 0.0);
        if (index > 0) score += detail::ideaStep(detail::ideaOptionFor(key, row[index - 1].root, row[index - 1].quality), o, key);
        if (index + 1 < row.size()) {
            const auto step = detail::ideaStep(o, detail::ideaOptionFor(key, row[index + 1].root, row[index + 1].quality), key);
            if (step <= detail::dangling) continue;
            score += step;
        } else if (o.target >= 0) continue;
        list.push_back({o.root, o.quality, score, o.why + detail::melodyWhy(request, now.bar - 1, o.root, o.quality)});
    }
    return detail::best(std::move(list), limit);
}

} // namespace alien::music
