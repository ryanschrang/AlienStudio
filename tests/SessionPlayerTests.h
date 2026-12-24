#pragma once
#include "SessionPlayer.h"
#include <array>
#include <map>
#include <set>
#include <vector>

// PLAYER-01: what the Session Players play. SessionPlayersPanelTests.h puts it in a project.
namespace sessionplayertests {
using namespace alien;
namespace sp = alien::session_player;
constexpr std::int64_t bar = timeline::ticksPerBar, beat = timeline::ticksPerBeat;

static timeline::SongChord chord(std::uint32_t id, std::int64_t start, std::int64_t end, int root, ChordType quality) { return {id, start, end, root, quality}; }
static timeline::Timeline song() {   // 32 bars: C, Am, F, G for two bars each, and again from bar 17
    timeline::Timeline t;
    t.lengthBars = 32;
    const std::array<std::pair<int, ChordType>, 4> loop{{{0, ChordType::major}, {9, ChordType::minor7}, {5, ChordType::major7}, {7, ChordType::dominant7}}};
    std::uint32_t id = 1;
    for (const int from : {0, 16})
        for (int i = 0; i < 4; ++i, ++id)
            t.chords.push_back(chord(id, (from + 2 * i) * bar, (from + 2 * i + 2) * bar, loop[static_cast<std::size_t>(i)].first, loop[static_cast<std::size_t>(i)].second));
    return t;
}
static std::vector<sp::Settings> everySetting() {
    std::vector<sp::Settings> all;
    for (int p = 0; p < 3; ++p)
        for (int s = 0; s < 6; ++s)
            for (const int busy : {0, 50, 100})
                for (const int swing : {0, 100}) {
                    sp::Settings x;
                    x.player = static_cast<sp::Player>(p); x.style = static_cast<sp::Style>(s); x.busyness = busy; x.swing = swing;
                    all.push_back(x);
                }
    return all;
}
static bool inChord(const timeline::SongChord& c, int pitch) {
    ChordStampSettings stamp;
    stamp.root = 60 + c.root; stamp.type = c.quality;
    const auto tones = chordPitches(stamp);
    for (std::size_t i = 0; i < tones.count; ++i) if (tones.values[i] % 12 == pitch % 12) return true;
    return false;
}

static void rules() {
    // In every meter, and over a range that starts and ends inside a bar.
    const std::array<std::pair<int, int>, 8> meters{{{4, 4}, {3, 4}, {6, 8}, {7, 8}, {5, 4}, {2, 2}, {1, 16}, {32, 2}}};
    for (const auto& [numerator, denominator] : meters) {
        auto t = song();
        if (numerator != 4 || denominator != 4) t.meterChanges.push_back({0, numerator, denominator});
        const auto length = t.length();
        for (const auto& s : everySetting())
            for (const auto& [from, to] : std::array<std::pair<std::int64_t, std::int64_t>, 2>{{{0, std::min(length, 24 * bar)}, {std::min(length / 3, bar + 730), std::min(length, 9 * bar + 1111)}}}) {
                const auto notes = sp::perform(t, from, to, s);
                require(notes == sp::perform(t, from, to, s), "the same settings play the same notes");
                std::map<int, std::int64_t> endOf;
                for (const auto& n : notes) {
                    require(n.start >= from && n.length > 0 && n.start + n.length <= to, "every note is inside the range");
                    require(n.pitch >= 24 && n.pitch <= 100 && n.velocity > 0.0f && n.velocity <= 1.0f, "every note can be played");
                    const auto in = t.meterMap().barAt(static_cast<double>(n.start));
                    require(n.start + n.length <= in.start + in.meter.barTicks(), "no note crosses a bar line");
                    const auto last = endOf.find(n.pitch);
                    require(last == endOf.end() || last->second <= n.start, "a key is let go before it is struck again");
                    endOf[n.pitch] = n.start + n.length;
                    if (s.player == sp::Player::drums) continue;
                    const auto* c = t.chordAt(n.start);
                    require(c != nullptr && n.start + n.length <= c->end, "bass and keys rest where there is no chord, and change with it");
                    if (s.player == sp::Player::keys) require(inChord(*c, n.pitch), "keys play the chord's notes");
                }
                if (s.player == sp::Player::drums && to - from >= bar) require(!notes.empty(), "drums need no chords");
            }
    }
}

static void following() {
    const auto t = song();
    for (auto s : everySetting()) {
        const auto notes = sp::perform(t, 0, 24 * bar, s);
        if (s.player != sp::Player::drums)
            // Every chord change is heard: at once, or on the first offbeat in house.
            for (const auto& c : t.chords) {
                const auto by = c.start + (s.style == sp::Style::house ? beat : 0);
                require(std::any_of(notes.begin(), notes.end(), [&](const sp::Note& n) {
                    return n.start >= c.start && n.start <= by && (s.player == sp::Player::keys ? inChord(c, n.pitch) : n.pitch % 12 == c.root); }), "each chord is played when it starts");
            }
        // Other takes differ (house at its simplest is one fixed pattern, but its loudness still moves).
        auto other = s;
        other.take = 2;
        require(sp::perform(t, 0, 24 * bar, other) != notes, "another take is another performance");
        // More busyness keeps what was there. Fills are left out: they stand in for the ordinary beat.
        if (s.busyness == 0) {
            s.fillEvery = 0;
            std::set<std::int64_t> before;
            for (const int busy : {0, 30, 60, 100}) {
                s.busyness = busy;
                std::set<std::int64_t> starts;
                for (const auto& n : sp::perform(t, 0, 24 * bar, s)) starts.insert(n.start);
                require(std::includes(starts.begin(), starts.end(), before.begin(), before.end()), "a busier player only adds onsets");
                if (busy == 100) require(starts.size() > before.size() || s.style == sp::Style::house || before.size() > 90, "...and does add some");
                before = std::move(starts);
            }
        }
    }
    // A chord that starts off the beat is still caught.
    auto odd = song();
    odd.chords = {chord(1, 0, 1700, 0, ChordType::major), chord(2, 1700, bar, 7, ChordType::major)};
    for (const auto player : {sp::Player::bass, sp::Player::keys}) {
        sp::Settings s;
        s.player = player; s.busyness = 0;
        const auto notes = sp::perform(odd, 0, bar, s);
        require(std::any_of(notes.begin(), notes.end(), [](const sp::Note& n) { return n.start == 1700; }), "a chord off the beat is played where it starts");
    }
    // The hand stays near: each voice of the next chord is close to one of the last.
    sp::Settings keys;
    keys.player = sp::Player::keys; keys.style = sp::Style::ballad; keys.busyness = 0;
    std::vector<int> last;
    for (int b = 0; b < 8; b += 2) {
        std::vector<int> now;
        for (const auto& n : sp::perform(t, 0, 8 * bar, keys)) if (n.start == b * bar) now.push_back(n.pitch);
        require(now.size() >= 3 && now.front() >= 48 && now.back() <= 84, "chords sit in the middle of the keyboard");
        for (const int p : last.empty() ? std::vector<int>{} : now) {
            int nearest = 99;
            for (const int q : last) nearest = std::min(nearest, std::abs(p - q));
            require(nearest <= 4, "voices move by small steps between chords");
        }
        last = now;
    }
    // A pop bassist steps into the next root from a half step away.
    sp::Settings bass;
    bass.player = sp::Player::bass; bass.busyness = 100;
    int steps = 0;
    for (const auto& n : sp::perform(t, 0, 8 * bar, bass))
        if (n.start == 2 * bar - beat / 2 || n.start == 4 * bar - beat / 2 || n.start == 6 * bar - beat / 2) {
            const int next = t.chordAt(n.start + beat / 2)->root;
            if ((n.pitch + 1) % 12 == next || (n.pitch + 11) % 12 == next) ++steps;
        }
    require(steps == 3, "the bass leads into a new chord");
}

static void feel() {
    auto t = song();
    t.sections.push_back({1, 5 * bar, 8 * bar, "Verse", 0});
    const auto at = [](const std::vector<sp::Note>& notes, std::int64_t tick, int pitch) {
        return std::any_of(notes.begin(), notes.end(), [&](const sp::Note& n) { return n.start == tick && n.pitch == pitch; }); };
    sp::Settings s;
    s.busyness = 0;
    auto notes = sp::perform(t, 0, 8 * bar, s);
    require(at(notes, 0, sp::kick) && at(notes, beat, sp::snare) && at(notes, 3 * beat, sp::snare) && !at(notes, 0, sp::snare), "pop has its backbeat on 2 and 4");
    const auto toms = [&](int b) { return std::any_of(notes.begin(), notes.end(), [&](const sp::Note& n) {
        return n.start >= b * bar + 3 * beat && n.start < (b + 1) * bar && (n.pitch == sp::tomLow || n.pitch == sp::tomMid || n.pitch == sp::tomHigh); }); };
    s.busyness = 100;
    notes = sp::perform(t, 0, 8 * bar, s);
    require(toms(3) && !toms(2) && at(notes, 4 * bar, sp::crash), "a fill in every fourth bar, and a crash after it");
    require(toms(4) && at(notes, 5 * bar, sp::crash), "a fill leads into a section");
    require(!at(notes, 0, sp::crash) && !at(notes, 2 * bar, sp::crash), "no crash without a reason");
    s.fillEvery = 0;
    for (const auto style : {sp::Style::rock, sp::Style::hipHop, sp::Style::house, sp::Style::jazz, sp::Style::ballad}) {
        auto other = s;
        other.style = style;
        require(at(sp::perform(t, 0, 8 * bar, other), 5 * bar, sp::crash), "every style marks a new section");
    }
    notes = sp::perform(t, 0, 8 * bar, s);
    require(!toms(3) && !toms(4) && at(notes, 5 * bar, sp::crash), "fills can be switched off; the section still starts with a crash");

    // Swing: the offbeat eighth of a full triplet swing lands two thirds of the way through the beat.
    sp::Settings bass;
    bass.player = sp::Player::bass; bass.style = sp::Style::rock; bass.busyness = 100;
    require(at(sp::perform(t, 0, bar, bass), beat / 2, 36), "straight eighths");
    bass.swing = 100;
    const auto swung = sp::perform(t, 0, bar, bass);
    require(at(swung, beat * 2 / 3, 36) && !at(swung, beat / 2, 36), "swung eighths");
    t.meterChanges.push_back({0, 6, 8});
    require(at(sp::perform(t, 0, bar, bass), beat / 2, 36), "6/8 does not swing");

    const auto level = [&](int loudness) {
        s.loudness = loudness;
        double sum = 0;
        const auto played = sp::perform(t, 0, 4 * bar, s);
        for (const auto& n : played) sum += n.velocity;
        return sum / static_cast<double>(played.size());
    };
    require(level(100) > level(50) && level(50) > level(0) && level(0) > 0.05, "loudness sets the velocities");

    s.busyness = 101;
    require(sp::perform(t, 0, bar, s).empty(), "settings out of range play nothing");
    require(sp::perform(t, 4 * bar, 4 * bar, {}).empty() && sp::perform(t, 900 * bar, 901 * bar, {}).empty(), "an empty range plays nothing");
}

static void clips() {
    auto t = song();
    t.lengthBars = 40;
    sp::Settings s;
    s.busyness = 100;
    const auto notes = sp::perform(t, bar / 2, 40 * bar, s);
    const auto parts = sp::pieces(t, bar / 2, 40 * bar, notes);
    require(parts.size() == 3 && parts[0].start == bar / 2 && parts[1].start == 16 * bar && parts[2].start == 32 * bar, "a long part is cut at bar lines");
    std::size_t total = 0;
    for (const auto& p : parts) {
        require(p.pattern.valid() && p.length <= PianoRollPattern::maxLoopSteps * PianoRollPattern::ticksPerStep, "each piece is a valid clip");
        total += p.pattern.notes.size();
    }
    require(total == notes.size(), "no note is lost between the pieces");
    t.meterChanges.push_back({0, 32, 2});   // one bar fills a clip
    require(sp::pieces(t, 0, 3 * t.meterMap().tickOfBar(1), sp::perform(t, 0, 3 * t.meterMap().tickOfBar(1), s)).size() == 3, "the longest bar fits a clip");
}

// A player following another track strikes where that track strikes.
static void followsRhythm() {
    const auto t = song();
    const std::vector<std::int64_t> rhythm{0, beat * 3 / 2, 2 * bar + beat};
    const auto starts = [](const std::vector<sp::Note>& notes) { std::set<std::int64_t> out; for (const auto& n : notes) out.insert(n.start); return out; };
    for (const auto player : {sp::Player::bass, sp::Player::keys}) {
        sp::Settings s;
        s.player = player; s.busyness = 100;
        require(starts(sp::perform(t, 0, 4 * bar, s, &rhythm)) == std::set<std::int64_t>{0, beat * 3 / 2, 2 * bar, 2 * bar + beat},
                "bass and keys strike with the followed track and at each new chord");
    }
    sp::Settings drums;
    drums.busyness = 100; drums.fillEvery = 0;
    std::set<std::int64_t> kicks;
    const auto played = sp::perform(t, 0, 4 * bar, drums, &rhythm);
    for (const auto& n : played) if (n.pitch == sp::kick) kicks.insert(n.start);
    require(kicks == std::set<std::int64_t>(rhythm.begin(), rhythm.end()), "the kick follows the track");
    require(std::any_of(played.begin(), played.end(), [](const sp::Note& n) { return n.start == beat && n.pitch == sp::snare; }), "the backbeat stays");
    const std::vector<std::int64_t> none;
    sp::Settings bass;
    bass.player = sp::Player::bass;
    require(sp::perform(t, 0, 4 * bar, bass, &none).empty(), "nothing to follow plays nothing");
}

static void playing() { rules(); following(); feel(); clips(); followsRhythm(); }
} // namespace sessionplayertests
