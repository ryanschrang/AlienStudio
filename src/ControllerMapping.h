#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// P0 WS-3 (control surfaces), part 1: what a MIDI control is bound to. The project keeps a bounded table of
// mappings, each a MIDI channel and CC number bound to one target. The table is document state (saved, undone);
// the audio thread only sees which CCs are mapped (MidiControllerMappings), and a message-thread dispatcher
// (ControllerDispatcher) turns each move into the matching edit.
namespace alien::controller_map {

// Appended only: the number is saved. Scene, stop-all, play and stop fire on a press (a value of 64 or more after
// one below); mute and solo toggle on a press; volume, pan, send and a rack macro (part 2, format 68) follow the
// control's value, and so does a plugin parameter (part 3, format 69), which is set in the loaded plugin as its own
// window would set it. A clip (part 4, format 72) launches one Session clip, on a press like a scene. The Session
// crossfader (T2-05) follows a continuous control like pan: 0 is side A, 64 centre, 127 side B.
enum class Kind : int { scene = 0, stopAll = 1, play = 2, stop = 3, trackVolume = 4, trackPan = 5, trackMute = 6, trackSolo = 7, send = 8, macro = 9,
                        pluginParameter = 10, clip = 11, crossfader = 12,
                        synth = 13 };   // PARITY-15: a setting of a Session track's built-in synth
inline constexpr int kindCount = 14;
inline constexpr int macroCount = 8;   // a rack's macros (rackMacroCount)
inline constexpr bool validKind(Kind k) noexcept { return static_cast<int>(k) >= 0 && static_cast<int>(k) < kindCount; }
inline constexpr bool needsTrack(Kind k) noexcept { return k == Kind::trackVolume || k == Kind::trackPan || k == Kind::trackMute || k == Kind::trackSolo || k == Kind::send || k == Kind::macro || k == Kind::clip || k == Kind::synth; }
inline constexpr bool continuous(Kind k) noexcept { return k == Kind::trackVolume || k == Kind::trackPan || k == Kind::send || k == Kind::macro || k == Kind::pluginParameter || k == Kind::crossfader || k == Kind::synth; }
// The targets that take a slot: a scene's number (a scene, or a clip's), a send's return, a macro's number.
inline constexpr bool takesSlot(Kind k) noexcept { return k == Kind::scene || k == Kind::send || k == Kind::macro || k == Kind::clip; }
inline const char* kindName(Kind k) noexcept {
    switch (k) {
    case Kind::scene: return "scene"; case Kind::stopAll: return "stopAll"; case Kind::play: return "play"; case Kind::stop: return "stop";
    case Kind::trackVolume: return "volume"; case Kind::trackPan: return "pan"; case Kind::trackMute: return "mute";
    case Kind::trackSolo: return "solo"; case Kind::send: return "send"; case Kind::macro: return "macro";
    case Kind::pluginParameter: return "parameter"; case Kind::clip: return "clip"; case Kind::crossfader: return "crossfader";
    case Kind::synth: return "synth";
    }
    return "";
}
template <class Text> std::optional<Kind> kindNamed(const Text& name) {
    for (int k = 0; k < kindCount; ++k) if (name == kindName(static_cast<Kind>(k))) return static_cast<Kind>(k);
    return std::nullopt;
}

// `track` is the track's universal identity (TrackRegistry), so a mapping follows its track when tracks move, and a
// deleted track's mapping stays in the table and moves nothing. `slot` is the scene for a scene or clip target, the return
// slot for a send and the macro (0 to 7) of the track's rack for a macro; otherwise -1. A plugin parameter is named
// by the plugin's persistent instance identity and the parameter's ID (as its automation lane is), wherever the
// plugin is loaded. A synth setting is named by its patch key in `parameterId`. Otherwise both are empty.
struct Target {
    Kind kind{Kind::scene};
    std::uint64_t track{};
    int slot{-1};
    std::uint64_t instance{};
    std::string parameterId;
    bool operator==(const Target&) const = default;
};
// What the control sends (part 5, format 73): a CC, or a note (a pad or key). A note presses; it never moves a
// continuous target. Both share one code space: a CC's code is channel * 128 + CC, a note's is noteCodeBase more.
enum class Source : int { cc = 0, note = 1 };
inline const char* sourceName(Source s) noexcept { return s == Source::note ? "note" : "cc"; }
template <class Text> std::optional<Source> sourceNamed(const Text& name) {
    if (name == "cc") return Source::cc;
    if (name == "note") return Source::note;
    return std::nullopt;
}
inline constexpr int noteCodeBase = 16 * 128;
enum class ControlMode { absolute7, absolute14, relativeTwosComplement, relativeBinaryOffset, relativeSignMagnitude };
inline constexpr const char* controlModeNames[] = {"absolute7", "absolute14", "relativeTwosComplement", "relativeBinaryOffset", "relativeSignMagnitude"};
inline constexpr int controlModeCount = static_cast<int>(sizeof(controlModeNames) / sizeof(controlModeNames[0]));
inline constexpr const char* controlModeName(ControlMode mode) noexcept {
    const int index = static_cast<int>(mode);
    return index >= 0 && index < controlModeCount ? controlModeNames[index] : "";
}
template <class Text> std::optional<ControlMode> controlModeNamed(const Text& name) {
    for (int mode = 0; mode < controlModeCount; ++mode)
        if (name == controlModeNames[mode]) return static_cast<ControlMode>(mode);
    return std::nullopt;
}
inline constexpr bool relative(ControlMode mode) noexcept {
    return mode == ControlMode::relativeTwosComplement || mode == ControlMode::relativeBinaryOffset
        || mode == ControlMode::relativeSignMagnitude;
}
struct ControlOptions {
    ControlMode mode{ControlMode::absolute7};
    double minimum{};
    double maximum{1.0};
    bool inverted{};
    bool pickup{};
    bool operator==(const ControlOptions&) const = default;
};
struct Mapping {
    int channel{};      // 0 to 15
    int controller{};   // CC 0 to 127, or the note number (0 to 127) for a note source
    Target target;
    Source source{Source::cc};
    ControlOptions options;
    bool operator==(const Mapping&) const = default;
    int code() const noexcept { return (source == Source::note ? noteCodeBase : 0) + channel * 128 + controller; }
};
inline constexpr std::size_t maxMappings = 128;
inline constexpr int codeCount = 2 * noteCodeBase;
inline constexpr bool validControl(int channel, int controller) noexcept { return channel >= 0 && channel < 16 && controller >= 0 && controller < 128; }

// The checks a saved or commanded mapping must pass whatever the project holds; whether its track, scene or return
// still exists is checked when it fires, so a stale mapping is kept and ignored rather than failing the file.
inline bool validParameter(std::uint64_t instance, const std::string& id) noexcept {
    return instance != 0 && !id.empty() && id.size() <= 1024 && id.find('\0') == std::string::npos;
}
inline bool validTarget(const Target& t, int maxScenes, int maxReturnSlots) noexcept {
    if (!validKind(t.kind)) return false;
    if (t.kind == Kind::pluginParameter) return t.track == 0 && t.slot == -1 && validParameter(t.instance, t.parameterId);
    if (t.kind == Kind::synth) return t.track != 0 && t.slot == -1 && t.instance == 0 && !t.parameterId.empty() && t.parameterId.size() <= 64;
    if (t.instance != 0 || !t.parameterId.empty()) return false;
    if (t.kind == Kind::scene) return t.track == 0 && t.slot >= 0 && t.slot < maxScenes;
    if (t.kind == Kind::clip) return t.track != 0 && t.slot >= 0 && t.slot < maxScenes;
    if (t.kind == Kind::send) return t.track != 0 && t.slot >= 0 && t.slot < maxReturnSlots;
    if (t.kind == Kind::macro) return t.track != 0 && t.slot >= 0 && t.slot < macroCount;
    if (t.kind == Kind::crossfader) return t.track == 0 && t.slot == -1;
    if (needsTrack(t.kind)) return t.track != 0 && t.slot == -1;
    return t.track == 0 && t.slot == -1;
}
inline bool validOptions(const Mapping& mapping) noexcept {
    const auto& options = mapping.options;
    if (options == ControlOptions{}) return true;
    const auto mode = static_cast<int>(options.mode);
    return continuous(mapping.target.kind) && mapping.source == Source::cc
        && mode >= 0 && mode < controlModeCount && options.minimum >= 0.0 && options.maximum <= 1.0
        && options.minimum <= options.maximum && (!options.pickup || !relative(options.mode))
        && (options.mode != ControlMode::absolute14 || mapping.controller < 32);
}
inline constexpr int highResolutionOffset = 32;
inline bool overlaps(const Mapping& a, const Mapping& b) noexcept {
    return a.code() == b.code()
        || (a.options.mode == ControlMode::absolute14 && a.code() + highResolutionOffset == b.code())
        || (b.options.mode == ControlMode::absolute14 && b.code() + highResolutionOffset == a.code());
}
// One mapping per control (a CC and a note of one number are two controls) and one control per target.
inline bool validTable(const std::vector<Mapping>& table, int maxScenes, int maxReturnSlots) {
    if (table.size() > maxMappings) return false;
    for (std::size_t i = 0; i < table.size(); ++i) {
        const auto& m = table[i];
        if (!validControl(m.channel, m.controller) || !validTarget(m.target, maxScenes, maxReturnSlots)) return false;
        if ((m.source != Source::cc && m.source != Source::note) || !validOptions(m)
            || (m.source == Source::note && continuous(m.target.kind))) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (overlaps(table[j], m) || table[j].target == m.target) return false;
    }
    return true;
}
// Binding replaces whatever the control did and whatever control the target had, so learning never leaves two.
inline void bind(std::vector<Mapping>& table, const Mapping& mapping) {
    std::erase_if(table, [&](const Mapping& m) { return m.code() == mapping.code() || m.target == mapping.target; });
    table.push_back(mapping);
}
inline const Mapping* mappingFor(const std::vector<Mapping>& table, int code) noexcept {
    for (const auto& m : table) if (m.code() == code) return &m;
    return nullptr;
}
inline const Mapping* mappingFor(const std::vector<Mapping>& table, const Target& target) noexcept {
    for (const auto& m : table) if (m.target == target) return &m;
    return nullptr;
}

// A control's value (0 to 127) as the target's value. Volume follows the MIDI volume convention: 100 is unity, the
// value squared, up to the mixer's limit of 2. Pan centres at 64. A send is linear, 0 to 1.
inline double volumeGain(int value) noexcept { const double v = std::clamp(value, 0, 127) / 100.0; return std::min(2.0, v * v); }
inline double panValue(int value) noexcept {
    const int v = std::clamp(value, 0, 127);
    return v <= 64 ? (v - 64) / 64.0 : (v - 64) / 63.0;
}
inline double sendLevel(int value) noexcept { return std::clamp(value, 0, 127) / 127.0; }
inline double macroValue(int value) noexcept { return std::clamp(value, 0, 127) / 127.0; }
inline int relativeDelta(ControlMode mode, int value) noexcept {
    switch (mode) {
    case ControlMode::relativeTwosComplement: return value < 64 ? value : value - 128;
    case ControlMode::relativeBinaryOffset: return value - 64;
    case ControlMode::relativeSignMagnitude: return value < 64 ? value : 64 - value;
    default: return 0;
    }
}
inline float parameterValue(const ControlOptions& options, int value, float current) noexcept {
    const double span = options.maximum - options.minimum;
    if (relative(options.mode)) {
        const int delta = relativeDelta(options.mode, value);
        if (delta == 0) return current;
        const double direction = options.inverted ? -1.0 : 1.0;
        return static_cast<float>(std::clamp(current + direction * delta * span / 127.0,
                                             options.minimum, options.maximum));
    }
    const int last = options.mode == ControlMode::absolute14 ? 16383 : 127;
    const int position = std::clamp(value, 0, last);
    return static_cast<float>(options.minimum + (options.inverted ? last - position : position) * span / last);
}
// Downstream dispatcher values use the normalized range of each DAW control. Keep the original MIDI
// volume and pan laws for unscaled 7-bit mappings, including when pickup alone is enabled.
inline float continuousValue(Kind kind, const ControlOptions& options, int value, float current) noexcept {
    if (options.mode == ControlMode::absolute7 && options.minimum == 0.0 && options.maximum == 1.0 && !options.inverted) {
        if (kind == Kind::trackVolume) return static_cast<float>(volumeGain(value) * 0.5);
        if (kind == Kind::trackPan || kind == Kind::crossfader) return static_cast<float>((panValue(value) + 1.0) * 0.5);
    }
    return parameterValue(options, value, current);
}

struct PickupState {
    std::optional<float> physical, applied;
    std::uint64_t token{};

    bool accepts(std::uint64_t identity, float value, float current, float tolerance) noexcept {
        if (token != identity) {
            *this = {};
            token = identity;
        }
        if (applied && std::abs(current - *applied) > 1.0e-6f) applied.reset();
        const auto previous = physical;
        physical = value;
        return applied || std::abs(value - current) <= tolerance
            || (previous && current >= std::min(*previous, value) && current <= std::max(*previous, value));
    }
};

struct HighResolutionCc {
    std::optional<int> update(bool lowByte, int value) noexcept {
        (lowByte ? low : high) = value;
        if (high < 0 || low < 0) return std::nullopt;
        return high * 128 + low;
    }
private:
    int high{-1}, low{-1};
};
inline constexpr bool pressed(int value) noexcept { return value >= 64; }

} // namespace alien::controller_map
