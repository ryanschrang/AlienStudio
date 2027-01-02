#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <cmath>
#include <optional>
#include <string_view>
#include <vector>
#include "BusRouting.h"
#include "InternalInput.h"
#include "SessionCapacity.h"
#include "SoundSettings.h"
#include "SynthEngine.h"
#include "MidiOutputTarget.h"
#include "MidiFx.h"
#include "CueOutput.h"
#include "InstrumentAuxInput.h"
#include "PianoRollSequence.h"
#include "UserSynthPatch.h"
#include "SongChord.h"

namespace alien {
// Audio input channels a track can listen to, counted among the device's enabled inputs.
inline constexpr int maxTrackInputs = 32;
// When a track plays what comes in on its input: while it is armed, always, or never.
enum class InputMonitor { automatic = 0, always = 1, off = 2 };

// Negative even values encode the zero-based first physical channel of a stereo pair.
// Master (-1) and the existing group bus slots keep their established values.
inline constexpr bool isHardwareTrackOutput(int output) noexcept {
    return output <= -2 && output >= -(physicalOutputLimit - 2) && output % 2 == 0;
}

inline juce::String hardwareOutputName(int firstChannel) {
    return "Out " + juce::String(firstChannel + 1) + "-" + juce::String(firstChannel + 2);
}

inline constexpr int trackOutputMenuId(int output) noexcept {
    return isHardwareTrackOutput(output) ? maxBuses + 2 - output : output + 2;
}

inline constexpr int trackOutputFromMenuId(int id) noexcept {
    return id >= maxBuses + 2 ? maxBuses + 2 - id : id - 2;
}

struct SplitPanSettings {
    float left{-1.0f}, right{1.0f};
    bool enabled{};

