#pragma once
// PLAYER-01: Session Players. A drummer, a bassist and a keyboard player who follow the Song: its bars and meter, its
// sections and its chord track. Pure note generation, no audio and no project edits, on the message thread. The same
// settings and take number always give the same notes; another take number gives another performance.
#include "PianoRollSequence.h"
#include "Timeline.h"
#include "TrackRegistry.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <vector>

namespace alien::session_player {

enum class Player { drums, bass, keys };
enum class Style { pop, rock, hipHop, house, jazz, ballad };
inline constexpr std::array<const char*, 3> playerNames{"Drums", "Bass", "Keys"};
inline constexpr std::array<const char*, 6> styleNames{"Pop", "Rock", "Hip-hop", "House", "Jazz", "Ballad"};

struct Settings {
    Player player{Player::drums};
    Style style{Style::pop};
    int busyness{50};    // 0 to 100: more of the optional notes. A higher value only ever adds onsets to a take.
    int loudness{70};    // 0 to 100
    int swing{0};        // 0 straight, 100 a full triplet
    int fillEvery{4};    // drums: a fill in the last bar of every this many bars, 0 for none
    std::uint32_t take{1};
    bool operator==(const Settings&) const = default;
    bool valid() const noexcept {
        const auto percent = [](int v) { return v >= 0 && v <= 100; };
        return static_cast<int>(player) >= 0 && static_cast<std::size_t>(player) < playerNames.size() && static_cast<int>(style) >= 0
            && static_cast<std::size_t>(style) < styleNames.size() && percent(busyness) && percent(loudness) && percent(swing)
            && fillEvery >= 0 && fillEvery <= 64;
    }
};
// A bass or keys part kept in the project, so that a chord change rewrites it (format 160). `clips` are the library
// clips it was written as: unlike region ids, they are saved with the project.
struct Part {
    Settings settings;
    std::optional<TrackId> follow;
    std::int64_t from{}, to{};
    std::vector<std::uint64_t> clips;
    bool operator==(const Part&) const = default;
};
inline constexpr std::size_t maxKeptParts = 64;

// The swing a style is usually played with.
inline constexpr int usualSwing(Style style) noexcept { return style == Style::jazz ? 100 : style == Style::hipHop ? 40 : 0; }

struct Note {
    std::int64_t start{}, length{};   // Song ticks
    int pitch{};
    float velocity{};
    bool operator==(const Note&) const = default;
};

// General MIDI drum notes, which are also pads 1 to 16 of a drum kit track (pad = note - 36).
inline constexpr int kick = 36, rim = 37, snare = 38, clap = 39, closedHat = 42, tomLow = 45, openHat = 46, tomMid = 47,
                     tomHigh = 48, crash = 49, ride = 51;

namespace detail {
inline constexpr std::int64_t sixteenth = timeline::ticksPerBeat / 4, eighth = timeline::ticksPerBeat / 2, quarter = timeline::ticksPerBeat;

// A repeatable number from 0 up to 1 for one decision (splitmix64's finaliser over the mixed-in keys).
inline double chance(std::uint32_t take, std::int64_t bar, std::int64_t position, int what) noexcept {
    auto x = static_cast<std::uint64_t>(take) * 0x9E3779B97F4A7C15ull ^ static_cast<std::uint64_t>(bar + 1) * 0xBF58476D1CE4E5B9ull
        ^ static_cast<std::uint64_t>(position + 1) * 0x94D049BB133111EBull ^ static_cast<std::uint64_t>(what + 1) * 0xD6E8FEB86659FD93ull;
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 27; x *= 0x94D049BB133111EBull; x ^= x >> 31;
    return static_cast<double>(x >> 11) * 0x1.0p-53;
}

struct Bar {
    std::int64_t index{}, start{}, length{}, pulse{};
    bool compound{};   // 6/8, 9/8, 12/8: the pulse is a dotted quarter
    int pulses() const noexcept { return static_cast<int>((length + pulse - 1) / pulse); }
    std::int64_t end() const noexcept { return start + length; }
};
inline Bar barOf(const timeline::MeterMap::Bar& b) noexcept {
    const bool compound = b.meter.denominator == 8 && b.meter.numerator >= 6 && b.meter.numerator % 3 == 0;
    return {b.index, b.start, b.meter.barTicks(), compound ? quarter + eighth : quarter, compound};
}
// The bars that touch a range.
inline std::vector<Bar> barsIn(const timeline::Timeline& song, std::int64_t from, std::int64_t to) {
    std::vector<Bar> bars;
    const auto map = song.meterMap();
    for (auto at = from; at < to;) {
        bars.push_back(barOf(map.barAt(static_cast<double>(at))));
        at = bars.back().end();
    }
    return bars;
}

// Swing delays the second half of each pair: of eighths, or of sixteenths where the style's groove is in sixteenths.
inline std::int64_t swung(const Bar& bar, std::int64_t offset, const Settings& s) noexcept {
    if (bar.compound || s.swing <= 0) return offset;
    const auto half = s.style == Style::hipHop || s.style == Style::house ? sixteenth : eighth;
    const auto delay = half * s.swing / 300;
    const auto within = offset % (2 * half), base = offset - within;
    const auto warped = within <= half ? within * (half + delay) / half : half + delay + (within - half) * (half - delay) / half;
    return base + warped;
}

// Collects one bar's hits and applies what every player shares: the busyness threshold, swing, loudness and the range.
struct Writer {
    const Settings& s;
    std::int64_t from{}, to{};
    std::vector<Note>& out;

