#pragma once
// PARITY-42: what differs between two saved projects. A project is JSON, so the diff walks both trees: an object
// property or array element that exists on one side only is added or removed, and a value that differs is changed.
// A path reads like "clips[0][1].pattern.notes[3].pitch". Nothing here knows the project's meaning, so a new project
// setting shows up in a diff the day it is saved. Arrays compare by position, so a clip inserted early in a list shows
// the clips after it as changed: the diff says what differs, not what was done.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <map>
#include <vector>

namespace alien::project_diff {
struct Change {
    enum class Kind { added, removed, changed };
    Kind kind{Kind::changed};
    juce::String path;
    juce::String before, after;   // a value as short text; empty on the side that has none
};
struct Result {
    std::vector<Change> changes;   // in path order, at most maxChanges
    bool truncated{};              // there were more than maxChanges
    bool same() const noexcept { return changes.empty(); }
};
inline constexpr std::size_t maxChanges = 2000;

namespace detail {
inline juce::String shortText(const juce::var& value) {
    auto text = juce::JSON::toString(value, true);
    if (text.length() > 60) text = text.substring(0, 57) + "...";
    return text;
}
inline void add(Result& out, Change::Kind kind, const juce::String& path, const juce::var* before, const juce::var* after) {
    if (out.changes.size() >= maxChanges) { out.truncated = true; return; }
    out.changes.push_back({kind, path, before != nullptr ? shortText(*before) : juce::String(), after != nullptr ? shortText(*after) : juce::String()});
}
inline void walk(const juce::String& path, const juce::var& a, const juce::var& b, Result& out) {
    if (const auto* left = a.getDynamicObject(); left != nullptr && b.getDynamicObject() != nullptr) {
        const auto* right = b.getDynamicObject();
        std::map<juce::String, int> names;   // sorted, so the same two projects always give the same diff
        for (const auto& property : left->getProperties()) names[property.name.toString()] |= 1;
        for (const auto& property : right->getProperties()) names[property.name.toString()] |= 2;
        for (const auto& [name, sides] : names) {
            const auto child = path.isEmpty() ? name : path + "." + name;
            const auto before = left->getProperty(juce::Identifier(name)), after = right->getProperty(juce::Identifier(name));
            if (sides == 1) add(out, Change::Kind::removed, child, &before, nullptr);
            else if (sides == 2) add(out, Change::Kind::added, child, nullptr, &after);
            else walk(child, before, after, out);
        }
        return;
    }
    if (const auto* left = a.getArray(); left != nullptr && b.getArray() != nullptr) {
        const auto* right = b.getArray();
        const int common = std::min(left->size(), right->size());
        for (int i = 0; i < common; ++i) walk(path + "[" + juce::String(i) + "]", (*left)[i], (*right)[i], out);
        for (int i = common; i < left->size(); ++i) {
            const auto value = (*left)[i];
            add(out, Change::Kind::removed, path + "[" + juce::String(i) + "]", &value, nullptr);
        }
        for (int i = common; i < right->size(); ++i) {
            const auto value = (*right)[i];
            add(out, Change::Kind::added, path + "[" + juce::String(i) + "]", nullptr, &value);
        }
        return;
    }
    // Different kinds of value (a number against text, an object against a list) and unequal plain values are one change.
    if (a.isVoid() != b.isVoid() || a.isString() != b.isString() || a.isBool() != b.isBool() || a.getDynamicObject() != nullptr || b.getDynamicObject() != nullptr || a.isArray() || b.isArray()
        || !(a == b))
        add(out, Change::Kind::changed, path, &a, &b);
}
} // namespace detail

inline Result diff(const juce::var& before, const juce::var& after) {
    Result out;
    detail::walk({}, before, after, out);
    return out;
}

// Two project files' text. Returns false, with `error` set, if either is not JSON.
inline bool compareText(const juce::String& before, const juce::String& after, Result& out, juce::String& error) {
    juce::var a, b;
    if (!juce::JSON::parse(before, a).wasOk() || a.getDynamicObject() == nullptr) { error = "The first file is not an Alien Studio project."; return false; }
    if (!juce::JSON::parse(after, b).wasOk() || b.getDynamicObject() == nullptr) { error = "The second file is not an Alien Studio project."; return false; }
    out = diff(a, b);
    return true;
}

// A readable report: the count, how many differences each top-level section holds, then the first `maxLines` of them.
inline juce::String describe(const Result& result, int maxLines = 40) {
    if (result.same()) return "The projects are the same.";
    std::map<juce::String, int> sections;
    for (const auto& change : result.changes) sections[change.path.upToFirstOccurrenceOf(".", false, false).upToFirstOccurrenceOf("[", false, false)]++;
    juce::String text;
    text << juce::String(result.changes.size()) << (result.truncated ? "+" : "") << (result.changes.size() == 1 && !result.truncated ? " difference" : " differences")
         << " in " << juce::String(sections.size()) << (sections.size() == 1 ? " section:\n" : " sections:\n");
    for (const auto& [name, count] : sections) text << "  " << name << ": " << juce::String(count) << "\n";
    text << "\n";
    int shown = 0;
    for (const auto& change : result.changes) {
        if (shown++ == maxLines) { text << "... and " << juce::String(static_cast<int>(result.changes.size()) - maxLines) << " more\n"; break; }
        switch (change.kind) {
            case Change::Kind::added: text << "+ " << change.path << " = " << change.after << "\n"; break;
            case Change::Kind::removed: text << "- " << change.path << " (was " << change.before << ")\n"; break;
            case Change::Kind::changed: text << "~ " << change.path << ": " << change.before << " -> " << change.after << "\n"; break;
        }
    }
    if (result.truncated) text << "(The list stops at " << juce::String(static_cast<int>(maxChanges)) << " differences.)\n";
    return text;
}
} // namespace alien::project_diff