    static bool validPan(double value) noexcept { return std::isfinite(value) && value >= -1.0 && value <= 1.0; }
    bool valid() const noexcept { return validPan(left) && validPan(right); }
    bool operator==(const SplitPanSettings&) const = default;
};

// PARITY-26: a track's delay, in milliseconds either side of the timeline. A negative delay plays the track early by
// holding every other track back (see ToneEngine), so the mix's alignment stays sample-exact.
inline constexpr float maxTrackDelayMs = 500.0f;

enum class CrossfadeSide { off, a, b };

inline constexpr const char* crossfadeSideName(CrossfadeSide side) noexcept {
    switch (side) {
    case CrossfadeSide::a: return "a";
    case CrossfadeSide::b: return "b";
    case CrossfadeSide::off: break;
    }
    return "off";
}
inline std::optional<CrossfadeSide> crossfadeSideNamed(std::string_view name) noexcept {
    if (name == "a") return CrossfadeSide::a;
    if (name == "b") return CrossfadeSide::b;
    if (name == "off") return CrossfadeSide::off;
    return std::nullopt;
}
// Not constexpr: MSVC's std::isfinite is not a constant expression.
inline bool validCrossfadePosition(float position) noexcept {
    return std::isfinite(position) && position >= -1.0f && position <= 1.0f;
}

// At the centre both sides play at unity. Unassigned tracks always play at unity.
inline float crossfadeGain(CrossfadeSide side, float position) noexcept {
    const float x = validCrossfadePosition(position) ? position : 0.0f;
    switch (side) {
    case CrossfadeSide::a: return 1.0f - std::max(0.0f, x);
    case CrossfadeSide::b: return 1.0f + std::min(0.0f, x);
    case CrossfadeSide::off: return 1.0f;
    }
    return 1.0f;
}

// What a take on the Song timeline records on an armed track (format 169). Automatic reads the track's setup.
enum class TrackRecordMode { automatic, notes, audio };

struct TrackSettings {
    int preset{};
    float gain{1.0f}, pan{};
    bool mute{}, solo{};
    int instrument{}; // 0 synth, 1 drum sampler
    // Recording: armed for the next take; its input (one channel, or that one and the next); input monitoring.
    bool armed{};
    int input{};
    bool stereoInput{};
    int monitor{static_cast<int>(InputMonitor::automatic)};
    TrackRecordMode recordMode{TrackRecordMode::automatic};
    // How much goes to each return track, 0 (off) to 1 (0 dB), and whether it is taken before the fader.
    // A pre-fader send ignores the fader and pan but still follows mute and solo.
    std::array<float, maxReturns> send{};
    std::array<bool, maxReturns> sendPre{};
    int freezeScene{-1}; // >=0: rendered Session cell; original regions live in the timeline archive.
    int output{-1};      // Master, group bus, or a physical stereo pair.
    MidiOutputTarget midiOut;
    InstrumentAuxInput auxInput;
    // MIDI input route: source is the enabled device slot (-1 = any), channel is 0 (any) or 1..16.
    int midiInputSource{-1}, midiInputChannel{};
    // Drum and string settings (format 59): how the track's synth preset plays when it is a drum or a string sound.
    DrumSettings drum;
    StringSettings strings;
    // PARITY-09 (format 78): the chain of MIDI effects between the track's clips and its instrument; empty by default.
    midifx::ChainSettings midiFx;
    int vca{-1};         // the VCA fader this track follows (format 87), or -1
    float stereoWidth{1.0f};  // 0 mono, 1 original stereo, 2 double side level.
    bool invertPolarity{};
    SplitPanSettings splitPan;
    float delayMs{};     // format 150: -maxTrackDelayMs to +maxTrackDelayMs
    CrossfadeSide crossfade{CrossfadeSide::off}; // Session mixer A/B assignment (T2-05, format 101)
    // PARITY-15 (format 125): the track's synth plays a saved user patch based on `preset`, not the factory preset.
    // The engine keeps it in a patch slot, not in atomics, so snapshot() leaves these at their defaults.
    bool usesCustomPatch{};
    Patch customPatch{};
    // MIDI-05 (format 131): a groove every MIDI clip on this track plays, shaping the notes at playback only. A clip's own
    // live groove wins. The engine keeps it in a mailbox, so snapshot() leaves it at the default. Held by pointer (null:
    // none) because a track's settings are copied everywhere and a groove is a few hundred bytes.
    std::shared_ptr<const ClipGroove> groove;
    // The groove helpers make no ClipGroove temporary, so the very large functions that call them keep small stack frames.
    const ClipGroove& grooveRef() const noexcept { static const ClipGroove none{}; return groove ? *groove : none; }
    bool sameGroove(const ClipGroove& value) const noexcept { return grooveRef() == value; }
    bool sameGroove(const TrackSettings& other) const noexcept { return grooveRef() == other.grooveRef(); }
    void assignGroove(const ClipGroove& value) { groove = value == grooveNone() ? nullptr : std::make_shared<const ClipGroove>(value); }
    static const ClipGroove& grooveNone() noexcept { static const ClipGroove none{}; return none; }
    // REQ-41 (format 165): the track's part follows the chord track. Holds the chords it was written against; null when off.
    // Playback moves the notes (ChordFollow.h); they are never rewritten.
    std::shared_ptr<const std::vector<timeline::SongChord>> follow;
    bool followsChords() const noexcept { return follow != nullptr; }
    bool sameFollow(const TrackSettings& other) const noexcept {
        return follow == other.follow || (follow != nullptr && other.follow != nullptr && *follow == *other.follow);
    }
    bool frozen() const noexcept { return freezeScene >= 0; }
    bool valid() const noexcept {
        for (const float level : send) if (!std::isfinite(level) || level < 0 || level > 1) return false;
        return ((output >= -1 && output < maxBuses) || isHardwareTrackOutput(output)) && freezeScene >= -1 && freezeScene < maxSessionScenes && instrument >= 0 && instrument <= 1 && preset >= 0 && preset < presetCount && std::isfinite(gain) && gain >= 0 && gain <= 2
            && std::isfinite(pan) && pan >= -1 && pan <= 1
            && std::isfinite(stereoWidth) && stereoWidth >= 0 && stereoWidth <= 2 && splitPan.valid()
            && std::isfinite(delayMs) && delayMs >= -maxTrackDelayMs && delayMs <= maxTrackDelayMs
            && (crossfade == CrossfadeSide::off || crossfade == CrossfadeSide::a || crossfade == CrossfadeSide::b)
            && validTrackInput(input, stereoInput, maxTrackInputs) && monitor >= 0 && monitor <= 2
            && drum.valid() && strings.valid() && midiOut.channel >= 1 && midiOut.channel <= 16
            && std::isfinite(midiOut.offsetMs) && midiOut.offsetMs >= -5000.0 && midiOut.offsetMs <= 5000.0
            && midiOut.deviceName.length() <= 255 && (midiOut.deviceIdentifier.isEmpty() || midiOut.valid())
            && midiInputSource >= -1 && midiInputSource < 16 && midiInputChannel >= 0 && midiInputChannel <= 16
            && auxInput.valid() && midiFx.valid() && vca >= -1 && vca < maxVcas
            && (!usesCustomPatch || user_synth::validLive(preset, customPatch)) && (!groove || groove->valid())
            && (!follow || std::all_of(follow->begin(), follow->end(), [](const timeline::SongChord& c) {
                return timeline::validChordRoot(c.root) && timeline::validChordQuality(c.quality) && c.shape.valid() && c.start >= 0 && c.end > c.start; }));
    }
    // Whether the track plays its input now.
    bool monitoring() const noexcept {
        return monitor == static_cast<int>(InputMonitor::always) || (monitor == static_cast<int>(InputMonitor::automatic) && armed);
    }
};

static_assert(std::atomic<float>::is_always_lock_free, "Track audio controls require lock-free floats");
static_assert(std::atomic<int>::is_always_lock_free, "Track audio controls require lock-free integers");
static_assert(std::atomic<char>::is_always_lock_free, "Track audio device identifiers require lock-free bytes");

// Drum settings (tune, decay, punch, noise, tone) and string settings (position, brightness, ring, stiffness, pressure,
// speed) as one atomic each, so the GUI can change them while the audio thread reads them once per block.
struct SoundControls {
    std::array<std::atomic<float>, 5> drumValues{};
    std::array<std::atomic<float>, 6> stringValues{};
    SoundControls() noexcept { set({}, {}); }
    void set(const DrumSettings& d, const StringSettings& g) noexcept {
        drumValues[0].store(d.tune); drumValues[1].store(d.decay); drumValues[2].store(d.punch); drumValues[3].store(d.noise); drumValues[4].store(d.tone);
        stringValues[0].store(g.position); stringValues[1].store(g.brightness); stringValues[2].store(g.ring);
        stringValues[3].store(g.stiffness); stringValues[4].store(g.pressure); stringValues[5].store(g.speed);
    }
    DrumSettings drum() const noexcept {
        return {drumValues[0].load(), drumValues[1].load(), drumValues[2].load(), drumValues[3].load(), drumValues[4].load()};
    }
    StringSettings strings() const noexcept {
        return {stringValues[0].load(), stringValues[1].load(), stringValues[2].load(), stringValues[3].load(), stringValues[4].load(), stringValues[5].load()};
    }
    // A preset with these settings applied; a copy on the stack, so the audio thread may call it.
    Patch applied(const Patch& preset) const noexcept { return strings().applied(drum().applied(preset)); }
};

struct TrackControls {
    // PARITY-15: a user patch for the track's synth (the message thread publishes). On the heap, made with the engine,
    // so an engine built on a test's stack does not grow by three patches a track.
    std::unique_ptr<user_synth::LivePatchSlot> customPatch = std::make_unique<user_synth::LivePatchSlot>();
    std::atomic<CrossfadeSide> crossfadeSide{CrossfadeSide::off};
    std::atomic<int> preset{0}, instrument{0}, input{0}, monitor{0}, freezeScene{-1}, output{-1}, midiInputSource{-1}, midiInputChannel{0}, vca{-1};
    std::atomic<float> gain{1.0f}, pan{0.0f}, peak{0.0f}, stereoWidth{1.0f}, delayMs{0.0f};
    std::atomic<bool> invertPolarity{false};
    std::atomic<float> splitLeft{-1.0f}, splitRight{1.0f};
    std::atomic<bool> splitPanEnabled{false};
    std::atomic<float> load{0.0f};   // REQ-17: share of a block the track's plugins take (see TrackLoad.h)
    std::atomic<float> inputPeak{0.0f};   // loudest input sample since the GUI last read it (armed or monitoring tracks)
    std::atomic<bool> mute{false}, solo{false}, armed{false}, stereoInput{false};
    std::array<std::atomic<float>, maxReturns> send{};
    std::array<std::atomic<bool>, maxReturns> sendPre{};
    SoundControls sound;   // the track's drum and string settings
    static constexpr std::size_t midiDeviceCapacity = 256;
    std::array<std::atomic<char>, midiDeviceCapacity> midiDeviceIdentifier{}, midiDeviceName{};
    std::atomic<int> midiChannel{1};
    std::atomic<bool> midiOutputActive{false}, midiSendClock{false}, midiSendProgramChange{true}, midiSendTimecode{false};
    std::atomic<float> midiOffsetMs{0.0f};
    TrackSettings snapshot() const noexcept {
        TrackSettings s{preset.load(), gain.load(), pan.load(), mute.load(), solo.load(), instrument.load(),
                        armed.load(), input.load(), stereoInput.load(), monitor.load()};
        for (std::size_t r = 0; r < s.send.size(); ++r) { s.send[r] = send[r].load(); s.sendPre[r] = sendPre[r].load(); }
        s.freezeScene = freezeScene.load();
        s.output = output.load();
        s.vca = vca.load(std::memory_order_relaxed);
        s.stereoWidth = stereoWidth.load(std::memory_order_relaxed);
        s.invertPolarity = invertPolarity.load(std::memory_order_relaxed);
        s.splitPan = {splitLeft.load(std::memory_order_relaxed), splitRight.load(std::memory_order_relaxed),
                      splitPanEnabled.load(std::memory_order_relaxed)};
        s.delayMs = delayMs.load(std::memory_order_relaxed);
        s.crossfade = crossfadeSide.load(std::memory_order_relaxed);
        s.midiInputSource = midiInputSource.load(std::memory_order_relaxed);
        s.midiInputChannel = midiInputChannel.load(std::memory_order_relaxed);
        // Audio callback snapshots copy only lock-free scalar routing state. The
        // persistent JUCE strings are read and written on the message thread.
        s.midiOut.deviceIdentifier.clear();
        s.midiOut.deviceName.clear();
        s.midiOut.channel = midiChannel.load(std::memory_order_relaxed);
        s.midiOut.sendClock = midiSendClock.load(std::memory_order_relaxed);
        s.midiOut.sendProgramChange = midiSendProgramChange.load(std::memory_order_relaxed);
        s.midiOut.sendTimecode = midiSendTimecode.load(std::memory_order_relaxed);
        s.midiOut.offsetMs = midiOffsetMs.load(std::memory_order_relaxed);
        s.drum = sound.drum(); s.strings = sound.strings();
        return s;
    }
    void set(const TrackSettings& s) noexcept {
        freezeScene.store(s.freezeScene); output.store(s.output); vca.store(s.vca, std::memory_order_relaxed);
        midiInputSource.store(s.midiInputSource, std::memory_order_relaxed);
        midiInputChannel.store(s.midiInputChannel, std::memory_order_relaxed);
        setMidiOutput(s.midiOut);
        preset.store(s.preset); gain.store(s.gain); pan.store(s.pan);
        stereoWidth.store(s.stereoWidth, std::memory_order_relaxed);
        invertPolarity.store(s.invertPolarity, std::memory_order_relaxed);
        setSplitPan(s.splitPan);
        delayMs.store(s.delayMs, std::memory_order_relaxed);
        crossfadeSide.store(s.crossfade, std::memory_order_relaxed);
        mute.store(s.mute); solo.store(s.solo); instrument.store(s.instrument);
        armed.store(s.armed); input.store(s.input); stereoInput.store(s.stereoInput); monitor.store(s.monitor);
        for (std::size_t r = 0; r < s.send.size(); ++r) { send[r].store(s.send[r]); sendPre[r].store(s.sendPre[r]); }
        setSound(s.drum, s.strings);
        if (s.usesCustomPatch) customPatch->publish(s.customPatch); else customPatch->clear();
    }
    void setSplitPan(const SplitPanSettings& settings) noexcept {
        splitLeft.store(settings.left, std::memory_order_relaxed);
        splitRight.store(settings.right, std::memory_order_relaxed);
        splitPanEnabled.store(settings.enabled, std::memory_order_relaxed);
    }
    // Message-thread update; the audio callback consumes only the atomic fields.
    void setMidiOutput(const MidiOutputTarget& target) noexcept {
        const auto identifier = target.deviceIdentifier.toStdString();
        const auto name = target.deviceName.toStdString();
        for (std::size_t i = 0; i < midiDeviceCapacity; ++i) {
            midiDeviceIdentifier[i].store(i < identifier.size() ? identifier[i] : '\0', std::memory_order_relaxed);
            midiDeviceName[i].store(i < name.size() ? name[i] : '\0', std::memory_order_relaxed);
        }
        midiChannel.store(target.channel, std::memory_order_relaxed);
        midiSendClock.store(target.sendClock, std::memory_order_relaxed);
        midiSendProgramChange.store(target.sendProgramChange, std::memory_order_relaxed);
        midiSendTimecode.store(target.sendTimecode, std::memory_order_relaxed);
        midiOffsetMs.store(static_cast<float>(target.offsetMs), std::memory_order_relaxed);
        midiOutputActive.store(target.valid(), std::memory_order_release);
    }
    void setSound(const DrumSettings& d, const StringSettings& g) noexcept { sound.set(d, g); }
};

// A return track's own strip: level (0..2, like a track fader), pan and mute. Track solo never
// silences a return, so a soloed track is still heard through its sends.
struct ReturnSettings {
    float gain{1.0f}, pan{};
    bool mute{};
    bool operator==(const ReturnSettings&) const = default;
    bool valid() const noexcept { return std::isfinite(gain) && gain >= 0 && gain <= 2 && std::isfinite(pan) && pan >= -1 && pan <= 1; }
    // The same balance law and fader range as a track, so the same mixer runs it.
    TrackSettings asTrack() const noexcept { TrackSettings t; t.gain = gain; t.pan = pan; t.mute = mute; return t; }
};

struct ReturnControls {
    std::atomic<float> gain{1.0f}, pan{0.0f}, peak{0.0f};
    std::atomic<bool> mute{false};
    std::atomic<bool> active{false};   // the return exists; a slot not in use is skipped and stays silent
    ReturnSettings snapshot() const noexcept { return {gain.load(), pan.load(), mute.load()}; }
    void set(const ReturnSettings& s) noexcept { gain.store(s.gain); pan.store(s.pan); mute.store(s.mute); }
};

// A group bus's strip: level (0..2), pan, mute and solo. Tracks whose output is the bus are summed
// into it after their faders; it runs its FX rack and goes on to the master.
struct BusSettings {
    float gain{1.0f}, pan{};
    bool mute{}, solo{};
    int output{-1};   // where the bus goes: the master (-1) or another bus slot (ROADMAP 7.2); BusRouting.h guards loops
    int vca{-1};      // the VCA fader this bus follows (format 87), or -1
    bool operator==(const BusSettings&) const = default;
    bool valid() const noexcept { return std::isfinite(gain) && gain >= 0 && gain <= 2 && std::isfinite(pan) && pan >= -1 && pan <= 1
                                      && output >= -1 && output < maxBuses && vca >= -1 && vca < maxVcas; }
    TrackSettings asTrack() const noexcept { TrackSettings t; t.gain = gain; t.pan = pan; t.mute = mute; t.solo = solo; return t; }
};

struct BusControls {
    std::atomic<float> gain{1.0f}, pan{0.0f}, peak{0.0f};
    std::atomic<bool> mute{false}, solo{false};
    std::atomic<int> vca{-1};
    std::atomic<bool> active{false};   // the bus exists; a track routed to a missing bus plays through the master
    // The bus's destination lives in PluginRuntime (setBusOutput), where the alignment that depends on it is.
    BusSettings snapshot() const noexcept { return {gain.load(), pan.load(), mute.load(), solo.load(), -1, vca.load(std::memory_order_relaxed)}; }
    void set(const BusSettings& s) noexcept { gain.store(s.gain); pan.store(s.pan); mute.store(s.mute); solo.store(s.solo); vca.store(s.vca, std::memory_order_relaxed); }
};

// A VCA fader (ROADMAP 7.2): no audio of its own. Its level multiplies, and its mute silences, the fader of every track
// and bus assigned to it (TrackSettings::vca, BusSettings::vca); the members' own faders, pan, sends and solo are untouched,
// so relative balances are kept. All maxVcas exist in every project, named VCA 1 to VCA 8.
struct VcaSettings {
    float gain{1.0f};
    bool mute{};
    bool operator==(const VcaSettings&) const = default;
    bool valid() const noexcept { return std::isfinite(gain) && gain >= 0 && gain <= 2; }
};
struct VcaControls {
    std::atomic<float> gain{1.0f};
    std::atomic<bool> mute{false};
    VcaSettings snapshot() const noexcept { return {gain.load(std::memory_order_relaxed), mute.load(std::memory_order_relaxed)}; }
    void set(const VcaSettings& s) noexcept { gain.store(s.gain, std::memory_order_relaxed); mute.store(s.mute, std::memory_order_relaxed); }
};
// A member's fader once its VCA is applied; `vcas` is a block's snapshot of every VCA. Not in use (-1): unchanged.
inline void applyVca(const VcaSettings& v, float& gain, bool& mute) noexcept { gain *= v.gain; mute = mute || v.mute; }
inline void applyVca(const std::array<VcaSettings, maxVcas>& vcas, int vca, float& gain, bool& mute) noexcept {
    if (vca >= 0 && vca < maxVcas) applyVca(vcas[static_cast<std::size_t>(vca)], gain, mute);
}

// Who solo leaves audible once tracks and buses can both be soloed. Soloing a track keeps the
// bus it feeds audible; soloing a bus keeps every track that feeds it audible. Returns are
// never silenced by solo. Outputs passed here are already resolved (-1 for the master).
struct SoloState {
    bool any{};
    std::array<bool, maxBuses> busSoloed{}, fedBySoloedTrack{};
    void addTrack(int output, bool solo) noexcept {
        if (!solo) return;
        any = true;
        if (output >= 0 && output < maxBuses) fedBySoloedTrack[static_cast<std::size_t>(output)] = true;
    }
    void addBus(int bus, bool solo) noexcept {
        if (!solo || bus < 0 || bus >= maxBuses) return;
        any = true; busSoloed[static_cast<std::size_t>(bus)] = true;
    }
    bool trackHeard(int output, bool solo) const noexcept {
        return !any || solo || (output >= 0 && output < maxBuses && busSoloed[static_cast<std::size_t>(output)]);
    }
    bool busHeard(int bus, bool solo) const noexcept {
        return !any || solo || (bus >= 0 && bus < maxBuses && (fedBySoloedTrack[static_cast<std::size_t>(bus)] || busSoloed[static_cast<std::size_t>(bus)]));
    }
    // Once buses can feed buses (ROADMAP 7.2): soloing a track or bus keeps every bus downstream of it
    // audible, and soloing a bus keeps every bus that feeds it, and their tracks, audible. Call after
    // every addTrack and addBus.
    void resolveNesting(const std::array<int, maxBuses>& busOutputs) noexcept {
        if (!any) return;
        for (std::size_t b = 0; b < busSoloed.size(); ++b) if (busSoloed[b]) fedBySoloedTrack[b] = true;
        bus_routing::markDownstream(busOutputs, fedBySoloedTrack);
        bus_routing::markUpstream(busOutputs, busSoloed);
    }
};

// One send's level, glided over 5 ms like the fader, so turning a send knob (or muting the
// track) never clicks. Audio thread only.
class SendRamp {
public:
    void prepare(double sampleRate) noexcept {
        coefficient = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * 0.005)));
        level = target = 0.0f;   // as new: nothing is left from earlier playback
        started = false;
    }
    // Like the fader, the first setting after prepare() is where the send starts; later ones glide.
    void setTarget(float value) noexcept {
        target = std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
        if (!started) { level = target; started = true; }
    }
    float next() noexcept {
        level += coefficient * (target - level);
        if (std::abs(level - target) < 1.0e-7f) level = target;
        return level;
    }
    // Automation is already a sample-position curve. Keep its last value so
    // disabling Read or leaving Song glides back to the untouched manual target.
    float automated(float value) noexcept {
        level = std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) : 0.0f;
        return level;
    }
    // Off and finished gliding: next() would return 0 until the target changes.
    bool idle() const noexcept { return level == 0.0f && target == 0.0f; }