    // `need` 0 always plays; otherwise the hit plays once busyness passes it, a little earlier or later in each take.
    bool plays(const Bar& bar, std::int64_t offset, int what, double need) const noexcept {
        if (need <= 0.0) return true;
        const auto threshold = std::clamp(need + (chance(s.take, bar.index, offset, what) - 0.5) * 0.5, 0.02, 0.99);
        return s.busyness / 100.0 >= threshold;
    }
    float loud(const Bar& bar, std::int64_t offset, int what, double accent) const noexcept {
        const auto human = (chance(s.take, bar.index, offset, what + 1000) - 0.5) * 0.12;
        return static_cast<float>(std::clamp((0.3 + 0.7 * s.loudness / 100.0) * (accent + human), 0.05, 1.0));
    }
    // `until`: the Song tick the note must have stopped by, the end of its chord.
    void put(const Bar& bar, std::int64_t offset, std::int64_t length, int pitch, double accent,
             std::int64_t until = std::numeric_limits<std::int64_t>::max()) {
        if (offset < 0 || offset >= bar.length || length <= 0 || pitch < 0 || pitch > 127) return;
        const auto start = std::max(from, bar.start + swung(bar, offset, s));
        const auto end = std::min({to, until, bar.end(), bar.start + (offset + length >= bar.length ? bar.length : swung(bar, offset + length, s))});
        if (bar.start + swung(bar, offset, s) < from || end <= start) return;
        out.push_back({start, end - start, pitch, loud(bar, offset, pitch, accent)});
    }
};

// `rhythm`: the followed track's note starts. The kick plays exactly those, in place of the style's own.
inline void drumBar(Writer& w, const Bar& bar, bool fill, bool accentStart, const std::vector<std::int64_t>* rhythm) {
    const auto& s = w.s;
    const int pulses = bar.pulses();
    const auto fillStart = fill ? bar.start + static_cast<std::int64_t>(pulses - 1) * bar.pulse - bar.start : bar.length;
    const auto hit = [&](std::int64_t offset, int pitch, double accent, double need) {
        if (rhythm != nullptr && pitch == kick) return;
        if (offset < fillStart && offset < bar.length && w.plays(bar, offset, pitch, need)) w.put(bar, offset, sixteenth, pitch, accent);
    };
    const bool soft = s.style == Style::ballad || s.style == Style::jazz;
    const int backbeat = s.style == Style::house ? clap : s.style == Style::ballad ? rim : snare;
    for (int p = 0; p < pulses; ++p) {
        const auto at = p * bar.pulse;
        const auto pulseEnd = std::min(bar.length, at + bar.pulse);
        // Beats 2 and 4; beats 2 and 3 of a bar of three.
        const bool back = pulses == 3 ? p > 0 : p % 2 == 1;
        if (s.style == Style::jazz) {
            hit(at, kick, 0.35, p == 0 ? 0.0 : 0.6);
            if (back) hit(at, closedHat, 0.6, 0.0);
            hit(at + eighth, snare, 0.35, 0.55);
            hit(at, accentStart && p == 0 ? crash : ride, back ? 0.8 : 0.65, 0.0);
            if (back) hit(at + (bar.compound ? 2 * eighth : eighth), ride, 0.55, 0.15);
            continue;
        }
        if (s.style == Style::house) hit(at, kick, 0.95, 0.0);
        else if (!back) hit(at, kick, 0.9, p == 0 || !soft ? 0.0 : 0.4);
        if (back) hit(at, backbeat, s.style == Style::rock ? 1.0 : soft ? 0.65 : 0.9, 0.0);
        // Extra kicks lead into and out of the backbeat.
        if (s.style != Style::house) {
            if (!back) hit(at + eighth, kick, 0.7, s.style == Style::hipHop ? 0.6 : soft ? 0.75 : 0.35);
            else hit(at + eighth, kick, 0.75, s.style == Style::hipHop ? 0.2 : soft ? 0.8 : 0.5);
            hit(at + 3 * sixteenth, kick, 0.6, s.style == Style::hipHop ? 0.4 : 0.85);
        }
        // Ghost notes.
        if (!soft && s.style != Style::house) hit(at + (back ? 3 : 1) * sixteenth, snare, 0.28, 0.7);
        // Time keeping.
        for (auto t = at; t < pulseEnd; t += eighth) {
            const bool onPulse = t == at;
            const bool open = !onPulse && ((s.style == Style::house && !bar.compound) || (s.style == Style::rock && back && t + eighth >= pulseEnd
                && chance(s.take, bar.index, t, 77) < 0.3));
            if (accentStart && t == 0) { hit(0, crash, 0.85, 0.0); continue; }
            if (open) hit(t, openHat, 0.6, s.style == Style::house ? 0.0 : 0.4);
            else hit(t, closedHat, onPulse ? 0.7 : 0.5, onPulse ? (s.style == Style::house ? 0.3 : 0.0) : s.style == Style::ballad ? 0.3 : 0.1);
            if (t + sixteenth < pulseEnd) hit(t + sixteenth, closedHat, 0.35, s.style == Style::hipHop ? 0.5 : 0.75);
        }
    }
    if (rhythm != nullptr)
        for (const auto tick : *rhythm)
            if (tick >= bar.start && tick < bar.end()) w.put(bar, tick - bar.start, sixteenth, kick, 0.9);
    if (!fill) return;
    // The fill: the last pulse goes round the snare and toms, with gaps that differ between takes.
    constexpr std::array<int, 6> around{snare, snare, tomHigh, tomMid, tomLow, tomLow};
    int step = 0;
    const int steps = static_cast<int>((bar.length - fillStart) / sixteenth);
    for (auto t = fillStart; t < bar.length; t += sixteenth, ++step) {
        const bool rest = step > 0 && chance(s.take, bar.index, t, 88) > 0.55 + s.busyness / 200.0;
        const auto place = static_cast<std::size_t>(std::min(5, step * 6 / std::max(1, steps)));
        if (!rest) w.put(bar, t, sixteenth, around[place], (soft ? 0.5 : 0.7) + 0.06 * step);
    }
    if (rhythm == nullptr) w.put(bar, fillStart, sixteenth, kick, soft ? 0.5 : 0.8);
}

// One moment a melodic player may play. A chord always starts with one, so no chord change goes unheard.
struct Onset {
    std::int64_t offset{};
    double need{};
    int kind{};          // bass: which note, keys: 0 the chord, 1 its top note
    std::int64_t hold{};   // the longest it lasts
};

// The onsets of a bar in time order, one per offset, with each chord's own start in place.
inline std::vector<Onset> chosen(const Writer& w, const Bar& bar, std::vector<Onset> all, const std::vector<timeline::SongChord>& chords,
                                 std::int64_t hold, bool following = false) {
    std::erase_if(all, [&](const Onset& o) { return o.offset >= bar.length || !w.plays(bar, o.offset, 200 + static_cast<int>(w.s.player), o.need); });
    for (const auto& c : chords) {
        const auto offset = std::max(c.start, w.from) - bar.start;
        if (offset < 0 || offset >= bar.length) continue;
        // House keys and bass answer the kick instead of doubling it: a chord on the pulse waits for the offbeat.
        const bool offbeat = !following && w.s.style == Style::house && !bar.compound && offset % bar.pulse == 0
            && std::any_of(all.begin(), all.end(), [&](const Onset& o) { return o.offset == offset + eighth && bar.start + o.offset < c.end; });
        if (offbeat) continue;
        const auto found = std::find_if(all.begin(), all.end(), [&](const Onset& o) { return o.offset == offset; });
        if (found != all.end()) found->kind = 0;
        else all.push_back({offset, 0.0, 0, hold});
    }
    std::sort(all.begin(), all.end(), [](const Onset& a, const Onset& b) { return a.offset < b.offset; });
    return all;
}
// The chord that sounds when a note is heard, which swing can move past a chord change.
inline const timeline::SongChord* chordAt(const std::vector<timeline::SongChord>& chords, std::int64_t tick) noexcept {
    for (const auto& c : chords) if (c.start <= tick && tick < c.end) return &c;
    return nullptr;
}
inline ChordPitches tones(const timeline::SongChord& chord, int root) noexcept {
    ChordStampSettings stamp;
    stamp.root = root;
    stamp.type = chord.quality;
    return chordPitches(stamp);
}
// The followed track's note starts inside a bar, as onsets that always play.
inline std::vector<Onset> followed(const Bar& bar, const std::vector<std::int64_t>& rhythm, std::int64_t hold) {
    std::vector<Onset> out;
    for (const auto tick : rhythm)
        if (tick >= bar.start && tick < bar.end()) out.push_back({tick - bar.start, 0.0, 0, hold});
    return out;
}

// The root in the bass's low octave, E1 (28) to D#2 (39).
inline constexpr int bassRoot(int root) noexcept { return root >= 4 ? 24 + root : 36 + root; }

enum BassNote { root, fifth, octave, tone, approach };
inline void bassBar(Writer& w, const Bar& bar, const std::vector<timeline::SongChord>& chords, const std::vector<std::int64_t>* rhythm) {
    const auto& s = w.s;
    std::vector<Onset> all;
    const auto whole = bar.length;
    for (int p = 0; rhythm == nullptr && p < bar.pulses(); ++p) {
        const auto at = p * bar.pulse;
        const bool back = p % 2 == 1;
        switch (s.style) {
        case Style::pop:
            all.push_back({at, back ? 0.45 : 0.0, root, whole});
            all.push_back({at + eighth, back ? 0.35 : 0.6, back ? root : fifth, whole});
            all.push_back({at + 3 * sixteenth, 0.85, octave, eighth});
            break;
        case Style::rock:
            all.push_back({at, 0.0, root, whole});
            all.push_back({at + eighth, 0.2, root, whole});
            if (bar.compound) all.push_back({at + 2 * eighth, 0.2, root, whole});
            break;
        case Style::hipHop:
            all.push_back({at, p == 0 ? 0.0 : back ? 0.8 : 0.5, root, whole});
            all.push_back({at + 3 * sixteenth, back ? 0.6 : 0.3, back ? octave : root, whole});
            all.push_back({at + eighth, back ? 0.35 : 0.9, back ? root : fifth, whole});
            break;
        case Style::house:
            all.push_back({at + eighth, 0.0, root, eighth});
            all.push_back({at + 3 * sixteenth, 0.55, octave, sixteenth});
            if (bar.compound) all.push_back({at + 2 * eighth, 0.0, root, eighth});
            break;
        case Style::jazz:
            all.push_back({at, 0.0, p == 0 ? root : p + 1 == bar.pulses() ? approach : tone, whole});
            all.push_back({at + eighth, 0.8, tone, eighth});
            break;
        case Style::ballad:
            all.push_back({at, p == 0 ? 0.0 : back ? 0.75 : 0.5, p == 0 ? root : fifth, whole});
            break;
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Onset& a, const Onset& b) { return a.offset < b.offset; });
    all.erase(std::unique(all.begin(), all.end(), [](const Onset& a, const Onset& b) { return a.offset == b.offset; }), all.end());
    // The last eighth of a bar often leads into the next one.
    if (rhythm == nullptr && s.style != Style::jazz && s.style != Style::house && whole >= quarter) {
        const auto last = std::find_if(all.begin(), all.end(), [&](const Onset& o) { return o.offset == whole - eighth; });
        if (last == all.end()) all.push_back({whole - eighth, 0.65, approach, eighth});
        else if (w.plays(bar, whole - eighth, 250, 0.5)) last->kind = approach;
    }
    if (rhythm != nullptr) all = followed(bar, *rhythm, whole);
    const auto onsets = chosen(w, bar, std::move(all), chords, whole, rhythm != nullptr);
    for (std::size_t i = 0; i < onsets.size(); ++i) {
        const auto& o = onsets[i];
        const auto* chord = chordAt(chords, bar.start + swung(bar, o.offset, s));
        if (chord == nullptr) continue;
        const auto next = i + 1 < onsets.size() ? onsets[i + 1].offset : bar.length;
        const auto end = std::min({next, o.offset + o.hold, chord->end - bar.start});
        const int low = bassRoot(chord->root);
        const auto available = tones(*chord, low);
        int pitch = low;
        if (o.kind == fifth && available.count > 2) pitch = available.values[2];
        else if (o.kind == octave) pitch = low + 12;
        else if (o.kind == tone && available.count > 0)
            pitch = available.values[1 + static_cast<std::size_t>(chance(s.take, bar.index, o.offset, 300) * static_cast<double>(available.count - 1))];
        else if (o.kind == approach) {
            // A half step below or above the root that the next bar starts on, or the fifth when the chord stays.
            const auto* following = chordAt(chords, bar.end());
            if (following != nullptr && following->root != chord->root)
                pitch = bassRoot(following->root) + (chance(s.take, bar.index, o.offset, 301) < 0.5 ? -1 : 1);
            else if (available.count > 2) pitch = available.values[2];
        }
        // A short gap before the next note, so repeated notes are heard as separate.
        const auto length = std::max<std::int64_t>(sixteenth / 2, (end - o.offset) - sixteenth / 4);
        w.put(bar, o.offset, std::min(length, end - o.offset), pitch, o.offset == 0 ? 0.9 : o.kind == approach ? 0.65 : 0.78, chord->end);
    }
}

// The voicing nearest to the one before it, so the hand moves as little as it can.
inline ChordPitches voicing(const timeline::SongChord& chord, const ChordPitches& before) noexcept {
    ChordPitches best;
    double bestCost = std::numeric_limits<double>::max();
    const auto count = tones(chord, 60).count;
    for (int octave = 48; octave <= 72; octave += 12)
        for (std::size_t inversion = 0; inversion < count; ++inversion) {
            ChordStampSettings stamp;
            stamp.root = octave + chord.root;
            stamp.type = chord.quality;
            stamp.inversion = static_cast<int>(inversion);
            const auto candidate = chordPitches(stamp);
            if (candidate.count == 0) continue;
            double middle = 0.0, cost = 0.0;
            for (std::size_t i = 0; i < candidate.count; ++i) middle += candidate.values[i];
            middle /= static_cast<double>(candidate.count);
            for (std::size_t i = 0; before.count > 0 && i < candidate.count; ++i) {
                int nearest = 127;
                for (std::size_t j = 0; j < before.count; ++j) nearest = std::min(nearest, std::abs(candidate.values[i] - before.values[j]));
                cost += nearest;
            }
            // Around E4: a pull that keeps a long progression from drifting up or down the keyboard.
            cost += std::abs(middle - 64.0) * (before.count == 0 ? 1.0 : 0.35);
            if (cost < bestCost) { bestCost = cost; best = candidate; }
        }
    return best;
}

inline void keysBar(Writer& w, const Bar& bar, const std::vector<timeline::SongChord>& chords, const std::vector<ChordPitches>& voices,
                    const std::vector<std::int64_t>* rhythm) {
    const auto& s = w.s;
    std::vector<Onset> all;
    const auto whole = bar.length;
    for (int p = 0; rhythm == nullptr && p < bar.pulses(); ++p) {
        const auto at = p * bar.pulse;
        const bool back = p % 2 == 1;
        switch (s.style) {
        case Style::pop:
            all.push_back({at, p == 0 ? 0.0 : back ? 0.65 : 0.35, 0, whole});
            all.push_back({at + eighth, back ? 0.45 : 0.8, 0, whole});
            break;
        case Style::rock:
            all.push_back({at, p == 0 ? 0.0 : 0.25, 0, whole});
            all.push_back({at + eighth, 0.6, 0, eighth});
            break;
        case Style::hipHop:
            all.push_back({at, p == 0 ? 0.0 : 0.7, 0, whole});
            all.push_back({at + 3 * sixteenth, back ? 0.4 : 0.75, 0, eighth});
            all.push_back({at + eighth, 0.85, 1, eighth});
            break;
        case Style::house:
            all.push_back({at + eighth, 0.0, 0, 3 * sixteenth / 2});
            all.push_back({at + 3 * sixteenth, 0.7, 0, sixteenth});
            break;
        case Style::jazz:
            all.push_back({at, p == 0 ? 0.0 : 0.8, 0, eighth});
            all.push_back({at + eighth, back ? 0.2 : 0.7, 0, quarter});
            break;
        case Style::ballad:
            all.push_back({at, p == 0 ? 0.0 : 0.6, p == 0 ? 0 : 1, whole});
            all.push_back({at + eighth, 0.75, 1, whole});
            break;
        }
    }
    if (rhythm != nullptr) all = followed(bar, *rhythm, whole);
    const auto onsets = chosen(w, bar, std::move(all), chords, whole, rhythm != nullptr);
    for (std::size_t i = 0; i < onsets.size(); ++i) {
        const auto& o = onsets[i];
        const auto* chord = chordAt(chords, bar.start + swung(bar, o.offset, s));
        if (chord == nullptr) continue;
        const auto& voice = voices[static_cast<std::size_t>(chord - chords.data())];
        if (voice.count == 0) continue;
        // A chord rings until the next chord is struck; the top notes between them sound over it.
        auto end = std::min({bar.length, o.offset + o.hold, chord->end - bar.start});
        for (std::size_t j = i + 1; j < onsets.size(); ++j)
            if (onsets[j].kind == 0 || o.kind == 1) { end = std::min(end, onsets[j].offset); break; }
        if (o.kind == 1) {
            // An octave above the chord, so it never repeats a key that is still held.
            const auto which = static_cast<std::size_t>(chance(s.take, bar.index, o.offset, 400) * static_cast<double>(voice.count));
            w.put(bar, o.offset, end - o.offset, voice.values[which] + 12, 0.5, chord->end);
            continue;
        }
        for (std::size_t v = 0; v < voice.count; ++v)
            w.put(bar, o.offset, end - o.offset, voice.values[v], (o.offset == 0 ? 0.72 : 0.62) + (v + 1 == voice.count ? 0.08 : 0.0), chord->end);
    }
}
} // namespace detail

// True when the player can play there: bass and keys need at least one chord on the chord track.
inline bool needsChords(Player player) noexcept { return player != Player::drums; }

// The notes for Song ticks `from` up to `to`, sorted by time then pitch.
inline std::vector<Note> perform(const timeline::Timeline& song, std::int64_t from, std::int64_t to, const Settings& settings,
                                 const std::vector<std::int64_t>* rhythm = nullptr) {
    std::vector<Note> notes;
    from = std::max<std::int64_t>(0, from);
    to = std::min(to, song.length());
    if (!settings.valid() || to <= from) return notes;
    if (rhythm != nullptr && rhythm->empty() && settings.player != Player::drums) return notes;
    auto timed = settings;
    if (rhythm != nullptr) timed.swing = 0;   // the followed notes already have their own timing
    detail::Writer writer{timed, from, to, notes};
    const auto bars = detail::barsIn(song, from, to);
    const auto sectionStarts = [&](std::int64_t tick) {
        return std::any_of(song.sections.begin(), song.sections.end(), [&](const timeline::Section& s) { return s.start == tick; });
    };
    auto chords = song.chordsOverlapping(from, to);
    std::sort(chords.begin(), chords.end(), [](const auto& a, const auto& b) { return a.start < b.start; });
    std::vector<ChordPitches> voices;
    for (const auto& chord : chords) voices.push_back(detail::voicing(chord, voices.empty() ? ChordPitches{} : voices.back()));
    bool filled = false;
    for (std::size_t i = 0; i < bars.size(); ++i) {
        const auto& bar = bars[i];
        if (settings.player == Player::bass) detail::bassBar(writer, bar, chords, rhythm);
        else if (settings.player == Player::keys) detail::keysBar(writer, bar, chords, voices, rhythm);
        else {
            // A fill every few bars and into each new section, and a crash on the bar after it. The range's last bar
            // has its fill too when it is due; a bar the range cuts short does not.
            const bool whole = bar.end() <= to && bar.pulses() > 1;
            const bool fill = settings.fillEvery > 0 && whole
                && ((static_cast<int>(i) + 1) % settings.fillEvery == 0 || sectionStarts(bar.end()));
            detail::drumBar(writer, bar, fill, filled || sectionStarts(bar.start), rhythm);
            filled = fill;
        }
    }
    std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.pitch < b.pitch; });
    // Two parts can ask for one drum at one moment (a fill's kick, a hat on the crash): the louder one stays.
    std::vector<Note> once;
    for (const auto& n : notes) {
        if (!once.empty() && once.back().start == n.start && once.back().pitch == n.pitch) {
            if (n.velocity > once.back().velocity) once.back() = n;
        } else once.push_back(n);
    }
    return once;
}

