#pragma once
// REQ-33, REQ-35 and REQ-40: one key or one pad plays a whole chord of the key. The chord's type comes from the scale
// degree of the key (C in C major is major, D is minor, B is diminished), optionally with its seventh; the voicing can
// follow the chord before so the hand moves in small steps, and the notes can be strummed and humanized.
//
// LiveChords runs on the audio thread: fixed storage, no allocation, locks or logging. press() works out the chord and
// advance() strikes its notes when their time comes, so a strum lies on the audio clock. Every note struck is released
// with the key that made it, and a note two held chords share sounds until the last of them lets go. The notes leave
// through `emit(pitch, velocity, route)` (velocity 0 is a note-off), so the owner plays them like any played note and
// recording captures them.
#include "MusicalContext.h"
#include "VoiceLeading.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <string>

namespace alien::music {

// The scale chords are built from. A scale without seven notes borrows its parent's degrees: the minor pentatonic and
// blues scales use the natural minor, the others the major.
inline ProjectMusicalScale chordScale(const ProjectMusicalScale& scale) noexcept {
    ProjectMusicalScale out = scale;
    if (!scale.defined || !scale.valid()) { out.defined = true; out.rootPitchClass = 0; out.type = ScaleType::major; return out; }
    if (std::popcount(scaleMask(scale.type)) != 7)
        out.type = scale.type == ScaleType::minorPentatonic || scale.type == ScaleType::blues ? ScaleType::naturalMinor : ScaleType::major;
    return out;
}
// The semitone above the root of degree `degree` (0 to 6) of a seven-note scale.
inline int degreeSemitone(const ProjectMusicalScale& scale, int degree) noexcept {
    const auto mask = scaleMask(chordScale(scale).type);
    int count = 0;
    for (int semitone = 0; semitone < 12; ++semitone)
        if ((mask >> semitone) & 1u) { if (count == degree) return semitone; ++count; }
    return 0;
}
// The chord of the key on pitch class `pitchClass`, which must be in the scale: its triad, or with `sevenths` the
// seventh chord when the app has that type (otherwise the triad, as for harmonic minor's third degree).
inline ChordType diatonicChordType(const ProjectMusicalScale& asked, int pitchClass, bool sevenths) noexcept {
    const auto scale = chordScale(asked);
    const int pc = ((pitchClass % 12) + 12) % 12;
    const auto triad = scaleChordType(scale, 60 + pc).value_or(ChordType::major);
    if (!sevenths) return triad;
    const int relative = (pc - scale.rootPitchClass + 12) % 12;
    for (int d = 0; d < 7; ++d) {
        if (degreeSemitone(scale, d) != relative) continue;
        const int above = (degreeSemitone(scale, (d + 6) % 7) - relative + 12) % 12;
        if (triad == ChordType::major) return above == 11 ? ChordType::major7 : above == 10 ? ChordType::dominant7 : triad;
        if (triad == ChordType::minor) return above == 10 ? ChordType::minor7 : above == 11 ? ChordType::minorMajor7 : triad;
        if (triad == ChordType::diminished) return above == 10 ? ChordType::halfDiminished7 : above == 9 ? ChordType::diminished7 : triad;
        return triad;
    }
    return triad;
}

// The key a chord pad presses for degree `degree` (0 to 6): the scale note from middle C's octave up.
inline int padNote(const ProjectMusicalScale& scale, int degree) noexcept {
    return 60 + chordScale(scale).rootPitchClass + degreeSemitone(scale, degree);
}
// The Roman numeral musicians write for degree `degree` (0 to 6) holding a chord of `type`, as UTF-8.
inline std::string romanNumeral(int degree, ChordType type) {
    static constexpr const char* upper[]{"I", "II", "III", "IV", "V", "VI", "VII"};
    static constexpr const char* lower[]{"i", "ii", "iii", "iv", "v", "vi", "vii"};
    const bool lowerCase = type == ChordType::minor || type == ChordType::minor7 || type == ChordType::minor6 || type == ChordType::minorMajor7
        || type == ChordType::diminished || type == ChordType::diminished7 || type == ChordType::halfDiminished7;
    std::string out = (lowerCase ? lower : upper)[std::clamp(degree, 0, 6)];
    switch (type) {
        case ChordType::diminished: out += "\xc2\xb0"; break;
        case ChordType::diminished7: out += "\xc2\xb0" "7"; break;
        case ChordType::halfDiminished7: out += "\xc3\xb8" "7"; break;
        case ChordType::augmented: out += "+"; break;
        case ChordType::major7: case ChordType::minorMajor7: out += "maj7"; break;
        case ChordType::dominant7: case ChordType::minor7: out += "7"; break;
        default: break;
    }
    return out;
}

struct LiveChordSettings {
    bool sevenths{};
    bool smooth{true};   // voice each chord near the one before it
    int strumMs{};       // time between one note of the chord and the next, lowest first (0 to 80)
    int humanize{};      // 0 to 100: small random differences in loudness and timing
    bool followOctave{true};   // smooth voicing moves with the key's octave; the chord pads keep one register
};

// REQ-44: a chord named outright (a chord bank's pad), instead of the chord the key would give.
struct FixedChord {
    int root{};   // pitch class
    ChordType quality{ChordType::major};
    bool operator==(const FixedChord&) const = default;
};

class LiveChords {
public:
    static constexpr int maxHeld = 16, maxStrumMs = 80;

