#pragma once
// PARITY-19: the pure half of OSC remote control. An OSC message is checked against a short whitelist and
// turned into one plain Action; nothing here touches the network or the project, so it is tested without a socket.
//   /transport/play   /transport/stop                (a button: with one argument, only a value above 0 acts)
//   /tempo <number>                                   whole BPM 20 to 999, anything else is refused
//   /track/<n>/volume <0..1>   /track/<n>/pan <-1..1>   /track/<n>/mute <0|1>   /track/<n>/solo <0|1>
//                                                     n counts from 1
//   /master/volume <0..1>
// Clock sync (Sync: OSC): same play/stop/tempo addresses, plus /beat <quarter-note position>, and the
// /alien/transport/{play,stop,tempo,beat} aliases. parseClock refuses malformed packets the same way.
// Feedback (out) uses the same addresses for mute/solo/tempo, plus /transport/playing <0|1> for play state.
// A fader value 0..1 maps to gain 0..2 (0.5 is unity), the same as a MIDI-mapped fader. Out-of-range fader and pan
// values are clamped; NaN, infinity, the wrong argument count or type, an unknown or over-long address, and a track
// that does not exist are refused.
// Custom address maps (OscRemote.xml): a user address such as /fader1 can stand for one built-in address such as
// /track/1/volume. A mapped address is rewritten to its built-in address before parse/parseClock, so it is checked
// and refused exactly like the built-in one; the built-in addresses keep working.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace alien::osc_control {

enum class Kind { play, stop, tempo, trackVolume, trackPan, trackMute, trackSolo, masterVolume };
struct Action {
    Kind kind{Kind::play};
    int track{-1};       // zero-based Session track slot, -1 when the action has none
    double value{};      // gain 0..2, pan -1..1, bpm, or 1/0 for mute/solo
    bool operator==(const Action&) const = default;
};
// Clock messages when Sync: OSC is selected (published as SyncCommand on the message thread).
enum class ClockKind { start, stop, tempo, beat };
struct ClockAction {
    ClockKind kind{ClockKind::stop};
    double value{};      // bpm for tempo, quarter-note position for beat
    bool operator==(const ClockAction&) const = default;
};
// An OSC argument: only 32-bit int and float are accepted, so everything else arrives as numeric = false.
struct Argument { bool numeric{false}; double value{}; };

inline constexpr std::size_t maxAddressLength = 64;
inline constexpr int minTempo = 20, maxTempo = 999;
inline constexpr double maxBeatPosition = 1.0e9;

