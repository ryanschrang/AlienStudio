#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <cstdint>
#include <optional>

namespace alien::launchpad_x {

// Novation Launchpad X USB DAW interface, Session layout:
// https://userguides.novationmusic.com/hc/en-gb/articles/24001502164882
inline constexpr int bankSize = 8;
inline constexpr std::uint8_t up = 91, down = 92, left = 93, right = 94;
inline constexpr std::array<std::uint8_t, 4> bankButtons{up, down, left, right};

inline bool isDawPortName(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    // Windows labels the first, DAW interface LPX MIDI and the second interface MIDIIN2/MIDIOUT2.
    if (name == "lpx midi") return true;
    return (name.find("lpx") != std::string::npos || name.find("launchpad x") != std::string::npos)
        && name.find("daw") != std::string::npos;
}

using Midi = std::array<std::uint8_t, 3>;
using SysEx = std::array<std::uint8_t, 9>;

constexpr SysEx dawMode(bool enabled) noexcept {
    return {0xf0, 0x00, 0x20, 0x29, 0x02, 0x0c, 0x10, static_cast<std::uint8_t>(enabled), 0xf7};
}
inline constexpr SysEx sessionLayout{0xf0, 0x00, 0x20, 0x29, 0x02, 0x0c, 0x00, 0x00, 0xf7};

constexpr std::uint8_t padNumber(int column, int row) noexcept {
    return static_cast<std::uint8_t>((bankSize - row) * 10 + column + 1);
}
constexpr std::uint8_t sceneButton(int row) noexcept { return padNumber(bankSize, row); }

enum class ClipState { empty, ready, queued, playing, offline };
constexpr std::uint8_t colour(ClipState state) noexcept {
    switch (state) {
    case ClipState::empty: return 0;
    case ClipState::ready: return 45; // blue
    case ClipState::queued: return 13; // yellow
    case ClipState::playing: return 21; // green
    case ClipState::offline: return 5; // red
    }
    return 0;
}

struct Action {
    enum Kind { clip, scene } kind{};
    int track{}, row{};
    bool operator==(const Action&) const = default;
};

class Session {
public:
    void reset() noexcept { *this = {}; }
    void resize(int tracks, int scenes) noexcept {
        trackCount = std::max(0, tracks);
        sceneCount = std::max(0, scenes);
        firstTrack = std::min(firstTrack, lastPage(trackCount));
        firstScene = std::min(firstScene, lastPage(sceneCount));
    }

    std::optional<Action> handle(Midi midi) noexcept {
        const auto [status, number, value] = midi;
        if (value == 0 || value > 127) return std::nullopt;
        if (status == 0xb0) {
            if (bankAvailable(number)) {
                switch (number) {
                case left: firstTrack -= bankSize; break;
                case right: firstTrack += bankSize; break;
                case up: firstScene -= bankSize; break;
                case down: firstScene += bankSize; break;
                }
                return std::nullopt;
            }
            if (number % 10 == 9 && number >= 19 && number <= 89) {
                const int row = firstScene + bankSize - number / 10;
                if (row < sceneCount) return Action{Action::scene, 0, row};
            }
        }
        if (status != 0x90 || number < 11 || number > 88 || number % 10 < 1 || number % 10 > 8)
            return std::nullopt;
        const int track = firstTrack + number % 10 - 1;
        const int row = firstScene + bankSize - number / 10;
        if (track >= trackCount || row >= sceneCount) return std::nullopt;
        return Action{Action::clip, track, row};
    }

    template <typename ReadClip, typename Send>
    void refresh(ReadClip readClip, Send send) {
        for (int row = 0; row < bankSize; ++row) {
            const int scene = firstScene + row;
            for (int column = 0; column < bankSize; ++column) {
                const int track = firstTrack + column;
                const auto state = track < trackCount && scene < sceneCount
                    ? readClip(track, scene) : ClipState::empty;
                update(0x90, padNumber(column, row), colour(state), send);
            }
            update(0xb0, sceneButton(row), scene < sceneCount ? 1 : 0, send);
        }
        for (const auto button : bankButtons)
            update(0xb0, button, bankAvailable(button) ? 1 : 0, send);
    }

    int trackOffset() const noexcept { return firstTrack; }
    int sceneOffset() const noexcept { return firstScene; }

private:
    static int lastPage(int count) noexcept { return count > 0 ? (count - 1) / bankSize * bankSize : 0; }
    bool bankAvailable(int button) const noexcept {
        switch (button) {
        case up: return firstScene > 0;
        case down: return firstScene < lastPage(sceneCount);
        case left: return firstTrack > 0;
        case right: return firstTrack < lastPage(trackCount);
        default: return false;
        }
    }

    template <typename Send>
    void update(std::uint8_t status, std::uint8_t number, std::uint8_t value, Send& send) {
        auto& previous = lastColour[number]; // Session note and CC LED numbers are disjoint.
        if (previous == value) return;
        send(Midi{status, number, value});
        previous = value;
    }

    int trackCount{}, sceneCount{}, firstTrack{}, firstScene{};
    std::array<std::optional<std::uint8_t>, 128> lastColour{};
};

} // namespace alien::launchpad_x