private:
    float level{}, target{}, coefficient{1};
    bool started{};
};

// Whole-mix level, applied after the master FX chain. 0..4 is silence to +12 dB;
// the headroom above the track faders (+6 dB) lets a quiet mix be brought up
// without touching every track.
inline constexpr float maxMasterGain = 4.0f;
inline bool validMasterGain(float gain) noexcept { return std::isfinite(gain) && gain >= 0.0f && gain <= maxMasterGain; }
inline float sanitizedMasterGain(float gain) noexcept { return std::isfinite(gain) ? std::clamp(gain, 0.0f, maxMasterGain) : 0.0f; }

struct MasterControls {
    std::atomic<float> gain{1.0f};
    // Output level before the soft clipper, so values above 1.0 show that it is working.
    std::atomic<float> peak{0.0f};
};

// Final output stage. Untouched below -2 dBFS (0.8); above that it bends smoothly
// toward full scale instead of hard-clipping, so a hot mix distorts gently and
// the output can never exceed +/-1. The curve is continuous with slope 1 at the knee.
inline float softLimit(float x) noexcept {
    constexpr float knee = 0.8f;
    const float magnitude = std::abs(x);
    if (magnitude <= knee) return x;
    const float shaped = std::min(1.0f, knee + (1.0f - knee) * std::tanh((magnitude - knee) / (1.0f - knee)));
    return x < 0.0f ? -shaped : shaped;
}