namespace detail {
inline std::optional<std::vector<std::string>> splitAddress(const std::string& address, const std::vector<Argument>& args) {
    if (address.empty() || address.size() > maxAddressLength || address.front() != '/' || args.size() > 1) return std::nullopt;
    for (const auto& a : args) if (!a.numeric || !std::isfinite(a.value)) return std::nullopt;
    std::vector<std::string> parts;
    for (std::size_t start = 1; start <= address.size();) {
        const auto end = address.find('/', start);
        parts.push_back(address.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    for (const auto& p : parts) if (p.empty()) return std::nullopt;
    return parts;
}
} // namespace detail

// One custom address and the built-in address it stands for.
struct AddressMapping {
    std::string from, to;
    bool operator==(const AddressMapping&) const = default;
};
using AddressMap = std::vector<AddressMapping>;
inline constexpr std::size_t maxMappings = 64;

// Why a mapping is refused (none when it is accepted).
enum class MappingError { none, badFrom, badTo, duplicateFrom, tooMany };

inline std::optional<ClockAction> parseClock(const std::string& address, const std::vector<Argument>& args);
inline std::optional<Action> parse(const std::string& address, const std::vector<Argument>& args, int trackCount);

// A user address: an OSC address of at most maxAddressLength characters, no empty part, and only letters, digits and
// - _ . in its parts (no OSC pattern characters such as * ? [ ] { }, which would match more than one address).
inline bool validCustomAddress(const std::string& address) {
    if (!detail::splitAddress(address, {})) return false;
    return std::all_of(address.begin(), address.end(), [](char c) {
        return c == '/' || c == '-' || c == '_' || c == '.' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    });
}
// A target is a built-in address that acts with some argument: a button, a tempo, a fader, or a track the largest
// project could have (a track number that does not exist when the message arrives is refused then, as always).
inline bool validTarget(const std::string& address) {
    constexpr int anyTrackCount = 9999;
    for (const double value : {1.0, 120.0})
        if (parse(address, {{true, value}}, anyTrackCount) || parseClock(address, {{true, value}})) return true;
    return false;
}
inline MappingError checkMapping(const AddressMap& existing, const AddressMapping& mapping) {
    if (!validCustomAddress(mapping.from) || validTarget(mapping.from)) return MappingError::badFrom;   // never shadow a built-in address
    if (!validTarget(mapping.to)) return MappingError::badTo;
    for (const auto& m : existing) if (m.from == mapping.from) return MappingError::duplicateFrom;
    if (existing.size() >= maxMappings) return MappingError::tooMany;
    return MappingError::none;
}
// The address a message is parsed as: its mapped built-in address, or itself.
inline const std::string& resolve(const AddressMap& map, const std::string& address) {
    for (const auto& m : map) if (m.from == address) return m.to;
    return address;
}
// The text form in Settings: one mapping per line, "<your address> <built-in address>", blank lines ignored.
// On a bad line, returns nothing and sets errorLine (counting from 1) and error.
inline std::optional<AddressMap> parseMapText(const std::string& text, int& errorLine, MappingError& error) {
    AddressMap map;
    errorLine = 0; error = MappingError::none;
    int lineNumber = 0;
    for (std::size_t start = 0; start <= text.size();) {
        const auto end = text.find('\n', start);
        auto line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        ++lineNumber;
        start = end == std::string::npos ? text.size() + 1 : end + 1;
        std::vector<std::string> words;
        for (std::size_t i = 0; i < line.size();) {
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r')) ++i;
            std::size_t j = i;
            while (j < line.size() && line[j] != ' ' && line[j] != '\t' && line[j] != '\r') ++j;
            if (j > i) words.push_back(line.substr(i, j - i));
            i = j;
        }
        if (words.empty()) continue;
        const AddressMapping mapping{words[0], words.size() > 1 ? words[1] : std::string{}};
        auto problem = words.size() != 2 ? (words.size() < 2 ? MappingError::badTo : MappingError::badFrom) : checkMapping(map, mapping);
        if (problem != MappingError::none) { errorLine = lineNumber; error = problem; return std::nullopt; }
        map.push_back(mapping);
    }
    return map;
}
inline std::string mapText(const AddressMap& map) {
    std::string text;
    for (const auto& m : map) text += m.from + " " + m.to + "\n";
    return text;
}

inline std::optional<ClockAction> parseClock(const std::string& address, const std::vector<Argument>& args) {
    const auto partsOpt = detail::splitAddress(address, args);
    if (!partsOpt) return std::nullopt;
    const auto& parts = *partsOpt;
    const bool hasValue = args.size() == 1;
    const double value = hasValue ? args[0].value : 0.0;

    auto tempo = [&]() -> std::optional<ClockAction> {
        if (!hasValue) return std::nullopt;
        const double bpm = std::round(value);
        if (bpm < minTempo || bpm > maxTempo) return std::nullopt;
        return ClockAction{ClockKind::tempo, bpm};
    };
    auto beat = [&]() -> std::optional<ClockAction> {
        if (!hasValue || value < 0.0 || value > maxBeatPosition) return std::nullopt;
        return ClockAction{ClockKind::beat, value};
    };
    auto transportButton = [&](ClockKind kind) -> std::optional<ClockAction> {
        if (hasValue && value <= 0.0) return std::nullopt;
        return ClockAction{kind, 0.0};
    };

    if (parts.size() == 2 && parts[0] == "transport") {
        if (parts[1] == "play") return transportButton(ClockKind::start);
        if (parts[1] == "stop") return transportButton(ClockKind::stop);
    }
    if (parts.size() == 1 && parts[0] == "tempo") return tempo();
    if (parts.size() == 1 && parts[0] == "beat") return beat();
    if (parts.size() == 3 && parts[0] == "alien" && parts[1] == "transport") {
        if (parts[2] == "play") return transportButton(ClockKind::start);
        if (parts[2] == "stop") return transportButton(ClockKind::stop);
        if (parts[2] == "tempo") return tempo();
        if (parts[2] == "beat") return beat();
    }
    return std::nullopt;
}

inline std::optional<Action> parse(const std::string& address, const std::vector<Argument>& args, int trackCount) {
    const auto partsOpt = detail::splitAddress(address, args);
    if (!partsOpt) return std::nullopt;
    const auto& parts = *partsOpt;
    const bool hasValue = args.size() == 1;
    const double value = hasValue ? args[0].value : 0.0;
    auto fader = [&](double v) { return std::clamp(v, 0.0, 1.0) * 2.0; };

    if (parts.size() == 2 && parts[0] == "transport" && (parts[1] == "play" || parts[1] == "stop")) {
        if (hasValue && value <= 0.0) return std::nullopt;   // a button release
        return Action{parts[1] == "play" ? Kind::play : Kind::stop, -1, 0.0};
    }
    if (parts.size() == 1 && parts[0] == "tempo") {
        if (!hasValue) return std::nullopt;
        const double bpm = std::round(value);
        if (bpm < minTempo || bpm > maxTempo) return std::nullopt;
        return Action{Kind::tempo, -1, bpm};
    }
    if (parts.size() == 2 && parts[0] == "master" && parts[1] == "volume" && hasValue) return Action{Kind::masterVolume, -1, fader(value)};
    if (parts.size() == 3 && parts[0] == "track" && hasValue) {
        const auto& number = parts[1];
        if (number.empty() || number.size() > 4 || !std::all_of(number.begin(), number.end(), [](char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
        const int track = std::stoi(number) - 1;
        if (track < 0 || track >= trackCount) return std::nullopt;
        if (parts[2] == "volume") return Action{Kind::trackVolume, track, fader(value)};
        if (parts[2] == "pan") return Action{Kind::trackPan, track, std::clamp(value, -1.0, 1.0)};
        if (parts[2] == "mute") return Action{Kind::trackMute, track, value > 0.5 ? 1.0 : 0.0};
        if (parts[2] == "solo") return Action{Kind::trackSolo, track, value > 0.5 ? 1.0 : 0.0};
    }
    return std::nullopt;
}

// Feedback (out): address + one float. Pure so tests do not need a socket.
struct Feedback {
    std::string address;
    float value{};
    bool operator==(const Feedback&) const = default;
};

inline Feedback playingFeedback(bool playing) { return {"/transport/playing", playing ? 1.0f : 0.0f}; }

// What goes out for one report: the built-in address, then each of the user's addresses that map to what it reports.
// "playing" has no address of its own to map, so it is mirrored on play (the value) and stop (the opposite).
inline std::vector<Feedback> feedbackMessages(const AddressMap& map, const Feedback& report) {
    std::vector<Feedback> out{report};
    const bool playing = report.address == "/transport/playing";
    for (const auto& m : map) {
        if (m.to == (playing ? std::string("/transport/play") : report.address)) out.push_back({m.from, report.value});
        else if (playing && m.to == "/transport/stop") out.push_back({m.from, 1.0f - report.value});
    }
    return out;
}

inline std::optional<Feedback> tempoFeedback(double bpm) {
    const double rounded = std::round(bpm);
    if (rounded < minTempo || rounded > maxTempo) return std::nullopt;
    return Feedback{"/tempo", static_cast<float>(rounded)};
}

inline std::optional<Feedback> trackMuteFeedback(int zeroBasedTrack, bool mute, int trackCount) {
    if (zeroBasedTrack < 0 || zeroBasedTrack >= trackCount) return std::nullopt;
    return Feedback{"/track/" + std::to_string(zeroBasedTrack + 1) + "/mute", mute ? 1.0f : 0.0f};
}

inline std::optional<Feedback> trackSoloFeedback(int zeroBasedTrack, bool solo, int trackCount) {
    if (zeroBasedTrack < 0 || zeroBasedTrack >= trackCount) return std::nullopt;
    return Feedback{"/track/" + std::to_string(zeroBasedTrack + 1) + "/solo", solo ? 1.0f : 0.0f};
}

}
