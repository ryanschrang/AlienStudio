// INTEL-01: the chord assistant's offline ideas, the voicing it plays them in and the preview player.
#include "ChordAudition.h"
#include "ChordIdeas.h"
#include "VoiceLeading.h"
#include <cstdlib>
#include <iostream>
#include <map>
#include <set>

using namespace alien;
using music::IdeaKind;

namespace {
void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAILED: " << what << '\n'; std::exit(1); }
}
constexpr IdeaKind kinds[]{IdeaKind::safe, IdeaKind::colour, IdeaKind::bold};
const ProjectMusicalScale cMajor{true, 0, ScaleType::major}, aMinor{true, 9, ScaleType::naturalMinor};

music::IdeaRequest ask(const ProjectMusicalScale& scale, int bars = 8, std::uint32_t take = 1) {
    music::IdeaRequest r;
    r.song.scale = scale;
    r.bars = bars;
    r.take = take;
    return r;
}
std::uint16_t notes(std::initializer_list<int> classes) {
    std::uint16_t mask = 0;
    for (const int c : classes) mask |= static_cast<std::uint16_t>(1u << c);
    return mask;
}
bool same(const std::vector<music::IdeaChord>& a, const std::vector<music::IdeaChord>& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) { return x.root == y.root && x.quality == y.quality; });
}
bool outside(const music::IdeaChord& c, const music::SuggestKey& key) { return (music::chordClasses(c.root, c.quality) & ~key.classes()) != 0; }
bool triad(ChordType q) { return q == ChordType::major || q == ChordType::minor || q == ChordType::diminished || q == ChordType::augmented; }

void rowTests() {
    for (const auto& scale : {cMajor, aMinor, ProjectMusicalScale{}, ProjectMusicalScale{true, 4, ScaleType::blues}, ProjectMusicalScale{true, 2, ScaleType::dorian}})
        for (const int bars : {4, 8, 16})
            for (std::uint32_t take = 1; take <= 12; ++take)
                for (const auto kind : kinds) {
                    const auto request = ask(scale, bars, take);
                    const auto row = music::chordIdea(request, kind);
                    require(static_cast<int>(row.size()) == bars, "one chord for each bar asked for, with or without a key");
                    std::set<std::pair<int, int>> different;
                    for (std::size_t i = 0; i < row.size(); ++i) {
                        require(row[i].bar == static_cast<int>(i) + 1 && row[i].bars == 1, "in order");
                        require(timeline::validChordRoot(row[i].root) && timeline::validChordQuality(row[i].quality), "chords the app knows");
                        require(!row[i].reason.empty(), "each says why");
                        different.insert({row[i].root, static_cast<int>(row[i].quality)});
                    }
                    require(different.size() >= 3, "a row uses at least three chords");
                    require(same(row, music::chordIdea(request, kind)), "the same question has the same answer");
                    const auto key = music::ideaKey(request.song);
                    if (kind == IdeaKind::safe) for (const auto& c : row) require(triad(c.quality), "Safe keeps to plain chords");
                    if (kind == IdeaKind::safe && !key.minor) for (const auto& c : row) require(!outside(c, key), "and to the key");
                    if (kind == IdeaKind::colour) require(std::any_of(row.begin(), row.end(), [](const auto& c) { return !triad(c.quality); }), "Colour has a richer chord");
                    if (kind == IdeaKind::bold) require(std::any_of(row.begin(), row.end(), [&](const auto& c) { return outside(c, key); }), "Bold leaves the key");
                }
}

void takeTests() {
    for (const auto kind : kinds) {
        std::set<std::vector<int>> rows;
        for (std::uint32_t take = 1; take <= 10; ++take) {
            std::vector<int> flat;
            for (const auto& c : music::chordIdea(ask(cMajor, 8, take), kind)) flat.push_back(c.root * 100 + static_cast<int>(c.quality));
            rows.insert(flat);
        }
        require(rows.size() >= 5, "More ideas gives other rows");
    }
}

