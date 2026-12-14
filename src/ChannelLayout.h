#pragma once
// Discrete PCM channel layouts for mixer, bus and monitor paths (competitive gap C3).
// Speaker order matches common ITU / JUCE discrete sets. Atmos beds/objects are out of scope.
#include <array>
#include <bit>
#include <cstdint>
#include <optional>
#include <string_view>

namespace alien::channel_layout {

inline constexpr int maxChannels = 8; // 7.1

enum class Id : int {
    mono = 0,
    stereo = 1,
    quad = 2,
    fivePointZero = 3,
    fivePointOne = 4,
    sevenPointOne = 5
};

inline constexpr int count = 6;

struct Info {
    Id id;
    const char* key;    // stable id for prefs / future project fields
    const char* label;  // UI
    int channels;
};

inline constexpr std::array<Info, count> infos{{
    {Id::mono, "mono", "Mono", 1},
    {Id::stereo, "stereo", "Stereo", 2},
    {Id::quad, "quad", "Quad", 4},
    {Id::fivePointZero, "5.0", "5.0", 5},
    {Id::fivePointOne, "5.1", "5.1", 6},
    {Id::sevenPointOne, "7.1", "7.1", 8}
}};

// Speaker abbreviations in layout order. Null-terminated; unused slots are empty.
inline constexpr std::array<std::array<const char*, maxChannels>, count> speakers{{
    {"M", "", "", "", "", "", "", ""},
    {"L", "R", "", "", "", "", "", ""},
    {"L", "R", "Ls", "Rs", "", "", "", ""},
    {"L", "R", "C", "Ls", "Rs", "", "", ""},
    {"L", "R", "C", "LFE", "Ls", "Rs", "", ""},
    {"L", "R", "C", "LFE", "Ls", "Rs", "Lrs", "Rrs"}
}};

inline constexpr bool valid(Id id) noexcept {
    const auto value = static_cast<int>(id);
    return value >= 0 && value < count;
}

inline constexpr Id clamp(int value) noexcept {
    if (value < 0 || value >= count) return Id::stereo;
    return static_cast<Id>(value);
}

inline constexpr const Info& info(Id id) noexcept {
    return infos[static_cast<std::size_t>(valid(id) ? id : Id::stereo)];
}

inline constexpr int channelCount(Id id) noexcept { return info(id).channels; }
inline constexpr const char* key(Id id) noexcept { return info(id).key; }
inline constexpr const char* label(Id id) noexcept { return info(id).label; }

inline constexpr int frontLeftIndex(Id) noexcept { return 0; }
inline constexpr int frontRightIndex(Id id) noexcept { return id == Id::mono ? -1 : 1; }
inline constexpr bool isSurround(Id id) noexcept { return channelCount(id) > 2; }

inline constexpr const char* speaker(Id id, int index) noexcept {
    if (!valid(id) || index < 0 || index >= channelCount(id)) return "";
    return speakers[static_cast<std::size_t>(id)][static_cast<std::size_t>(index)];
}

inline std::optional<Id> named(std::string_view name) noexcept {
    for (const auto& entry : infos)
        if (name == entry.key) return entry.id;
    if (name == "5point1" || name == "5_1") return Id::fivePointOne;
    if (name == "5point0" || name == "5_0") return Id::fivePointZero;
    if (name == "7point1" || name == "7_1") return Id::sevenPointOne;
    return std::nullopt;
}

// True when every physical channel the layout needs (starting at physical 0) is enabled.
inline constexpr bool layoutOutputsActive(std::uint64_t activeChannels, Id id) noexcept {
    const int n = channelCount(id);
    if (n <= 0 || n > 63) return false;
    const std::uint64_t need = (std::uint64_t{1} << n) - 1;
    return (activeChannels & need) == need;
}

// Packed callback index for layout slot `index` when the layout occupies physical 0..N-1.
// Matches CueOutput's packing rule: only enabled physical channels appear in the callback.
inline int callbackChannel(std::uint64_t activeChannels, Id id, int index) noexcept {
    if (index < 0 || index >= channelCount(id) || !layoutOutputsActive(activeChannels, id)) return -1;
    const auto before = (std::uint64_t{1} << index) - 1;
    return static_cast<int>(std::popcount(activeChannels & before));
}

} // namespace alien::channel_layout
