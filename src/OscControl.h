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