void lockTests() {
    for (const auto kind : kinds)
        for (std::uint32_t take = 2; take <= 12; ++take) {
            auto row = music::chordIdea(ask(cMajor), kind);
            row[1].locked = row[5].locked = true;
            row[5].root = 6; row[5].quality = ChordType::minorMajor7;   // a chord no row would offer, such as one from the online AI
            const auto next = music::chordIdea(ask(cMajor, 8, take), kind, row);
            require(next.size() == 8 && next[1].root == row[1].root && next[1].quality == row[1].quality && next[1].locked, "a kept chord stays");
            require(next[5].root == 6 && next[5].quality == ChordType::minorMajor7 && next[5].locked, "even an unusual one");
            require(!next[0].locked && !next[7].locked, "the others are free");
            require(music::chordIdea(ask(cMajor, 4, take), kind, row).size() == 4, "a kept chord past a shorter row is dropped");
        }
}

void melodyTests() {
    // One triad's notes a bar: F, A minor, D minor, G.
    const std::vector<std::uint16_t> melody{notes({5, 9, 0}), notes({9, 0, 4}), notes({2, 5, 9}), notes({7, 11, 2})};
    const int roots[]{5, 9, 2, 7};
    for (std::uint32_t take = 1; take <= 12; ++take) {
        auto request = ask(cMajor, 4, take);
        request.song.melody = melody;
        const auto row = music::chordIdea(request, IdeaKind::safe);
        for (int i = 0; i < 4; ++i) require(row[static_cast<std::size_t>(i)].root == roots[i], "Safe follows a clear melody");
        require(row[0].reason.find("3 of the 3 melody notes") != std::string::npos, "and says so");
    }
    // No scale and no chords: the key comes from the melody.
    music::IdeaContext bare;
    bare.melody = {notes({2, 6, 9}), notes({7, 11, 2}), notes({9, 1, 4}), notes({2, 6, 9})};
    require(music::ideaKey(bare).tonic == 2 && !music::ideaKey(bare).minor, "D major is read from the melody");
    require(music::ideaKeyText(bare) == "D major (read from your melody)", "and named so");
    require(music::ideaKeyText({}) == "C major (no key set)", "nothing to read");
    music::IdeaContext set; set.scale = aMinor;
    require(music::ideaKeyText(set) == "A minor", "the project's own key needs no note");
}

void partTests() {
    int homeStarts = 0, verseHomeEnds = 0;
    for (std::uint32_t take = 1; take <= 20; ++take) {
        auto chorus = ask(cMajor, 8, take); chorus.part = music::IdeaPart::chorus;
        homeStarts += music::chordIdea(chorus, IdeaKind::safe).front().root == 0;
        auto verse = ask(cMajor, 8, take); verse.part = music::IdeaPart::verse;
        verseHomeEnds += music::chordIdea(verse, IdeaKind::safe).back().root == 0;
    }
    require(homeStarts >= 16, "a chorus mostly starts at home");
    require(verseHomeEnds <= 2, "a verse mostly ends leading onward");
    const auto minors = [](music::IdeaMood mood) {
        int n = 0;
        for (std::uint32_t take = 1; take <= 20; ++take) {
            auto r = ask(cMajor, 8, take); r.mood = mood;
            for (const auto& c : music::chordIdea(r, IdeaKind::safe)) n += c.quality == ChordType::minor;
        }
        return n;
    };
    require(minors(music::IdeaMood::sad) > minors(music::IdeaMood::happy) + 10, "Sad leans on minor chords more than Happy");
}

void pullTests() {
    // A borrowed dominant seventh is only offered where it goes where it pulls.
    for (std::uint32_t take = 1; take <= 40; ++take) {
        const auto row = music::chordIdea(ask(cMajor, 8, take), IdeaKind::bold);
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (row[i].quality != ChordType::dominant7 || !outside(row[i], music::ideaKey(ask(cMajor).song))) continue;
            require(i + 1 < row.size(), "not left hanging at the end");
            const int fall = (row[i].root - row[i + 1].root + 12) % 12;
            require(fall == 7 || fall == 1, "falls a fifth or a half step");
        }
    }
}

