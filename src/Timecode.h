#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

// PARITY-43: SMPTE timecode. A frame number counts frames of video time from
// zero; its label is HH:MM:SS:FF. 29.97 drop-frame skips labels (not frames)
// ;00 and ;01 at each minute except every tenth, so labels stay with the clock.
namespace alien::timecode {

enum class Rate : std::uint8_t { fps23976, fps24, fps25, fps2997, fps2997Drop, fps30, fps60 };

struct RateInfo {
    const char* id;    // as saved and scripted
    const char* name;  // as shown
    int numerator, denominator; // real frames per second
    int nominal;       // labels per second
    bool drop;
};
inline constexpr std::array<RateInfo, 7> rates{{
    {"23.976", "23.976 fps", 24000, 1001, 24, false},
    {"24", "24 fps", 24, 1, 24, false},
    {"25", "25 fps", 25, 1, 25, false},
    {"29.97", "29.97 fps", 30000, 1001, 30, false},
    {"29.97df", "29.97 fps drop", 30000, 1001, 30, true},
    {"30", "30 fps", 30, 1, 30, false},
    {"60", "60 fps", 60, 1, 60, false},
}};

inline bool valid(Rate rate) noexcept { return static_cast<std::size_t>(rate) < rates.size(); }
inline const RateInfo& info(Rate rate) noexcept { return rates[valid(rate) ? static_cast<std::size_t>(rate) : 2]; }
inline std::optional<Rate> rateNamed(std::string_view id) noexcept {
    for (std::size_t i = 0; i < rates.size(); ++i)
        if (id == rates[i].id) return static_cast<Rate>(i);
    return std::nullopt;
}

// The frame on screen `seconds` after frame zero. The margin keeps a time that
// is a frame boundary, give or take floating noise, in the later frame.
inline std::int64_t frameAt(double seconds, Rate rate) noexcept {
    const auto& r = info(rate);
    return static_cast<std::int64_t>(std::floor(seconds * r.numerator / r.denominator + 1e-6));
}
inline double secondsAt(std::int64_t frame, Rate rate) noexcept {
    const auto& r = info(rate);
    return static_cast<double>(frame) * r.denominator / r.numerator;
}

inline std::string label(std::int64_t frame, Rate rate) {
    const auto& r = info(rate);
    const bool negative = frame < 0;
    std::int64_t f = negative ? -frame : frame;
    if (r.drop) {
        const std::int64_t tens = f / 17982, rest = f % 17982;
        f += 18 * tens + (rest >= 2 ? 2 * ((rest - 2) / 1798) : 0);
    }
    const std::int64_t per = r.nominal, seconds = f / per;
    char text[48];
    std::snprintf(text, sizeof text, "%s%02lld:%02lld:%02lld%c%02lld", negative ? "-" : "",
                  static_cast<long long>(seconds / 3600), static_cast<long long>(seconds / 60 % 60),
                  static_cast<long long>(seconds % 60), r.drop ? ';' : ':', static_cast<long long>(f % per));
    return text;
}

// Reads a label back into a frame number. Nothing for malformed text, a field
// out of range or a label that drop-frame skips. Either ':' or ';' separates.
inline std::optional<std::int64_t> parse(std::string_view text, Rate rate) noexcept {
    const auto& r = info(rate);
    const bool negative = !text.empty() && text.front() == '-';
    if (negative) text.remove_prefix(1);
    if (text.size() != 11) return std::nullopt;
    int field[4]{};
    for (int i = 0; i < 4; ++i) {
        const auto at = static_cast<std::size_t>(i * 3);
        const char a = text[at], b = text[at + 1];
        if (a < '0' || a > '9' || b < '0' || b > '9') return std::nullopt;
        if (i < 3 && text[at + 2] != ':' && text[at + 2] != ';') return std::nullopt;
        field[i] = (a - '0') * 10 + (b - '0');
    }
    const auto [hours, minutes, seconds, frames] = field;
    if (minutes > 59 || seconds > 59 || frames >= r.nominal) return std::nullopt;
    if (r.drop && seconds == 0 && frames < 2 && minutes % 10 != 0) return std::nullopt;
    const std::int64_t totalMinutes = hours * 60 + minutes;
    std::int64_t frame = (totalMinutes * 60 + seconds) * r.nominal + frames;
    if (r.drop) frame -= 2 * (totalMinutes - totalMinutes / 10);
    return negative ? -frame : frame;
}

} // namespace alien::timecode
