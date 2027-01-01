#pragma once
// MIDI-FX (5.4): a per-track chain of real-time MIDI processors that sits between a track's clip playback and its
// instrument. Chord, Arpeggiator, Scale, Pitch, Velocity, Note Length and Random run in the order the chain lists
// them; each track has its own chain, and a chain with no enabled device leaves the notes exactly as they are.
//
// Two halves:
//  * ChainSettings is the saved, plain-data description (at most maxDevices devices, four numbers each). The control
//    thread edits it and hands it to the audio thread through ChainMailbox, which never allocates or locks.
//  * Chain is the audio-thread processor. It has fixed storage, so nothing is allocated, locked or logged while it
//    runs. note() takes one note event and gives the notes that result to `emit(pitch, velocity, on)`; advance() once
//    per block with the block's beat span lets the time-based devices (Arpeggiator, Note Length) strike and release.
//
// Note-offs always find their note-ons: a device that changes a note keeps what it made for it and ends exactly
// that, and the chain's last stage counts what is sounding per pitch, so two inputs that make the same pitch share
// one note that ends with the later of them. flush() ends everything the chain is sounding. Changing which devices
// are enabled, or their order, flushes first; changing only a device's numbers does not (so they can be automated).
// Time-based devices are block-accurate (they act at the start of the block holding the moment), like Arpeggiator.h.
#include "Arpeggiator.h"
#include "LiveChords.h"
#include "MusicalContext.h"
#include "NoteRepeat.h"
#include "PianoRollScale.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace alien::midifx {

enum class Kind : std::uint8_t { chord, arpeggiator, scale, pitch, velocity, noteLength, random, noteEcho };
inline constexpr int kindCount = 8;
inline constexpr int maxDevices = 8;
inline constexpr int paramCount = 6;

// One number on a device. Whole-number parameters are saved and shown as integers; `names` (if any) label them.
struct ParamInfo {
    const char* name{};
    float min{}, max{}, def{};
    bool whole{true};
    const char* const* names{};   // `max - min + 1` labels for a whole-number choice, else null
};
struct KindInfo {
    const char* id;     // saved in the project; never renamed
    const char* title;  // shown to the person
    int params;
    std::array<ParamInfo, paramCount> param;
};

inline constexpr std::array<const char*, 11> chordNames{"Major", "Minor", "Sus 2", "Sus 4", "Diminished", "Augmented",
                                                        "Major 7th", "Minor 7th", "Dominant 7th", "Power", "Octaves"};
// REQ-33: where a Chord device takes its notes from. "Shape" is the fixed Chord choice; "In key" gives each played note
// the chord of its degree in the project scale; "Custom" is the shape set by Note 2 to Note 4.
inline constexpr std::array<const char*, 4> chordModeNames{"Shape", "In key", "In key 7th", "Custom"};
enum ChordMode { chordShape, chordInKey, chordInKeySevenths, chordCustom };
// A note of a custom shape: semitones above the played note, or none.
inline constexpr std::array<const char*, 25> chordNoteNames{"Off", "+1", "+2", "+3", "+4", "+5", "+6", "+7", "+8", "+9", "+10", "+11", "+12",
    "+13", "+14", "+15", "+16", "+17", "+18", "+19", "+20", "+21", "+22", "+23", "+24"};