    // The notes `key` plays: the chord on the scale note nearest to it, in the key's octave.
    // With `fixed` the chord is that one, around middle C, whatever the key.
    ChordPitches voiceFor(int key, const ProjectMusicalScale& scale, const LiveChordSettings& settings,
                          const FixedChord* fixed = nullptr) const noexcept {
        const auto chords = chordScale(scale);
        const int snapped = fixed != nullptr ? 60 + fixed->root : nearestIn(std::clamp(key, 0, 127), scaleClasses(chords));
        const int root = snapped % 12;
        const auto type = fixed != nullptr ? fixed->quality : diatonicChordType(chords, root, settings.sevenths);
        ChordStampSettings stamp;
        stamp.root = snapped;
        stamp.type = type;
        if (!settings.smooth) return inRange(chordPitches(stamp));
        auto notes = nearestVoicing(root, type, previous);
        const int shift = fixed != nullptr ? 0 : octaveShift(snapped, settings);
        for (std::size_t i = 0; i < notes.count; ++i) notes.values[i] += shift;
        return inRange(notes);
    }

    // A key or pad goes down. `route` and `source` come back with its notes and name the key together with `key`.
    template <class Emit>
    void press(int key, int route, int source, float velocity, const ProjectMusicalScale& scale, const LiveChordSettings& settings,
               double sampleRate, Emit&& emit, const FixedChord* fixed = nullptr) noexcept {
        if (key < 0 || key > 127 || !(velocity > 0.0f)) return;
        release(key, route, source, emit);   // struck again without an end
        Held* slot = nullptr;
        for (auto& h : held) if (!h.used) { slot = &h; break; }
        if (slot == nullptr) return;
        const auto notes = voiceFor(key, scale, settings, fixed);
        if (notes.count == 0) return;
        auto voicing = notes;
        const int shift = settings.smooth && fixed == nullptr ? octaveShift(nearestIn(key, scaleClasses(chordScale(scale))), settings) : 0;
        for (std::size_t i = 0; i < voicing.count; ++i) voicing.values[i] -= shift;
        previous = voicing;
        *slot = Held{};
        slot->used = true; slot->key = key; slot->route = route; slot->source = source;
        const double rate = sampleRate > 0.0 ? sampleRate : 48000.0;
        const int strum = std::clamp(settings.strumMs, 0, maxStrumMs);
        const float amount = static_cast<float>(std::clamp(settings.humanize, 0, 100)) / 100.0f;
        double delay = 0.0;
        for (std::size_t i = 0; i < notes.count; ++i) {
            auto& n = slot->notes[i];
            n.pitch = notes.values[i];
            n.velocity = std::clamp(velocity * (1.0f + (random() * 2.0f - 1.0f) * 0.18f * amount), 1.0f / 127.0f, 1.0f);
            n.wait = delay + random() * 0.012 * amount * rate;   // up to 12 ms late
            delay += strum * 0.001 * rate;
        }
        slot->count = notes.count;
        advance(0, emit);
    }

    // The key goes up: its sounding notes end and those still waiting never start. False when the key holds nothing.
    template <class Emit>
    bool release(int key, int route, int source, Emit&& emit) noexcept {
        for (auto& h : held) {
            if (!h.used || h.key != key || h.route != route || h.source != source) continue;
            h.used = false;
            for (std::size_t i = 0; i < h.count; ++i)
                if (h.notes[i].struck && !sounding(h.notes[i].pitch, h.route)) emit(h.notes[i].pitch, 0.0f, h.route, h.source);
            return true;
        }
        return false;
    }

    // Time passes: strikes every waiting note that falls due in the next `samples`.
    template <class Emit>
    void advance(int samples, Emit&& emit) noexcept {
        for (auto& h : held) {
            if (!h.used) continue;
            for (std::size_t i = 0; i < h.count; ++i) {
                auto& n = h.notes[i];
                if (n.struck) continue;
                if (n.wait > samples) { n.wait -= samples; continue; }
                if (sounding(n.pitch, h.route)) emit(n.pitch, 0.0f, h.route, h.source);   // struck afresh
                n.struck = true;
                emit(n.pitch, n.velocity, h.route, h.source);
            }
        }
    }

    // Ends what one route holds (a MIDI channel's "all notes off"), or everything.
    template <class Emit>
    void releaseRoute(int route, Emit&& emit) noexcept {
        for (auto& h : held)
            if (h.used && h.route == route) release(h.key, h.route, h.source, emit);
    }
    // Forgets everything without note-offs, for when the instruments were silenced anyway.
    void reset() noexcept { for (auto& h : held) h.used = false; previous = {}; }
    bool idle() const noexcept { return std::none_of(held.begin(), held.end(), [](const Held& h) { return h.used; }); }

private:
    struct Note { int pitch{}; float velocity{}; double wait{}; bool struck{}; };
    struct Held { bool used{}; int key{}, route{}, source{}; std::array<Note, 8> notes{}; std::size_t count{}; };

    // nearestVoicing works around middle C (MIDI 60); a key's octave moves its chord from there.
    static int octaveShift(int snapped, const LiveChordSettings& settings) noexcept {
        return settings.followOctave ? (snapped / 12 - 5) * 12 : 0;
    }
    static ChordPitches inRange(ChordPitches notes) noexcept {
        std::size_t kept = 0;
        for (std::size_t i = 0; i < notes.count; ++i)
            if (notes.values[i] >= 0 && notes.values[i] <= 127) notes.values[kept++] = notes.values[i];
        notes.count = kept;
        return notes;
    }
    bool sounding(int pitch, int route) const noexcept {
        for (const auto& h : held) {
            if (!h.used || h.route != route) continue;
            for (std::size_t i = 0; i < h.count; ++i) if (h.notes[i].struck && h.notes[i].pitch == pitch) return true;
        }
        return false;
    }
    float random() noexcept {   // 0 up to (not including) 1
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return static_cast<float>(state >> 8) / 16777216.0f;
    }

    std::array<Held, maxHeld> held{};
    ChordPitches previous{};
    std::uint32_t state{0x9E3779B9u};
};

} // namespace alien::music
