// INTEL-01: offline chord and pattern suggestions from the project scale and the Song chord track.
#include "ChordSuggest.h"
#include "PatternSuggest.h"
#include <cstdlib>
#include <iostream>
#include <set>

using namespace alien;

namespace {
void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); }
}
timeline::SongChord chord(int root, ChordType quality, std::int64_t bar, std::uint32_t id = 0) {
    return {id ? id : static_cast<std::uint32_t>(bar + 1), bar * 3840, (bar + 1) * 3840, root, quality};
}
bool has(const std::vector<music::ChordSuggestion>& list, int root, ChordType quality) {
    for (const auto& s : list) if (s.root == root && s.quality == quality) return true;
    return false;
}
void wellFormed(const std::vector<music::ChordSuggestion>& list, std::size_t limit) {
    require(!list.empty() && list.size() <= limit, "a suggestion list has 1 to limit entries");
    std::set<std::pair<int, int>> seen;
    double previous = 1e9;
    for (const auto& s : list) {
        require(timeline::validChordRoot(s.root) && timeline::validChordQuality(s.quality), "suggestions are real chords");
        require(!s.reason.empty(), "every suggestion says why");
        require(seen.insert({s.root, static_cast<int>(s.quality)}).second, "no chord is suggested twice");
        require(s.score <= previous, "best first");
        previous = s.score;
    }
}

void nextChordTests() {
    const ProjectMusicalScale c{true, 0, ScaleType::major};
    const std::vector<timeline::SongChord> dominant{chord(2, ChordType::minor, 0), chord(7, ChordType::dominant7, 1)};
    const auto resolved = music::suggestNextChords(c, dominant, 6);
    wellFormed(resolved, 6);
    require(resolved.front().root == 0 && resolved.front().quality == ChordType::major, "G7 in C resolves to C first");

    const auto fromTonic = music::suggestNextChords(c, {chord(0, ChordType::major, 0)}, 6);
    require(has(fromTonic, 5, ChordType::major) && has(fromTonic, 7, ChordType::major) && has(fromTonic, 9, ChordType::minor),
            "IV, V and vi follow I");
    require(!has(fromTonic, 0, ChordType::major), "the same chord again is not a suggestion");

    const ProjectMusicalScale aMinor{true, 9, ScaleType::naturalMinor};
    const auto minor = music::suggestNextChords(aMinor, {chord(2, ChordType::minor, 0)}, 6);
    require(has(minor, 4, ChordType::dominant7) || has(minor, 4, ChordType::major), "minor keys offer the raised-leading-tone V");

    const auto start = music::suggestNextChords(c, {}, 4);
    wellFormed(start, 4);
    require(start.front().root == 0, "an empty chord track starts on the tonic");

    const auto inferred = music::suggestNextChords({}, {chord(2, ChordType::major, 0), chord(9, ChordType::dominant7, 1)}, 6);
    require(inferred.front().root == 2 && inferred.front().quality == ChordType::major, "with no scale the key comes from the chords");
    require(inferred.front().reason.find("D major") != std::string::npos, "and the reason names the assumed key");

    const auto again = music::suggestNextChords(c, dominant, 6);
    require(again.size() == resolved.size() && again.front().root == resolved.front().root, "deterministic");
    require(music::suggestNextChords(c, dominant, 0).empty(), "a zero limit gives nothing");
}

void replacementTests() {
    const ProjectMusicalScale c{true, 0, ScaleType::major};
    const std::vector<timeline::SongChord> song{chord(0, ChordType::major, 0, 10), chord(7, ChordType::dominant7, 1, 11),
                                                chord(0, ChordType::major, 2, 12)};
    const auto tonic = music::suggestReplacements(c, song, 10, 0, 8);
    wellFormed(tonic, 8);
    require(has(tonic, 9, ChordType::minor) || has(tonic, 9, ChordType::minor7), "the relative minor can stand in for I");
    require(has(tonic, 0, ChordType::major7), "I can take its seventh");
    require(!has(tonic, 0, ChordType::major), "the chord itself is not a replacement");

    const auto five = music::suggestReplacements(c, song, 11, 0, 8);
    require(has(five, 1, ChordType::dominant7), "a dominant seventh offers its tritone substitute");

    // A melody holding F over the tonic: chords containing F rank above those without it.
    const auto withMelody = music::suggestReplacements(c, song, 10, static_cast<std::uint16_t>(1u << 5), 8);
    require(!withMelody.empty() && (music::chordClasses(withMelody.front().root, withMelody.front().quality) & (1u << 5)) != 0,
            "the melody's notes steer the ranking");

    require(music::suggestReplacements(c, song, 99, 0, 8).empty(), "an unknown chord has no replacements");
}

void patternTests() {
    const ProjectMusicalScale c{true, 0, ScaleType::major};
    PianoRollPattern empty;
    music::PatternContext context;
    context.scale = c;
    context.loopSteps = 64;
    context.chordsOverClip = true;
    auto found = music::suggestPatterns(context, empty);
    require(!found.empty() && found.front().kind == music::PatternKind::chords, "an empty clip under chords starts with the chords");
    bool bass = false;
    for (const auto& s : found) { require(!s.title.empty() && !s.reason.empty(), "pattern suggestions are explained"); bass |= s.kind == music::PatternKind::bassLine; }
    require(bass, "and offers a bass line");

    context.chordsOverClip = false;
    found = music::suggestPatterns(context, empty);
    for (const auto& s : found) require(s.kind != music::PatternKind::bassLine && s.kind != music::PatternKind::chords, "no chord tools without chords");
    require(!found.empty() && found.front().kind == music::PatternKind::progression, "with a key but no chords, a progression comes first");

    PianoRollPattern low;
    low.add(36, 0.0, 2.0, 0.8f);
    low.add(43, 4.0, 2.0, 0.8f);
    context.chordsOverClip = true;
    found = music::suggestPatterns(context, low);
    for (const auto& s : found) require(s.kind != music::PatternKind::bassLine, "a clip that already is a bass part is not offered another");

    context.scale = {};
    context.chordsOverClip = false;
    found = music::suggestPatterns(context, empty);
    require(!found.empty(), "something is always offered");
    for (const auto& s : found) require(s.kind == music::PatternKind::euclidean, "without key or chords only rhythms fit");
}
} // namespace

int main() {
    nextChordTests();
    replacementTests();
    patternTests();
    std::cout << "ChordSuggestTests passed\n";
    return 0;
}
