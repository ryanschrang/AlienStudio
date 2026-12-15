#pragma once
#include "Automation.h"
#include "AutomationTools.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

// PARITY-18 part 1: reusable automation clips. A clip is a shape saved once, with ticks counted from its start and
// values 0 to 1 across the lane it came from, so it can be stamped onto any lane at any length and range. Clips live
// as small JSON files in a folder of the user's own (one per clip), not in the project, so they carry across
// projects and the project format does not change. Stamping writes through WriteAutomationLane: one Undo step.
namespace alien::automation_clips {
using automation::Point;

inline constexpr std::size_t maxNameLength = 64;
inline constexpr std::int64_t maxLength = std::int64_t{1} << 40;

struct Clip {
    std::string name;
    std::int64_t length{};          // ticks from the first possible point to the end of the shape
    std::vector<Point> points;      // ticks from 0 to length, ascending; values 0 to 1
    bool operator==(const Clip&) const = default;
};

inline bool validName(const std::string& name) noexcept {
    return !name.empty() && name.size() <= maxNameLength && name.find_first_not_of(" \t") != std::string::npos;
}
inline bool valid(const Clip& clip) noexcept {
    if (!validName(clip.name) || clip.length < 1 || clip.length > maxLength || clip.points.empty() || clip.points.size() > automation::maxPoints) return false;
    std::int64_t last = -1;
    for (const auto& p : clip.points) {
        if (p.tick < 0 || p.tick > clip.length || p.tick <= last || !std::isfinite(p.value) || p.value < 0.0f || p.value > 1.0f || !automation::validShape(p)) return false;
        last = p.tick;
    }
    return true;
}

// The shape of the points of `lane` from `from` to `to`, normalized across the lane's own range [low, high].
inline std::optional<Clip> capture(const std::vector<Point>& lane, std::int64_t from, std::int64_t to, float low, float high, std::string name) {
    if (to <= from || !(high > low) || !std::isfinite(low) || !std::isfinite(high) || to - from > maxLength) return std::nullopt;
    Clip clip;
    clip.name = std::move(name);
    clip.length = to - from;
    for (auto p : automation_tools::within(lane, from, to)) {
        p.tick -= from;
        p.value = std::clamp((p.value - low) / (high - low), 0.0f, 1.0f);
        clip.points.push_back(p);
    }
    if (!valid(clip)) return std::nullopt;
    return clip;
}

// The clip written from `start` across `span` ticks, repeated `repeats` times back to back, its values mapped into
// [low, high]. Empty when it cannot be placed (bad range, or more points than a lane may hold).
inline std::vector<Point> place(const Clip& clip, std::int64_t start, std::int64_t span, int repeats, float low, float high) {
    std::vector<Point> placed;
    if (!valid(clip) || span < 1 || repeats < 1 || start < 0 || !(high >= low) || !std::isfinite(low) || !std::isfinite(high)
        || span / repeats < 1 || clip.points.size() * static_cast<std::size_t>(repeats) > automation::maxPoints) return placed;
    const double segment = static_cast<double>(span) / repeats;
    for (int r = 0; r < repeats; ++r) {
        for (const auto& source : clip.points) {
            Point p = source;
            const double along = static_cast<double>(source.tick) / static_cast<double>(clip.length);
            p.tick = start + static_cast<std::int64_t>(std::llround(segment * r + segment * along));
            p.value = low + source.value * (high - low);
            if (!placed.empty() && p.tick < placed.back().tick) continue;
            if (!placed.empty() && p.tick == placed.back().tick) placed.back() = p;   // where one repeat ends and the next begins, the next starts
            else placed.push_back(p);
        }
    }
    return placed;
}

inline juce::var toVar(const Clip& clip) {
    auto* object = new juce::DynamicObject();
    object->setProperty("name", juce::String(clip.name));
    object->setProperty("length", static_cast<juce::int64>(clip.length));
    juce::Array<juce::var> points;
    for (const auto& p : clip.points) {
        juce::Array<juce::var> data{static_cast<juce::int64>(p.tick), static_cast<double>(p.value), static_cast<int>(p.curve),
                                    static_cast<double>(p.handle1), static_cast<double>(p.handle2)};
        points.add(data);
    }
    object->setProperty("points", points);
    return juce::var(object);
}
inline std::optional<Clip> fromVar(const juce::var& value) {
    const auto* object = value.getDynamicObject();
    if (object == nullptr || !object->getProperty("name").isString() || !object->getProperty("length").isInt64() && !object->getProperty("length").isInt()) return std::nullopt;
    const auto* points = object->getProperty("points").getArray();
    if (points == nullptr || points->size() > static_cast<int>(automation::maxPoints)) return std::nullopt;
    Clip clip;
    clip.name = object->getProperty("name").toString().toStdString();
    clip.length = static_cast<juce::int64>(object->getProperty("length"));
    for (const auto& entry : *points) {
        const auto* data = entry.getArray();
        if (data == nullptr || data->size() != 5) return std::nullopt;
        Point p;
        p.tick = static_cast<juce::int64>((*data)[0]);
        p.value = static_cast<float>(static_cast<double>((*data)[1]));
        p.curve = static_cast<automation::Curve>(static_cast<int>((*data)[2]));
        p.handle1 = static_cast<float>(static_cast<double>((*data)[3]));
        p.handle2 = static_cast<float>(static_cast<double>((*data)[4]));
        clip.points.push_back(p);
    }
    if (!valid(clip)) return std::nullopt;
    return clip;
}

// ---- the user's folder of clips -------------------------------------------------------------------------
inline juce::String fileStem(const std::string& name) {
    juce::String stem;
    for (const auto c : juce::String(name)) stem += (juce::CharacterFunctions::isLetterOrDigit(c) || c == '-' || c == '_' || c == ' ') ? juce::String::charToString(c) : juce::String("_");
    return stem.trim();
}
inline juce::File fileFor(const juce::File& folder, const std::string& name) { return folder.getChildFile(fileStem(name) + ".autoclip.json"); }

// Every readable clip in the folder, by name. A file that is not a valid clip is skipped, never loaded.
inline std::vector<Clip> list(const juce::File& folder) {
    std::vector<Clip> clips;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.autoclip.json")) {
        if (file.getSize() > 4 * 1024 * 1024) continue;
        if (const auto clip = fromVar(juce::JSON::parse(file.loadFileAsString()))) clips.push_back(*clip);
    }
    std::sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.name < b.name; });
    return clips;
}
// Saves (replacing a clip of the same name). False for an invalid clip or when the file cannot be written.
inline bool save(const juce::File& folder, const Clip& clip) {
    if (!valid(clip) || !folder.createDirectory().wasOk()) return false;
    return fileFor(folder, clip.name).replaceWithText(juce::JSON::toString(toVar(clip)));
}
inline bool remove(const juce::File& folder, const std::string& name) { return fileFor(folder, name).deleteFile(); }
// False when the new name is invalid or taken, or the clip is missing.
inline bool rename(const juce::File& folder, const std::string& from, const std::string& to) {
    if (!validName(to) || from == to) return false;
    const auto source = fileFor(folder, from), target = fileFor(folder, to);
    if (!source.existsAsFile() || target.existsAsFile()) return false;
    auto clip = fromVar(juce::JSON::parse(source.loadFileAsString()));
    if (!clip) return false;
    clip->name = to;
    if (!save(folder, *clip)) return false;
    return source.deleteFile();
}
} // namespace alien::automation_clips