// Audio-thread-owned stereo utilities, balance and gain. Neutral controls preserve the signal.
class TrackMixer {
public:
    // Message/prepare thread: sizes the delay line for the longest delay a track can be given (its own plus the
    // hold-back a negative delay on another track causes). The audio thread never allocates.
    void prepare(double sampleRate, bool withDelay = false) {
        coefficient = static_cast<float>(1.0 - std::exp(-1.0 / (sampleRate * 0.005)));
        left = right = 1.0f;
        stereoInitialized = false;
        if (!withDelay) { delayLeft.clear(); delayRight.clear(); delayMask = delayWrite = 0; delaySamples = 0; return; }
        const auto needed = static_cast<std::size_t>(std::max(1.0, 2.0 * maxTrackDelayMs * 0.001 * sampleRate)) + 4u;
        std::size_t size = 1024;
        while (size < needed) size *= 2;
        delayLeft.assign(size, 0.0f); delayRight.assign(size, 0.0f);
        delayMask = size - 1; delayWrite = 0; delaySamples = 0;
    }
    // Samples this track plays late. Audio thread, once per block. Going from none to some clears the line so the
    // audio it held while the track was skipped as silent does not come back.
    void setDelay(int samples) noexcept {
        const int limit = static_cast<int>(delayMask);
        samples = std::clamp(samples, 0, limit);
        if (samples == delaySamples) return;
        if (delaySamples == 0) { std::fill(delayLeft.begin(), delayLeft.end(), 0.0f); std::fill(delayRight.begin(), delayRight.end(), 0.0f); }
        delaySamples = samples;
    }
    void setTarget(const TrackSettings& s, bool anySolo) noexcept {
        const float gain = std::isfinite(s.gain) ? std::clamp(s.gain, 0.0f, 2.0f) : 0.0f;
        const float pan = std::isfinite(s.pan) ? std::clamp(s.pan, -1.0f, 1.0f) : 0.0f;
        const float level = s.mute || (anySolo && !s.solo) ? 0.0f : gain;
        targetLeft = level * (pan > 0 ? 1.0f - pan : 1.0f);
        targetRight = level * (pan < 0 ? 1.0f + pan : 1.0f);
        targetWidth = std::isfinite(s.stereoWidth) ? std::clamp(s.stereoWidth, 0.0f, 2.0f) : 1.0f;
        targetPolarity = s.invertPolarity ? -1.0f : 1.0f;
        const bool split = s.splitPan.enabled && s.splitPan.valid();
        targetLeftToRight = split ? (s.splitPan.left + 1.0f) * 0.5f : 0.0f;
        targetRightToLeft = split ? (1.0f - s.splitPan.right) * 0.5f : 0.0f;
        // The first settings after prepare() are where the track starts, not a move to glide to. A glide from unity
        // lands on different samples of the audio when delay compensation shifts it, as a frozen render does not.
        if (!stereoInitialized) {
            left = targetLeft;
            right = targetRight;
            width = targetWidth;
            polarity = targetPolarity;
            leftToRight = targetLeftToRight;
            rightToLeft = targetRightToLeft;
            stereoInitialized = true;
        }
    }
    // Automation already supplies the sample's exact interpolated value. Do not
    // pass it through the manual fader's 5 ms smoothing ramp.
    void processAutomated(float& l, float& r, const TrackSettings& settings, bool anySolo) noexcept {
        setTarget(settings, anySolo);
        left = targetLeft; right = targetRight;
        processStereo(l, r);
        l *= left; r *= right;
        delayFrame(l, r);
    }
    // Silent tracks can skip per-sample processing when all controls have reached their targets.
    bool settled() const noexcept {
        return delaySamples == 0 && left == targetLeft && right == targetRight && width == targetWidth && polarity == targetPolarity
            && leftToRight == targetLeftToRight && rightToLeft == targetRightToLeft;
    }
    void process(float& l, float& r) noexcept {
        left += coefficient * (targetLeft - left);
        right += coefficient * (targetRight - right);
        if (std::abs(left - targetLeft) < 1.0e-7f) left = targetLeft;
        if (std::abs(right - targetRight) < 1.0e-7f) right = targetRight;
        processStereo(l, r);
        l *= left; r *= right;
        delayFrame(l, r);
    }
private:
    void delayFrame(float& l, float& r) noexcept {
        if (delayLeft.empty()) return;
        delayLeft[delayWrite] = l; delayRight[delayWrite] = r;
        if (delaySamples > 0) {
            const auto at = (delayWrite - static_cast<std::size_t>(delaySamples)) & delayMask;
            l = delayLeft[at]; r = delayRight[at];
        }
        delayWrite = (delayWrite + 1) & delayMask;
    }
    std::vector<float> delayLeft, delayRight;
    std::size_t delayMask{}, delayWrite{};
    int delaySamples{};
    void glide(float& value, float target) const noexcept {
        if (value == target) return;
        value += coefficient * (target - value);
        if (std::abs(value - target) < 1.0e-5f) value = target;
    }

    void processStereo(float& l, float& r) noexcept {
        glide(width, targetWidth);
        glide(polarity, targetPolarity);
        glide(leftToRight, targetLeftToRight);
        glide(rightToLeft, targetRightToLeft);
        if (width != 1.0f) {
            const float mid = 0.5f * l + 0.5f * r;
            const float side = (0.5f * l - 0.5f * r) * width;
            l = mid + side;
            r = mid - side;
        }
        if (leftToRight != 0.0f || rightToLeft != 0.0f) {
            // Each input is distributed between the two outputs with unity total gain.
            const float mixedLeft = (1.0f - leftToRight) * l + rightToLeft * r;
            r = leftToRight * l + (1.0f - rightToLeft) * r;
            l = mixedLeft;
        }
        l *= polarity;
        r *= polarity;
    }
    float left{1}, right{1}, targetLeft{1}, targetRight{1}, coefficient{1};
    float width{1}, targetWidth{1}, polarity{1}, targetPolarity{1};
    float leftToRight{}, targetLeftToRight{}, rightToLeft{}, targetRightToLeft{};
    bool stereoInitialized{};
};
} // namespace alien