void swapTests() {
    auto request = ask(cMajor, 4);
    request.song.melody = {0, notes({5, 9, 0}), 0, 0};
    const auto row = music::chordIdea(request, IdeaKind::safe);
    const auto swaps = music::ideaSwaps(request, row, 1, 8);
    require(swaps.size() == 8, "several swaps");
    std::set<std::pair<int, int>> seen;
    for (const auto& s : swaps) {
        require(!(s.root == row[1].root && s.quality == row[1].quality), "none is the chord already there");
        require(!s.reason.empty() && seen.insert({s.root, static_cast<int>(s.quality)}).second, "each once, with a reason");
    }
    require((music::chordClasses(swaps.front().root, swaps.front().quality) & request.song.melody[1]) != 0, "the first fits the melody");
    require(music::ideaSwaps(request, row, 9, 8).empty(), "no such chord");
    require(music::chordSymbol(9, ChordType::minor) == "Am" && music::chordSymbol(5, ChordType::major7) == "Fmaj7" && music::chordSymbol(0, ChordType::major) == "C", "short names");
}

void voicingTests() {
    ChordPitches before;
    int previous = 0;
    for (const int root : {0, 5, 7, 9, 2, 7, 0}) {
        const auto now = nearestVoicing(root, root == 9 || root == 2 ? ChordType::minor : ChordType::major, before);
        require(now.count == 3 && now.values[0] >= 48 && now.values[2] <= 84, "in the middle of the keyboard");
        if (before.count > 0) require(std::abs(now.values[2] - previous) <= 7, "the top note moves by small steps");
        previous = now.values[2];
        before = now;
    }
}

void auditionTests() {
    std::map<std::pair<int, int>, int> held;
    int ons = 0;
    const auto send = [&](int track, int note, float velocity) {
        auto& n = held[{track, note}];
        if (velocity > 0) { ++n; ++ons; } else --n;
        require(n == 0 || n == 1, "a note is never doubled or released twice");
    };
    const auto sounding = [&] { int n = 0; for (const auto& [key, count] : held) n += count; return n; };
    const ChordAudition::Step c{nearestVoicing(0, ChordType::major, {}), 500.0}, g{nearestVoicing(7, ChordType::dominant7, {}), 500.0};
    ChordAudition player;
    player.start(2, {c, g}, 0.0, send);
    require(player.step() == 0 && sounding() == 3, "the first chord sounds at once");
    player.advance(499.0, send); require(player.step() == 0, "for its length");
    player.advance(510.0, send); require(player.step() == 1 && sounding() == 4, "then the next");
    player.advance(999.0, send); require(player.step() == 1, "timed from when it was due");
    player.advance(1000.0, send); require(player.step() == -1 && sounding() == 0, "and silence at the end");
    player.start(2, {c, g}, 0.0, send);
    player.start(5, {g}, 100.0, send);
    require(sounding() == 4 && held[{2, c.notes.values[0]}] == 0, "a new preview releases the old one, on its own track");
    player.stop(send); require(sounding() == 0 && player.step() == -1, "stop releases everything");
    const int before = ons;
    player.start(-1, {c}, 0.0, send); player.start(1, {}, 0.0, send);
    require(ons == before && player.step() == -1, "nowhere or nothing to play");
}
} // namespace

// REQ-34: a style and the new moods lean the chords their way.
void styleTests() {
    int jazzSevenths = 0, popSevenths = 0, darkMinor = 0, upliftingMinor = 0;
    for (std::uint32_t take = 1; take <= 6; ++take) {
        auto r = ask({true, 0, ScaleType::major}, 8, take);
        r.style = music::IdeaStyle::jazz;
        for (const auto& c : music::chordIdea(r, music::IdeaKind::colour)) jazzSevenths += c.quality == ChordType::major7 || c.quality == ChordType::minor7 || c.quality == ChordType::dominant7;
        r.style = music::IdeaStyle::pop;
        for (const auto& c : music::chordIdea(r, music::IdeaKind::colour)) popSevenths += c.quality == ChordType::major7 || c.quality == ChordType::minor7 || c.quality == ChordType::dominant7;
        r.style = music::IdeaStyle::any;
        r.mood = music::IdeaMood::dark;
        for (const auto& c : music::chordIdea(r, music::IdeaKind::safe)) darkMinor += c.quality == ChordType::minor;
        r.mood = music::IdeaMood::uplifting;
        for (const auto& c : music::chordIdea(r, music::IdeaKind::safe)) upliftingMinor += c.quality == ChordType::minor;
    }
    if (!(jazzSevenths > popSevenths) || !(darkMinor > upliftingMinor)) { std::cerr << "style and mood lean\n"; std::exit(1); }
}

