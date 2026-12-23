#pragma once
#include <juce_core/juce_core.h>
#include "Timecode.h"
#include <cmath>
#include <optional>

// PARITY-43 (format 159): the project's scoring settings: the SMPTE frame rate and
// start timecode, and the video reference track (one file and where it starts).
namespace alien::scoring {

inline constexpr int maxPathLength = 4096;
inline constexpr double maxOffsetSeconds = 1.0e6;
inline constexpr std::int64_t maxStartFrame = 24LL * 3600 * 60;

struct Settings {
    timecode::Rate rate{timecode::Rate::fps25};
    std::int64_t startFrame{};     // the timecode shown at the start of the song, as a frame number
    bool showTimecode{};           // the Song ruler shows SMPTE timecode
    juce::String videoPath;        // empty: no video
    double videoStart{};           // song time in seconds where the video's first frame plays; may be negative

    bool isDefault() const noexcept { return *this == Settings{}; }
    bool valid() const noexcept {
        return timecode::valid(rate) && startFrame >= 0 && startFrame < maxStartFrame && videoPath.length() <= maxPathLength
            && std::isfinite(videoStart) && std::abs(videoStart) <= maxOffsetSeconds;
    }
    bool operator==(const Settings&) const = default;

    // The settings as a project file and a command script write them.
    void write(juce::DynamicObject& o) const {
        o.setProperty("frameRate", juce::String(timecode::info(rate).id));
        o.setProperty("startFrame", static_cast<juce::int64>(startFrame));
        o.setProperty("showTimecode", showTimecode);
        o.setProperty("video", videoPath);
        o.setProperty("videoStart", videoStart);
    }
    static std::optional<Settings> read(const juce::var& value) {
        const auto* o = value.getDynamicObject();
        if (o == nullptr) return std::nullopt;
        const auto rateValue = o->getProperty("frameRate"), frame = o->getProperty("startFrame"),
                   show = o->getProperty("showTimecode"), path = o->getProperty("video"), start = o->getProperty("videoStart");
        const auto number = [](const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); };
        if (!rateValue.isString() || !number(frame) || !show.isBool() || !path.isString() || !number(start)) return std::nullopt;
        const auto named = timecode::rateNamed(rateValue.toString().toStdString());
        const auto whole = static_cast<double>(frame);
        if (!named || !std::isfinite(whole) || whole != std::floor(whole) || whole < 0 || whole >= static_cast<double>(maxStartFrame)) return std::nullopt;
        Settings s{*named, static_cast<std::int64_t>(whole), static_cast<bool>(show), path.toString(), static_cast<double>(start)};
        if (!s.valid()) return std::nullopt;
        return s;
    }
};
} // namespace alien::scoring
