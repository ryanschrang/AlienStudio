#pragma once
// REQ-31: which version of each plugin a project was saved with. The version is the one JUCE's saved plugin
// description already has room for, so the project format does not change. A project file that is written records the
// version of every plugin that is running; opening it lists the plugins whose version here is another one.
// Alien Studio's own devices are left out: they always match the program. No file is written here.
#include "PluginState.h"
#include "StockEffects.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <vector>

namespace alien::plugin_versions {
inline constexpr int maxVersionLength = 64;
inline constexpr std::size_t maxDescriptionBytes = 65536;   // what PluginState and the Channel Rack accept

// What the installed version is, seen from the saved one. `different` cannot be put in order.
enum class Direction { same, newer, older, different };
struct Change {
    juce::String name, saved, installed;
    Direction direction{};
    bool operator==(const Change&) const = default;
};
// A plugin's version on this computer (empty when unknown), and whether that plugin is running now.
struct Installed { juce::String version; bool running{}; };
using Lookup = std::function<Installed(std::uint64_t instance, const juce::String& descriptionXml)>;

namespace detail {
inline juce::String clean(const juce::String& version) {
    juce::String out;
    for (auto p = version.getCharPointer(); !p.isEmpty(); ++p) if (*p >= 32 && *p != 127) out << juce::String::charToString(*p);
    return out.trim().substring(0, maxVersionLength).trimEnd();
}
// The saved description of a third-party plugin, or none.
inline std::unique_ptr<juce::XmlElement> thirdParty(const juce::String& xml) {
    auto parsed = xml.isEmpty() ? nullptr : juce::parseXML(xml);
    if (parsed != nullptr && (!parsed->hasTagName("PLUGIN") || parsed->getStringAttribute("format") == stock::formatName)) parsed.reset();
    return parsed;
}
inline juce::StringArray parts(const juce::String& version) {
    juce::StringArray out; juce::String part;
    const auto text = version.startsWithIgnoreCase("v") ? version.substring(1) : version;
    for (auto p = text.getCharPointer(); !p.isEmpty(); ++p) {
        if (juce::CharacterFunctions::isLetterOrDigit(*p)) part << juce::String::charToString(*p);
        else if (part.isNotEmpty()) { out.add(part); part.clear(); }
    }
    if (part.isNotEmpty()) out.add(part);
    return out;
}
// Calls visit(PluginState&) for every plugin of a rack (const for a const rack).
template <class Rack, class Visit> void forEachIn(Rack& rack, Visit& visit) {
    visit(rack.instrument);
    for (auto& effect : rack.effects) visit(effect);
    for (auto& layer : rack.layers) { visit(layer.instrument); for (auto& effect : layer.effects) visit(effect); }
    for (auto& midi : rack.midiEffect) visit(midi);
    for (auto& insert : rack.padInserts) visit(insert.plugin);
}
template <class Project, class Visit> void forEachRackPlugin(Project& project, Visit visit) {
    for (auto& rack : project.plugins) forEachIn(rack, visit);
    for (auto& rack : project.returnPlugins) forEachIn(rack, visit);
    for (auto& rack : project.busPlugins) forEachIn(rack, visit);
    forEachIn(project.masterPlugins, visit);
}
} // namespace detail

// The version a saved plugin records; empty for none, an own device or a damaged description.
inline juce::String recordedVersion(const juce::String& xml) {
    const auto parsed = detail::thirdParty(xml);
    return parsed != nullptr ? detail::clean(parsed->getStringAttribute("version")) : juce::String();
}
// The same description with another version. What cannot carry one, or already has it, comes back as it was.
inline juce::String withVersion(const juce::String& xml, const juce::String& version) {
    const auto wanted = detail::clean(version);
    if (wanted.isEmpty()) return xml;
    const auto parsed = detail::thirdParty(xml);
    if (parsed == nullptr || detail::clean(parsed->getStringAttribute("version")) == wanted) return xml;
    parsed->setAttribute("version", wanted);
    auto out = parsed->toString();
    return out.getNumBytesAsUTF8() <= maxDescriptionBytes ? out : xml;   // never a description a project would refuse
}
// How `installed` stands to `saved`: number by number when both are only numbers ("1.10" is newer than "1.9").
inline Direction compare(const juce::String& saved, const juce::String& installed) {
    const auto a = detail::parts(saved), b = detail::parts(installed);
    const auto numeric = [](const juce::StringArray& parts) {
        return !parts.isEmpty() && std::all_of(parts.begin(), parts.end(), [](const juce::String& p) { return p.length() <= 18 && p.containsOnly("0123456789"); });
    };
    if (!numeric(a) || !numeric(b)) return a.joinIntoString(".").equalsIgnoreCase(b.joinIntoString(".")) ? Direction::same : Direction::different;
    for (int i = 0; i < std::max(a.size(), b.size()); ++i) {
        const auto x = a[i].getLargeIntValue(), y = b[i].getLargeIntValue();   // a missing part is 0
        if (x != y) return y > x ? Direction::newer : Direction::older;
    }
    return Direction::same;
}
// The scanned version of a saved plugin. Empty when its file has changed since the scan: then nobody knows.
inline juce::String listedVersion(const juce::KnownPluginList& known, const juce::String& xml) {
    const auto parsed = detail::thirdParty(xml);
    juce::PluginDescription wanted;
    if (parsed == nullptr || !wanted.loadFromXml(*parsed)) return {};
    for (const auto& d : known.getTypes())
        if (d.isDuplicateOf(wanted) && juce::File::isAbsolutePath(d.fileOrIdentifier)
            && juce::File(d.fileOrIdentifier).getLastModificationTime() == d.lastFileModTime)
            return detail::clean(d.version);
    return {};
}

// Writes the version of every running plugin into a project about to be saved. One that is not running keeps the
// version its saved settings came from.
template <class Project> void record(Project& project, const Lookup& lookup) {
    if (!lookup) return;
    const auto stamped = [&](std::uint64_t instance, const juce::String& xml) {
        if (xml.isEmpty()) return xml;
        const auto here = lookup(instance, xml);
        return here.running ? withVersion(xml, here.version) : xml;
    };
    detail::forEachRackPlugin(project, [&](PluginState& p) { p.descriptionXml = stamped(p.instanceId, p.descriptionXml); });
    for (auto& channel : project.channelRack.info) {
        if (!channel.plugin) continue;
        const auto before = juce::String::fromUTF8(channel.plugin->description.c_str());
        const auto after = stamped(channel.plugin->instance, before);
        if (after == before) continue;
        auto copy = *channel.plugin;
        copy.description = after.toStdString();
        channel.plugin = std::make_shared<const std::remove_cvref_t<decltype(copy)>>(std::move(copy));
    }
}
// The plugins of an opened project whose version here is known and another one, each once.
template <class Project> std::vector<Change> changes(const Project& project, const Lookup& lookup) {
    std::vector<Change> out;
    if (!lookup) return out;
    const auto look = [&](std::uint64_t instance, const juce::String& xml) {
        const auto saved = recordedVersion(xml);
        if (saved.isEmpty()) return;
        const auto here = detail::clean(lookup(instance, xml).version);
        if (here.isEmpty()) return;
        const auto direction = compare(saved, here);
        if (direction == Direction::same) return;
        Change change{juce::parseXML(xml)->getStringAttribute("name"), saved, here, direction};
        if (std::find(out.begin(), out.end(), change) == out.end()) out.push_back(std::move(change));
    };
    detail::forEachRackPlugin(project, [&](const PluginState& p) { look(p.instanceId, p.descriptionXml); });
    for (const auto& channel : project.channelRack.info)
        if (channel.plugin) look(channel.plugin->instance, juce::String::fromUTF8(channel.plugin->description.c_str()));
    return out;
}

inline juce::String describe(const Change& c) {
    return c.name + ": saved with " + c.saved + ", this computer has " + c.installed
         + (c.direction == Direction::newer ? " (newer)"
            : c.direction == Direction::older ? " (older, so some of its settings may not come back)" : "");
}
inline juce::String describe(const std::vector<Change>& changes) {
    juce::StringArray lines;
    for (const auto& c : changes) lines.add(describe(c));
    return lines.joinIntoString("\n");
}
inline juce::String summary(const std::vector<Change>& changes) {
    if (changes.empty()) return {};
    return juce::String(static_cast<int>(changes.size())) + (changes.size() == 1 ? " plugin has" : " plugins have")
         + " a different version than this project was saved with";
}
} // namespace alien::plugin_versions