inline constexpr std::array<const char*, 12> rootNames{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
inline constexpr std::array<const char*, 10> scaleNames{"Major", "Natural minor", "Harmonic minor", "Melodic minor", "Dorian",
                                                        "Mixolydian", "Major pentatonic", "Minor pentatonic", "Blues", "Chromatic"};
inline constexpr std::array<const char*, 2> lengthModeNames{"Fixed", "Shorten"};
inline constexpr std::array<const char*, 2> offOnNames{"Off", "On"};
// How long Note Length lets a note sound (beats), and what each is called.
inline constexpr std::array<double, 6> lengthBeats{0.125, 0.25, 0.5, 1.0, 2.0, 4.0};
inline constexpr std::array<const char*, 6> lengthNames{"1/32", "1/16", "1/8", "1/4", "1/2", "1 bar"};
// Note Echo: the gap between one echo and the next (beats; the first five of lengthBeats).
inline constexpr std::array<const char*, 5> echoTimeNames{"1/32", "1/16", "1/8", "1/4", "1/2"};

inline constexpr std::array<KindInfo, kindCount> kinds{{
    {"chord", "Chord", 6, {{{"Chord", 0, 10, 0, true, chordNames.data()}, {"Inversion", 0, 3, 0, true, nullptr},
                            {"Mode", 0, 3, 0, true, chordModeNames.data()}, {"Note 2", 0, 24, 0, true, chordNoteNames.data()},
                            {"Note 3", 0, 24, 0, true, chordNoteNames.data()}, {"Note 4", 0, 24, 0, true, chordNoteNames.data()}}}},
    {"arpeggiator", "Arpeggiator", 3, {{{"Rate", 1, 6, 4, true, NoteRepeat::rateNames.data()},
                                        {"Order", 0, 4, 0, true, Arpeggiator::orderNames.data()},
                                        {"Octaves", 1, 4, 1, true, nullptr}, {}}}},
    {"scale", "Scale", 2, {{{"Root", 0, 11, 0, true, rootNames.data()}, {"Scale", 0, 9, 0, true, scaleNames.data()}, {}, {}}}},
    {"pitch", "Pitch", 1, {{{"Semitones", -48, 48, 0, true, nullptr}, {}, {}, {}}}},
    {"velocity", "Velocity", 3, {{{"Low", 1, 127, 1, true, nullptr}, {"High", 1, 127, 127, true, nullptr},
                                  {"Fixed", 0, 1, 0, true, offOnNames.data()}, {}}}},
    {"noteLength", "Note Length", 2, {{{"Length", 0, 5, 3, true, lengthNames.data()},
                                       {"Mode", 0, 1, 0, true, lengthModeNames.data()}, {}, {}}}},
    {"random", "Random", 3, {{{"Chance", 0, 100, 50, true, nullptr}, {"Range", 1, 24, 12, true, nullptr},
                              {"Velocity", 0, 64, 0, true, nullptr}, {}}}},
    {"noteEcho", "Note Echo", 4, {{{"Echoes", 1, 8, 3, true, nullptr}, {"Time", 0, 4, 2, true, echoTimeNames.data()},
                                   {"Decay", 0, 100, 30, true, nullptr}, {"Pitch step", -12, 12, 0, true, nullptr}}}},
}};

inline const KindInfo& info(Kind kind) noexcept { return kinds[static_cast<std::size_t>(kind)]; }
inline bool validKind(int kind) noexcept { return kind >= 0 && kind < kindCount; }
// The kind saved under `id` (an unknown id is refused by the caller).
inline bool kindFromId(const char* id, Kind& out) noexcept {
    for (int k = 0; k < kindCount; ++k)
        if (id != nullptr && std::strcmp(id, kinds[static_cast<std::size_t>(k)].id) == 0) { out = static_cast<Kind>(k); return true; }
    return false;
}

// One device in a chain: what it is, whether it is on, and its numbers (parameters past the kind's own stay 0).
struct Device {
    // Names this device inside its chain for good: reordering or editing never changes it, and no two devices of one
    // chain share one, so an automation lane keeps following its device. 0 until ChainSettings::add gives it one.
    std::uint16_t id{};
    Kind kind{Kind::chord};
    bool enabled{true};
    std::array<float, paramCount> param{};

    static Device make(Kind kind) noexcept {
        Device d;
        d.kind = kind;
        const auto& i = info(kind);
        for (int p = 0; p < i.params; ++p) d.param[static_cast<std::size_t>(p)] = i.param[static_cast<std::size_t>(p)].def;
        return d;
    }
    bool valid() const noexcept {
        if (!validKind(static_cast<int>(kind))) return false;
        const auto& i = info(kind);
        for (int p = 0; p < paramCount; ++p) {
            const float v = param[static_cast<std::size_t>(p)];
            if (!std::isfinite(v)) return false;
            if (p >= i.params) { if (v != 0.0f) return false; continue; }
            const auto& pi = i.param[static_cast<std::size_t>(p)];
            if (v < pi.min || v > pi.max || (pi.whole && v != std::floor(v))) return false;
        }
        return true;
    }
    // The same device with every number brought into range (an out-of-range or non-finite value takes the nearest
    // allowed one or the default, and a whole-number parameter is rounded). Used before a device is run.
    Device clamped() const noexcept {
        Device d = *this;
        const auto& i = info(kind);
        for (int p = 0; p < paramCount; ++p) {
            auto& v = d.param[static_cast<std::size_t>(p)];
            if (p >= i.params) { v = 0.0f; continue; }
            const auto& pi = i.param[static_cast<std::size_t>(p)];
            if (!std::isfinite(v)) v = pi.def;
            v = std::clamp(v, pi.min, pi.max);
            if (pi.whole) v = std::round(v);
        }
        return d;
    }
    bool operator==(const Device&) const = default;
};

// A track's whole chain, in processing order. Plain data: copied between threads without allocation.
struct ChainSettings {
    std::uint8_t count{};
    std::array<Device, maxDevices> devices{};

    bool empty() const noexcept { return count == 0; }
    // True when at least one device is on, so notes are changed.
    bool active() const noexcept {
        for (int i = 0; i < count; ++i) if (devices[static_cast<std::size_t>(i)].enabled) return true;
        return false;
    }
    bool valid() const noexcept {
        if (count > maxDevices) return false;
        for (int i = 0; i < maxDevices; ++i) {
            const auto& d = devices[static_cast<std::size_t>(i)];
            if (i < count ? !d.valid() : !(d == Device{})) return false;   // slots past the count hold nothing
            if (i < count && (d.id == 0 || indexOfId(d.id) != i)) return false;   // every device has its own id
        }
        return true;
    }
    // Adds a device at the end; it takes the lowest id no device here has (never 0), whatever id it came with.
    bool add(const Device& device) noexcept {
        if (count >= maxDevices || !device.valid()) return false;
        devices[count] = device;
        devices[count].id = freeId();
        ++count;
        return true;
    }
    std::uint16_t freeId() const noexcept {
        for (std::uint16_t candidate = 1;; ++candidate) {
            bool used = false;
            for (int i = 0; i < count && !used; ++i) used = devices[static_cast<std::size_t>(i)].id == candidate;
            if (!used) return candidate;
        }
    }
    int indexOfId(std::uint16_t id) const noexcept {
        for (int i = 0; i < count; ++i) if (devices[static_cast<std::size_t>(i)].id == id) return i;
        return -1;
    }
    bool remove(int index) noexcept {
        if (index < 0 || index >= count) return false;
        for (int i = index; i + 1 < count; ++i) devices[static_cast<std::size_t>(i)] = devices[static_cast<std::size_t>(i) + 1];
        devices[--count] = Device{};
        return true;
    }
    // Moves the device at `from` so it ends up at `to`.
    bool move(int from, int to) noexcept {
        if (from < 0 || from >= count || to < 0 || to >= count) return false;
        const Device d = devices[static_cast<std::size_t>(from)];
        for (int i = from; i < to; ++i) devices[static_cast<std::size_t>(i)] = devices[static_cast<std::size_t>(i) + 1];
        for (int i = from; i > to; --i) devices[static_cast<std::size_t>(i)] = devices[static_cast<std::size_t>(i) - 1];
        devices[static_cast<std::size_t>(to)] = d;
        return true;
    }
    bool operator==(const ChainSettings& o) const noexcept {
        if (count != o.count) return false;
        for (int i = 0; i < count; ++i) if (!(devices[static_cast<std::size_t>(i)] == o.devices[static_cast<std::size_t>(i)])) return false;
        return true;
    }
};

// One writer (the control thread), one reader (the audio thread); the newest chain wins and neither side waits. The
// same three-buffer hand-over PianoRollMailbox uses, over plain data, so publishing allocates nothing at all.
class ChainMailbox {
public:
    bool publish(const ChainSettings& chain) noexcept {
        if (!chain.valid()) return false;
        buffers[back] = chain;
        back = middle.exchange(back | dirty, std::memory_order_acq_rel) & indexMask;
        return true;
    }
    // Audio thread: the newest chain, or null when nothing changed since the last call.
    const ChainSettings* consume() noexcept {
        if ((middle.load(std::memory_order_acquire) & dirty) == 0) return nullptr;
        front = middle.exchange(front, std::memory_order_acq_rel) & indexMask;
        return &buffers[front];
    }
private:
    static constexpr unsigned dirty = 4, indexMask = 3;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<ChainSettings, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{}, back{2};
};

// What a lane's 0..1 value means for one parameter: the nearest allowed number across its range.
inline float paramFromNormalized(const ParamInfo& p, float normalized) noexcept {
    const float v = std::isfinite(normalized) ? std::clamp(normalized, 0.0f, 1.0f) : 0.0f;
    float out = p.min + v * (p.max - p.min);
    if (p.whole) out = std::round(out);
    return std::clamp(out, p.min, p.max);
}
inline float paramToNormalized(const ParamInfo& p, float value) noexcept {
    return p.max > p.min ? std::clamp((value - p.min) / (p.max - p.min), 0.0f, 1.0f) : 0.0f;
}

// Raises the `inversion` lowest of `n` notes an octave and leaves them lowest first.
inline void invertChord(std::array<int, 4>& notes, int n, int inversion) noexcept {
    const int raised = std::clamp(inversion, 0, n - 1);
    for (int i = 0; i < raised; ++i) notes[static_cast<std::size_t>(i)] += 12;
    std::sort(notes.begin(), notes.begin() + n);
}

// The notes of a chord type (semitones above the played note, lowest first) after `inversion` lowest notes are raised
// an octave. Returns how many.
inline int chordIntervals(int type, int inversion, std::array<int, 4>& out) noexcept {
    static constexpr std::array<std::array<std::int8_t, 4>, 11> shapes{{
        {0, 4, 7, -1}, {0, 3, 7, -1}, {0, 2, 7, -1}, {0, 5, 7, -1}, {0, 3, 6, -1}, {0, 4, 8, -1},
        {0, 4, 7, 11}, {0, 3, 7, 10}, {0, 4, 7, 10}, {0, 7, 12, -1}, {0, 12, -1, -1}}};
    const auto& shape = shapes[static_cast<std::size_t>(std::clamp(type, 0, 10))];
    int n = 0;
    for (const auto interval : shape) if (interval >= 0) out[static_cast<std::size_t>(n++)] = interval;
    invertChord(out, n, inversion);
    return n;
}

// REQ-33: the pitches a Chord device makes of `pitch` with these numbers, lowest first; returns how many. `scale` is
// the project scale (C major stands in when it has none). In key, a note outside the scale plays the chord of the
// nearest scale note. Notes past the top of the keyboard are left out.
inline int chordFromDevice(const std::array<float, paramCount>& p, int pitch, const ProjectMusicalScale& scale,
                           std::array<int, 4>& out) noexcept {
    const int mode = static_cast<int>(p[2]), inversion = static_cast<int>(p[1]);
    std::array<int, 4> shape{};
    int notes = 0, root = pitch;
    if (mode == chordInKey || mode == chordInKeySevenths) {
        const auto key = music::chordScale(scale);
        root = music::nearestIn(pitch, music::scaleClasses(key));
        const auto intervals = alien::chordIntervals(music::diatonicChordType(key, root % 12, mode == chordInKeySevenths));
        for (std::size_t i = 0; i < intervals.count && notes < 4; ++i) shape[static_cast<std::size_t>(notes++)] = intervals.values[i];
        invertChord(shape, notes, inversion);
    } else if (mode == chordCustom) {
        shape[static_cast<std::size_t>(notes++)] = 0;
        for (int i = 3; i < paramCount; ++i) {
            const int above = static_cast<int>(p[static_cast<std::size_t>(i)]);
            if (above > 0 && std::find(shape.begin(), shape.begin() + notes, above) == shape.begin() + notes)
                shape[static_cast<std::size_t>(notes++)] = above;
        }
        std::sort(shape.begin(), shape.begin() + notes);
        invertChord(shape, notes, inversion);
    } else notes = chordIntervals(static_cast<int>(p[0]), inversion, shape);
    int n = 0;
    for (int i = 0; i < notes; ++i) {
        const int made = root + shape[static_cast<std::size_t>(i)];
        if (made >= 0 && made <= 127) out[static_cast<std::size_t>(n++)] = made;
    }
    return n;
}

class Chain {
public:
    // The chain as the person set it, which lane values are laid over each block (audio thread).
    const ChainSettings& base() const noexcept { return baseSettings; }
    template <class Emit>
    void adopt(const ChainSettings& settings, Emit&& emit) noexcept {
        baseSettings = settings;
        automated = false;
        configure(settings, emit);
    }
    // REQ-33: the project scale an in-key Chord device takes its chords from. Notes already sounding keep theirs.
    void setScale(const ProjectMusicalScale& next) noexcept { scale = next; }
    // True while lane values (not the base numbers) are what the chain runs.
    bool automated{};
    // True when at least one device is running; notes then go through note(), otherwise they go straight on.
    bool active() const noexcept { return stageCount > 0; }
    int stages() const noexcept { return stageCount; }
    // How many notes the chain is sounding (audio thread; for tests).
    int sounding() const noexcept { int n = 0; for (const auto c : soundingCount) n += c > 0 ? 1 : 0; return n; }

    // Takes a new chain. A change in which devices run, or their order, first ends everything sounding (through
    // `emit`) and starts the devices fresh; a change in only their numbers just takes the numbers.
    template <class Emit>
    void configure(const ChainSettings& settings, Emit&& emit) noexcept {
        std::array<Kind, maxDevices> kindsNow{};
        std::array<Device, maxDevices> devicesNow{};
        int n = 0;
        for (int i = 0; i < settings.count && i < maxDevices; ++i) {
            const auto d = settings.devices[static_cast<std::size_t>(i)].clamped();
            if (!d.enabled) continue;
            kindsNow[static_cast<std::size_t>(n)] = d.kind; devicesNow[static_cast<std::size_t>(n)] = d; ++n;
        }
        bool same = n == stageCount;
        for (int i = 0; same && i < n; ++i) same = stage[static_cast<std::size_t>(i)].kind == kindsNow[static_cast<std::size_t>(i)];
        if (!same) {
            flush(emit);
            for (int i = 0; i < n; ++i) {
                auto& s = stage[static_cast<std::size_t>(i)];
                s = Stage{};
                s.kind = kindsNow[static_cast<std::size_t>(i)];
                s.rng = seed(i);
            }
            stageCount = n;
        }
        for (int i = 0; i < n; ++i) stage[static_cast<std::size_t>(i)].param = devicesNow[static_cast<std::size_t>(i)].param;
    }

    // One note from the clip (velocity 0..1; `on` false is its note-off).
    template <class Emit>
    void note(int pitch, float velocity, bool on, Emit&& emit) noexcept {
        if (pitch < 0 || pitch > 127) return;
        feed(0, pitch, on ? std::clamp(velocity, 1.0f / 127.0f, 1.0f) : 0.0f, on, emit);
    }

    // The block (from, to] in beats of the transport, which is where the Arpeggiator's grid lies. Note Length counts
    // time from how long the chain has been asked to run, so a jump in the transport never strands a note.
    template <class Emit>
    void advance(double from, double to, Emit&& emit) noexcept {
        if (stageCount == 0 || !(to > from) || !std::isfinite(from) || !std::isfinite(to)) return;
        const double span = to - from;
        for (int s = 0; s < stageCount; ++s) {
            auto& st = stage[static_cast<std::size_t>(s)];
            st.clock += span;
            if (st.kind == Kind::arpeggiator) {
                st.arp.advance(from, to, static_cast<int>(st.param[0]), static_cast<int>(st.param[1]), static_cast<int>(st.param[2]),
                               [&](int n, float v, int) noexcept { feed(s + 1, n, v > 0.0f ? v : 0.0f, v > 0.0f, emit); }, 0);
            } else if (st.kind == Kind::noteEcho) {
                const double gate = 0.5 * lengthBeats[static_cast<std::size_t>(std::clamp(static_cast<int>(st.param[1]), 0, 4))];
                for (auto& e : st.echoes) {
                    if (!e.used) continue;
                    if (!e.sounding && e.due <= st.clock + 1e-9) {
                        e.sounding = true; e.due += gate;   // from now `due` is when it ends
                        feed(s + 1, e.pitch, e.velocity, true, emit);
                    }
                    if (e.sounding && e.due <= st.clock + 1e-9) {
                        e.used = false;
                        feed(s + 1, e.pitch, 0.0f, false, emit);
                    }
                }
            } else if (st.kind == Kind::noteLength) {
                for (auto& p : st.pending) {
                    if (!p.used || p.fired || p.due > st.clock + 1e-9) continue;
                    p.fired = true;
                    feed(s + 1, p.pitch, 0.0f, false, emit);
                    if (p.inputOff) p.used = false;
                }
            }
        }
    }

    // Ends every note the chain is sounding and starts the devices fresh (transport stop, a hard cut, the track
    // leaving use). The notes end through `emit`.
    template <class Emit>
    void flush(Emit&& emit) noexcept {
        for (int pitch = 0; pitch < 128; ++pitch)
            if (soundingCount[static_cast<std::size_t>(pitch)] > 0) {
                soundingCount[static_cast<std::size_t>(pitch)] = 0;
                emit(pitch, 0.0f, false);
            }
        for (int s = 0; s < stageCount; ++s) {
            auto& st = stage[static_cast<std::size_t>(s)];
            const auto kind = st.kind; const auto params = st.param;
            st = Stage{};
            st.kind = kind; st.param = params; st.rng = seed(s);
        }
    }

private:
    struct Remap { std::array<std::int8_t, 4> out{}; std::uint8_t count{}; bool held{}; };   // held with count 0: the note was dropped
    struct Pending { bool used{}, fired{}, inputOff{}; std::int8_t pitch{}; double due{}; };
    struct Echo { bool used{}, sounding{}; std::int8_t pitch{}; float velocity{}; double due{}; };
    struct Stage {
        Kind kind{};
        std::array<float, paramCount> param{};
        std::array<Remap, 128> remap{};       // the stateless devices: what each held input pitch became
        Arpeggiator arp;                       // Arpeggiator
        std::array<Pending, 32> pending{};     // Note Length: notes it is timing
        std::array<Echo, 32> echoes{};         // Note Echo: repeats waiting to strike or sounding
        double clock{};
        std::uint32_t rng{};
    };
    static std::uint32_t seed(int stageIndex) noexcept { return 0x9E3779B9u ^ (0x85EBCA6Bu * static_cast<std::uint32_t>(stageIndex + 1)); }
    static float roll(Stage& st) noexcept {   // 0 up to (not including) 1
        st.rng ^= st.rng << 13; st.rng ^= st.rng >> 17; st.rng ^= st.rng << 5;
        return static_cast<float>(st.rng >> 8) / 16777216.0f;
    }
    static float velocityOf(int v127) noexcept { return static_cast<float>(std::clamp(v127, 1, 127)) / 127.0f; }

    // The last stage: counts what each pitch is sounding for, so overlapping equal pitches share one note.
    template <class Emit>
    void sink(int pitch, float velocity, bool on, Emit& emit) noexcept {
        auto& count = soundingCount[static_cast<std::size_t>(pitch)];
        if (on) {
            if (count < 255) ++count;
            if (count == 1) emit(pitch, velocity, true);
        } else if (count > 0) {
            if (--count == 0) emit(pitch, 0.0f, false);
        } else emit(pitch, 0.0f, false);   // a note-off for a note this chain did not start: let it through
    }

    template <class Emit>
    void feed(int s, int pitch, float velocity, bool on, Emit& emit) noexcept {
        if (pitch < 0 || pitch > 127) return;
        if (s >= stageCount) { sink(pitch, velocity, on, emit); return; }
        auto& st = stage[static_cast<std::size_t>(s)];
        switch (st.kind) {
        case Kind::arpeggiator:
            if (on) st.arp.press(pitch, velocity, 0);
            else if (!st.arp.release(pitch, 0)) feed(s + 1, pitch, 0.0f, false, emit);   // not held by it: pass the end on
            return;
        case Kind::noteLength: noteLength(s, st, pitch, velocity, on, emit); return;
        case Kind::noteEcho: noteEcho(s, st, pitch, velocity, on, emit); return;
        default: break;
        }
        auto& memo = st.remap[static_cast<std::size_t>(pitch)];
        if (!on) {
            if (!memo.held) { feed(s + 1, pitch, 0.0f, false, emit); return; }   // not made by this stage
            const auto made = memo;
            memo.count = 0; memo.held = false;
            for (int i = 0; i < made.count; ++i) feed(s + 1, made.out[static_cast<std::size_t>(i)], 0.0f, false, emit);
            return;
        }
        if (memo.held) {   // struck again without an end: end what it made first
            const auto made = memo;
            memo.count = 0; memo.held = false;
            for (int i = 0; i < made.count; ++i) feed(s + 1, made.out[static_cast<std::size_t>(i)], 0.0f, false, emit);
        }
        std::array<int, 4> outs{};
        int n = 0;
        float v = velocity;
        const auto& p = st.param;
        switch (st.kind) {
        case Kind::chord: n = chordFromDevice(p, pitch, scale, outs); break;
        case Kind::scale: {
            const auto mask = music::fromRoot(scaleMask(static_cast<ScaleType>(static_cast<int>(p[1]))), static_cast<int>(p[0]));
            outs[0] = music::nearestIn(pitch, mask); n = 1;
            break;
        }
        case Kind::pitch: {
            const int shifted = pitch + static_cast<int>(p[0]);
            if (shifted >= 0 && shifted <= 127) { outs[0] = shifted; n = 1; }
            break;
        }
        case Kind::velocity: {
            const int low = static_cast<int>(p[0]), high = static_cast<int>(p[1]);
            const int in = std::clamp(static_cast<int>(std::lround(velocity * 127.0f)), 1, 127);
            const int mapped = p[2] > 0.5f ? high : low + static_cast<int>(std::lround(static_cast<double>(high - low) * (in - 1) / 126.0));
            v = velocityOf(mapped);
            outs[0] = pitch; n = 1;
            break;
        }
        case Kind::random: {
            int out = pitch;
            if (roll(st) * 100.0f < p[0]) {
                const int range = static_cast<int>(p[1]);
                const int shifted = pitch + static_cast<int>(std::floor(roll(st) * static_cast<float>(2 * range + 1))) - range;
                out = std::clamp(shifted, 0, 127);
            }
            const int spread = static_cast<int>(p[2]);
            if (spread > 0) {
                const int jitter = static_cast<int>(std::floor(roll(st) * static_cast<float>(2 * spread + 1))) - spread;
                v = velocityOf(static_cast<int>(std::lround(velocity * 127.0f)) + jitter);
            }
            outs[0] = out; n = 1;
            break;
        }
        default: break;
        }
        for (int i = 0; i < n; ++i) memo.out[static_cast<std::size_t>(i)] = static_cast<std::int8_t>(outs[static_cast<std::size_t>(i)]);
        memo.count = static_cast<std::uint8_t>(n); memo.held = true;
        for (int i = 0; i < n; ++i) feed(s + 1, outs[static_cast<std::size_t>(i)], v, true, emit);
    }

    template <class Emit>
    void noteLength(int s, Stage& st, int pitch, float velocity, bool on, Emit& emit) noexcept {
        const bool shorten = st.param[1] > 0.5f;
        const double length = lengthBeats[static_cast<std::size_t>(std::clamp(static_cast<int>(st.param[0]), 0, 5))];
        if (on) {
            Pending* slot = nullptr;
            for (auto& p : st.pending) if (!p.used) { slot = &p; break; }
            if (slot == nullptr) {   // full: the earliest-due note ends now and makes room
                slot = &st.pending[0];
                for (auto& p : st.pending) if (p.due < slot->due) slot = &p;
                if (!slot->fired) feed(s + 1, slot->pitch, 0.0f, false, emit);
            }
            *slot = {true, false, false, static_cast<std::int8_t>(pitch), st.clock + length};
            feed(s + 1, pitch, velocity, true, emit);
            return;
        }
        Pending* mine = nullptr;   // the oldest timed note of this pitch still waiting for its input's end
        for (auto& p : st.pending)
            if (p.used && !p.inputOff && p.pitch == pitch && (mine == nullptr || p.due < mine->due)) mine = &p;
        if (mine == nullptr) { feed(s + 1, pitch, 0.0f, false, emit); return; }   // not timed by this stage
        mine->inputOff = true;
        if (shorten && !mine->fired) { mine->fired = true; feed(s + 1, pitch, 0.0f, false, emit); }
        if (mine->fired) mine->used = false;
    }

    // The note goes on as played; its echoes follow at the set gap, each quieter and (optionally) a step higher or
    // lower. An echo outlives the note that made it, and only the 32 a stage can hold at once are made (the rest are
    // dropped, never left half-started). A same-pitch echo starts a new note only once the pitch has been released.
    template <class Emit>
    void noteEcho(int s, Stage& st, int pitch, float velocity, bool on, Emit& emit) noexcept {
        feed(s + 1, pitch, on ? velocity : 0.0f, on, emit);
        if (!on) return;
        const int count = static_cast<int>(st.param[0]);
        const double gap = lengthBeats[static_cast<std::size_t>(std::clamp(static_cast<int>(st.param[1]), 0, 4))];
        const float keep = 1.0f - st.param[2] / 100.0f;
        const int step = static_cast<int>(st.param[3]);
        float v = velocity;
        for (int k = 1; k <= count; ++k) {
            v *= keep;
            const int p = pitch + k * step;
            if (p < 0 || p > 127) break;
            Echo* slot = nullptr;
            for (auto& e : st.echoes) if (!e.used) { slot = &e; break; }
            if (slot == nullptr) return;
            *slot = {true, false, static_cast<std::int8_t>(p), std::max(v, 1.0f / 127.0f), st.clock + gap * k};
        }
    }

    ChainSettings baseSettings{};
    ProjectMusicalScale scale{};
    std::array<Stage, maxDevices> stage{};
    int stageCount{};
    std::array<std::uint8_t, 128> soundingCount{};
};

} // namespace alien::midifx