// REQ-43: the new chord types, how voicings spread a chord and what a slash bass adds.
void richChordTests() {
    const auto notes = [](ChordType type, ChordShape shape = {}) {
        const auto p = shapedChord(60, type, shape);
        return std::vector<int>(p.values.begin(), p.values.begin() + static_cast<std::ptrdiff_t>(p.count));
    };
    using V = std::vector<int>;
    require(notes(ChordType::major9) == V{60, 64, 67, 71, 74}, "major ninth");
    require(notes(ChordType::dominant13) == V{60, 64, 67, 70, 74, 81}, "thirteenth leaves out the eleventh");
    require(notes(ChordType::dominant11) == V{60, 67, 70, 74, 77}, "eleventh leaves out the third");
    require(notes(ChordType::dominant7sharp9) == V{60, 64, 67, 70, 75}, "sharp nine");
    require(notes(ChordType::major7, {1}) == V{64, 67, 71, 72}, "first inversion");
    require(notes(ChordType::major7, {0, ChordVoicing::drop2}) == V{55, 60, 64, 71}, "drop 2");
    require(notes(ChordType::major7, {0, ChordVoicing::drop3}) == V{52, 60, 67, 71}, "drop 3");
    require(notes(ChordType::major, {0, ChordVoicing::open}) == V{60, 67, 76}, "open voicing");
    require(notes(ChordType::major, {0, ChordVoicing::close, 4}) == V{52, 60, 64, 67}, "slash bass goes underneath");
    require(notes(ChordType::major, {0, ChordVoicing::close, 0}) == V{60, 64, 67}, "a bass that is already lowest adds nothing");
    require(notes(ChordType::major, {5}) == notes(ChordType::major, {2}), "an inversion past the chord's notes is its last");
    for (int q = 0; q < timeline::chordQualityCount; ++q) {
        const auto type = static_cast<ChordType>(q);
        require(chordIntervals(type).count >= 3, "every quality has notes");
        require(!music::chordSymbol(0, type).empty() && std::string(timeline::chordQualityName(type)) != "?", "every quality has a name");
        for (int v = 0; v < chordVoicingCount; ++v)
            require(shapedChord(60, type, {1, static_cast<ChordVoicing>(v), 7}).count > 0, "every quality voices around middle C");
    }
}

// REQ-43: passing chords and a key change in the assistant's rows.
void variationTests() {
    for (const auto kind : kinds) {
        auto request = ask(cMajor, 8, 2);
        const auto plain = music::chordIdea(request, kind);
        request.passing = true;
        const auto passing = music::chordIdea(request, kind);
        require(plain.size() == passing.size(), "passing chords add no bars");
        int added = 0;
        for (std::size_t i = 0; i < plain.size(); ++i) {
            require(plain[i].root == passing[i].root && plain[i].quality == passing[i].quality && plain[i].passRoot < 0, "the main chords stay");
            added += passing[i].passRoot >= 0;
        }
        require(added > 0 && passing.back().passRoot < 0, "a passing chord leads into the next, never past the end");

        request.passing = false;
        request.lift = music::IdeaLift::wholeStep;
        const auto lifted = music::chordIdea(request, kind);
        for (std::size_t i = 0; i < plain.size(); ++i)
            require(lifted[i].root == (i < 4 ? plain[i].root : (plain[i].root + 2) % 12), "the second half moves up a whole step");
        require(lifted[3].passRoot == 9 && lifted[3].passQuality == ChordType::dominant7, "the new key's dominant prepares the change");
    }
}

int main() {
    richChordTests();
    variationTests();
    rowTests();
    takeTests();
    lockTests();
    melodyTests();
    partTests();
    pullTests();
    swapTests();
    voicingTests();
    auditionTests();
    styleTests();
    for (const auto& scale : {cMajor, aMinor}) for (std::uint32_t take = 1; take <= 3; ++take) for (const auto kind : kinds) {   // for a person to read
        std::cout << music::ideaKindName(kind) << ":";
        for (const auto& c : music::chordIdea(ask(scale, 8, take), kind)) std::cout << ' ' << music::chordSymbol(c.root, c.quality);
        std::cout << '\n';
    }
    std::cout << "ChordIdeasTests passed\n";
    return 0;
}