// One Song clip of a performance.
struct Piece { std::int64_t start{}, length{}; PianoRollPattern pattern; };

// Splits a performance into clips. A clip holds 256 sixteenths (16 bars of 4/4), so a longer part is cut at the last
// bar line that fits; no note crosses a bar line. Pieces with no notes are left out.
inline std::vector<Piece> pieces(const timeline::Timeline& song, std::int64_t from, std::int64_t to, const std::vector<Note>& notes) {
    constexpr std::int64_t step = PianoRollPattern::ticksPerStep, most = PianoRollPattern::maxLoopSteps * step;
    from = std::max<std::int64_t>(0, from);
    to = std::min(to, song.length());
    std::vector<Piece> out;
    const auto bars = detail::barsIn(song, from, to);
    for (std::size_t i = 0; i < bars.size();) {
        const auto start = std::max(from, bars[i].start);
        auto end = std::min(to, bars[i].end());
        for (++i; i < bars.size() && std::min(to, bars[i].end()) - start <= most; ++i) end = std::min(to, bars[i].end());
        Piece piece;
        piece.start = start;
        piece.length = end - start;
        piece.pattern.loopSteps = static_cast<int>((piece.length + step - 1) / step);
        for (const auto& n : notes) {
            if (n.start < start || n.start >= end) continue;
            if (piece.pattern.add(n.pitch, PianoRollPattern::fromTicks(static_cast<int>(n.start - start)),
                                  PianoRollPattern::fromTicks(static_cast<int>(std::min(n.length, end - n.start))), n.velocity) == 0) break;
        }
        if (!piece.pattern.notes.empty()) out.push_back(std::move(piece));
    }
    return out;
}

} // namespace alien::session_player
