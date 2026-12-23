#pragma once
// PARITY-42: three-way merge of saved projects: a base, the open project ("mine") and another copy ("theirs").
// A project file addresses things by position (a track is a slot number, a note an index), so each file is first
// re-keyed by identity: tracks by their saved track id, Channel Rack channels by lane, scenes and patterns matched
// against the base by content, clips by track and scene, notes and Song regions by what they are and where.
// Then the trees are merged: a one-sided change applies, a change both sides made differently is a conflict (mine
// unless the caller chooses theirs). The result is put back into positions and must pass the normal project load.
#include "SessionProject.h"
#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace alien::project_merge {
struct Conflict {
    juce::String id;            // stable for the same three projects: pass it in Choices to take theirs
    juce::String label;         // where, in words
    juce::String mine, theirs;  // the two values as short text, "deleted" for a removed item
};
struct Result {
    bool ok{};
    juce::String error, project;   // the merged project's saved text
    std::vector<Conflict> conflicts;
};
using Choices = std::set<juce::String>;   // conflict ids where theirs is chosen

namespace detail {
using Var = juce::var;
using Opt = std::optional<juce::var>;
using Text = juce::String;

inline juce::DynamicObject* obj(const Var& v) { return v.getDynamicObject(); }
inline Var object() { return Var(new juce::DynamicObject()); }
inline Var list() { return Var(juce::Array<Var>{}); }
inline Var get(const Var& v, const char* name) { return obj(v) != nullptr ? obj(v)->getProperty(name) : Var(); }
inline void set(const Var& v, const juce::Identifier& name, const Var& value) { if (auto* o = obj(v)) o->setProperty(name, value); }
inline void drop(const Var& v, const char* name) { if (auto* o = obj(v)) o->removeProperty(name); }
inline bool has(const Var& v, const char* name) { return obj(v) != nullptr && obj(v)->hasProperty(name); }
// The items of the list property `name`, or none.
inline juce::Array<Var> items(const Var& v, const char* name) {
    const auto value = get(v, name);
    return value.getArray() != nullptr ? *value.getArray() : juce::Array<Var>{};
}
inline Var at(const juce::Array<Var>& a, int i) { return i >= 0 && i < a.size() ? a.getReference(i) : Var(); }
inline Text json(const Var& v) { return juce::JSON::toString(v, true); }

inline bool same(const Var& a, const Var& b) {
    if (const auto* left = obj(a)) {
        const auto* right = obj(b);
        if (right == nullptr || left->getProperties().size() != right->getProperties().size()) return false;
        for (const auto& p : left->getProperties())
            if (!right->hasProperty(p.name) || !same(p.value, right->getProperty(p.name))) return false;
        return true;
    }
    if (const auto* left = a.getArray()) {
        const auto* right = b.getArray();
        if (right == nullptr || left->size() != right->size()) return false;
        for (int i = 0; i < left->size(); ++i) if (!same(left->getReference(i), right->getReference(i))) return false;
        return true;
    }
    if (obj(b) != nullptr || b.isArray()) return false;
    if (a.isString() != b.isString() || a.isBool() != b.isBool() || a.isVoid() != b.isVoid()) return false;
    return a == b;
}
inline bool same(const Opt& a, const Opt& b) { return a.has_value() == b.has_value() && (!a || same(*a, *b)); }

// --- Matching list items against the base ------------------------------------------------------------------------
// Each item has a signature per pass, strictest first; an empty signature does not match in that pass.
using Signatures = std::vector<Text>;
// For every side item, the base item it is, or -1.
inline std::vector<int> align(const std::vector<Signatures>& base, const std::vector<Signatures>& side) {
    std::vector<int> found(side.size(), -1);
    std::vector<bool> used(base.size(), false);
    const std::size_t passes = !base.empty() ? base.front().size() : 0;
    for (std::size_t pass = 0; pass < passes; ++pass) {
        std::map<Text, std::vector<std::size_t>> open;
        for (std::size_t b = base.size(); b-- > 0;) if (!used[b] && base[b][pass].isNotEmpty()) open[base[b][pass]].push_back(b);
        for (std::size_t s = 0; s < side.size(); ++s) {
            if (found[s] >= 0 || side[s][pass].isEmpty()) continue;
            const auto it = open.find(side[s][pass]);
            if (it == open.end() || it->second.empty()) continue;
            found[s] = static_cast<int>(it->second.back());
            used[it->second.back()] = true;
            it->second.pop_back();
        }
    }
    return found;
}
// Keys for three lists: base items "b0", "b1", ...; a matched side item takes its base item's key; an added item is
// keyed by `added`, so the same addition on both sides is one item.
using Keys = std::array<std::vector<Text>, 3>;
inline Keys keysFor(const std::array<juce::Array<Var>, 3>& lists, const std::function<Signatures(const Var&, int, int)>& signatures,
                    const std::function<Text(const Var&)>& added) {
    std::array<std::vector<Signatures>, 3> sigs;
    for (int s = 0; s < 3; ++s)
        for (int i = 0; i < lists[static_cast<std::size_t>(s)].size(); ++i)
            sigs[static_cast<std::size_t>(s)].push_back(signatures(lists[static_cast<std::size_t>(s)].getReference(i), i, s));
    Keys keys;
    for (int i = 0; i < lists[0].size(); ++i) keys[0].push_back("b" + Text(i));
    for (std::size_t s = 1; s < 3; ++s) {
        const auto found = align(sigs[0], sigs[s]);
        std::map<Text, int> seen;
        for (std::size_t i = 0; i < found.size(); ++i) {
            if (found[i] >= 0) { keys[s].push_back("b" + Text(found[i])); continue; }
            const auto name = added(lists[s].getReference(static_cast<int>(i)));
            const auto tag = Text::toHexString(name.hashCode64());
            keys[s].push_back("+" + tag + "#" + Text(seen[tag]++));
        }
    }
    return keys;
}

// --- How each list is merged -------------------------------------------------------------------------------------
struct Rule {
    std::vector<std::vector<const char*>> passes;   // properties (or "0", "1" indexes) that make an item's signature
    const char* order{};                            // keep the result sorted by this property or index
};
inline Var part(const Var& item, const char* name) {
    if (const auto* a = item.getArray()) return at(*a, Text(name).getIntValue());
    return get(item, name);
}
// The item without the named properties: what stays the same when only those change.
inline Text without(const Var& item, std::initializer_list<const char*> names) {
    if (const auto* a = item.getArray()) {
        juce::Array<Var> copy;
        for (int i = 0; i < a->size(); ++i)
            copy.add(std::none_of(names.begin(), names.end(), [&](const char* n) { return Text(n).getIntValue() == i; }) ? a->getReference(i) : Var());
        return json(Var(copy));
    }
    auto copy = item.clone();
    for (const auto* name : names) drop(copy, name);
    return json(copy);
}
inline Signatures signatures(const Text& kind, const Var& item) {
    const auto tuple = [&](std::initializer_list<const char*> names) {
        Text out;
        for (const auto* name : names) out << json(part(item, name)) << ",";
        return out;
    };
    const auto whole = json(item);
    if (kind == "notes") return {whole, tuple({"pitch", "startTicks", "colourChannel"}), without(item, {"startTicks"}), without(item, {"pitch"})};
    if (kind == "rackNotes") return {whole, tuple({"1", "2"}), without(item, {"0", "2"}), without(item, {"0", "1"})};
    if (kind == "regions") return {whole, tuple({"row", "start", "version", "take", "frozenOriginal"}), without(item, {"start", "length"})};
    if (kind == "points") return {tuple({"0", "1"}), tuple({"0"})};
    if (kind == "controllers") return {tuple({"0", "1"})};
    if (kind == "objectPoints") return {tuple({"tick"})};
    if (kind == "tempoChanges") return {tuple({"tick"})};
    if (kind == "meterChanges") return {tuple({"bar"})};
    if (kind == "markers") return {whole, tuple({"tick"}), tuple({"name"})};
    if (kind == "ranges") return {whole, tuple({"start"})};
    if (kind == "plugins") return {tuple({"instance"})};
    if (kind == "padInserts") return {tuple({"pad", "slot"})};
    if (kind == "layers") return {tuple({"instance"})};
    if (kind == "automation") return {tuple({"track", "parameter"})};
    if (kind == "midiFxAutomation") return {tuple({"track", "device", "param"})};
    if (kind == "macroAutomation") return {tuple({"track", "macro"})};
    if (kind == "parameterAutomation") return {tuple({"instance", "parameterId"})};
    // A Channel Rack lane (stage 3) names its channel by track id; the other strips have none.
    if (kind == "mixAutomation") return {tuple({"stage", "index", "parameter", "track"})};
    if (kind == "slots") return {tuple({"slot"})};
    if (kind == "names") return {tuple({"name"})};
    if (kind == "folders") return {whole, tuple({"id"})};
    if (kind == "mappings") return {tuple({"source", "channel", "controller"})};
    if (kind == "keyed") return {tuple({"@key"})};
    return {};
}
// The list rule for the property `name`, by the object it sits in (`parent`); empty for a list compared position by position.
inline Text listKind(const Text& name, const Text& parent, const juce::Array<Var>& sample) {
    if (parent == "rowNotes") return "rackNotes";
    if (name == "notes") return sample.isEmpty() || obj(sample.getReference(0)) != nullptr ? "notes" : "rackNotes";
    if (name == "regions" || name == "patternRegions") return "regions";
    if (name == "points") return sample.isEmpty() || obj(sample.getReference(0)) == nullptr ? "points" : "objectPoints";
    if (name == "volumeEnvelope" || name == "panEnvelope" || name == "velocityEnvelope" || name == "ccEnvelope") return "points";
    if (name == "controllers") return "controllers";
    if (name == "tempoChanges" || name == "meterChanges" || name == "markers") return name;
    if (name == "sections" || name == "chords") return "ranges";
    if (name == "effects") return "plugins";
    if (name == "padInserts") return "padInserts";
    if (name == "layers" && parent == "plugins") return "layers";
    if (name == "automation" || name == "midiFxAutomation" || name == "macroAutomation" || name == "parameterAutomation" || name == "mixAutomation") return name;
    if (name == "returns" || name == "buses") return "slots";
    if (name == "playlists" || name == "sessionPlaylists") return "names";
    if (name == "folders") return "folders";
    if (name == "controllerMappings") return "mappings";
    if (name == "tracks" || name == "scenes" || name == "channels" || name == "patterns") return "keyed";
    return {};
}
inline const char* orderOf(const Text& kind) {
    if (kind == "points") return "0";
    if (kind == "objectPoints" || kind == "tempoChanges" || kind == "markers") return "tick";
    if (kind == "meterChanges") return "bar";
    if (kind == "ranges") return "start";
    return nullptr;
}

// --- The merge -----------------------------------------------------------------------------------------------------
inline Text shortText(const Opt& v) {
    if (!v) return "deleted";
    if (obj(*v) != nullptr && obj(*v)->hasProperty("@key")) return "kept";
    auto text = json(*v);
    if (text.length() > 60) text = text.substring(0, 57) + "...";
    return text;
}
struct Merger {
    const Choices& takeTheirs;
    std::vector<Conflict>& conflicts;

    Opt conflict(const Text& id, const Text& label, const Opt& mine, const Opt& theirs) {
        if (std::none_of(conflicts.begin(), conflicts.end(), [&](const Conflict& c) { return c.id == id; }))
            conflicts.push_back({id, label, shortText(mine), shortText(theirs)});
        return takeTheirs.count(id) != 0 ? theirs : mine;
    }
    static Text describe(const Text& kind, const Var& item) {
        static const char* const noteNames[]{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        const auto pitchName = [](int pitch) { return Text(noteNames[((pitch % 12) + 12) % 12]) + Text(pitch / 12 - 1); };
        const auto step = [](const Var& ticks) { return Text(static_cast<double>(ticks) / PianoRollPattern::ticksPerStep + 1.0, 2).trimCharactersAtEnd("0").trimCharactersAtEnd("."); };
        if (kind == "notes") return "note " + pitchName(static_cast<int>(part(item, "pitch"))) + " at step " + step(part(item, "startTicks"));
        if (kind == "rackNotes") return "note " + pitchName(static_cast<int>(part(item, "1"))) + " at step " + step(part(item, "2"));
        if (kind == "regions") return "Song region at step " + step(part(item, "start"));
        for (const char* name : {"name", "@label"})
            if (const auto value = part(item, name); value.isString() && value.toString().isNotEmpty()) return kind.trimCharactersAtEnd("s") + " \"" + value.toString() + "\"";
        return kind.trimCharactersAtEnd("s");
    }
    static Text join(const Text& label, const Text& next) { return label.isEmpty() ? next : label + " > " + next; }

    Opt merge(const Text& id, const Text& label, const Text& name, const Opt& base, const Opt& mine, const Opt& theirs) {
        if (same(mine, theirs)) return mine;
        if (same(mine, base)) return theirs;
        if (same(theirs, base)) return mine;
        if (mine && theirs) {
            if (obj(*mine) != nullptr && obj(*theirs) != nullptr && (!base || obj(*base) != nullptr))
                return mergeObjects(id, label, name, base ? *base : object(), *mine, *theirs);
            const auto* m = mine->getArray();
            const auto* t = theirs->getArray();
            if (m != nullptr && t != nullptr && (!base || base->getArray() != nullptr)) {
                const auto b = base ? *base->getArray() : juce::Array<Var>{};
                const auto kind = listKind(name, id.upToLastOccurrenceOf("/", false, false).fromLastOccurrenceOf("/", false, false),
                                           !m->isEmpty() ? *m : *t);
                if (kind.isNotEmpty()) return mergeList(id, label, name, kind, b, *m, *t);
                if (base && b.size() == m->size() && m->size() == t->size()) {   // fixed positions: sends, VCA faders, a kit's pads
                    juce::Array<Var> out;
                    for (int i = 0; i < m->size(); ++i)
                        out.add(*merge(id + "/" + Text(i), join(label, Text(i + 1)), name, b.getReference(i), m->getReference(i), t->getReference(i)));
                    return Opt(Var(out));
                }
            }
        }
        return conflict(id, label, mine, theirs);
    }
    Opt mergeObjects(const Text& id, const Text& label, const Text& name, const Var& base, const Var& mine, const Var& theirs) {
        std::vector<juce::Identifier> names;
        std::set<Text> seen;
        for (const auto* side : {&mine, &theirs, &base})
            for (const auto& p : obj(*side)->getProperties())
                if (seen.insert(p.name.toString()).second) names.push_back(p.name);
        auto out = object();
        const auto pick = [](const Var& v, const juce::Identifier& n) { return obj(v)->hasProperty(n) ? Opt(obj(v)->getProperty(n)) : Opt(); };
        for (const auto& n : names) {
            const auto key = n.toString();
            // Carried along, not merged.
            if (key == "@label" || key == "@clip") { set(out, n, obj(mine)->hasProperty(n) ? obj(mine)->getProperty(n) : obj(theirs)->getProperty(n)); continue; }
            const bool shown = key != "settings" && key != "cells" && key != "plugins";
            auto childId = id + "/" + key;
            auto childLabel = shown || name == "plugins" ? join(label, key) : label;
            if (name == "cells") {
                childLabel = join(label, key.startsWithChar('b') ? "scene " + Text(key.substring(1).getIntValue() + 1) : Text("added scene"));
                // Linked cells hold one clip: one choice covers every cell that shares it.
                const auto link = get(obj(mine)->getProperty(n), "link").toString();
                if (link.startsWith("shared ")) childId = "link/" + link;
            }
            // A "next number to hand out" counter takes the larger value: two copies moving it is not a disagreement.
            if (key == "nextTrackId" || (key == "next" && name == "trackFolders")) {
                const auto number = [](const Var& v) { return v.isString() ? v.toString().getHexValue64() : static_cast<juce::int64>(v); };
                const auto m = pick(mine, n), t = pick(theirs, n);
                if (m || t) set(out, n, !t || (m && number(*m) >= number(*t)) ? *m : *t);
                continue;
            }
            const auto value = merge(childId, childLabel, key, pick(base, n), pick(mine, n), pick(theirs, n));
            if (value) set(out, n, *value);
        }
        return Opt(out);
    }
    Var mergeList(const Text& id, const Text& label, const Text& name, const Text& kind, const juce::Array<Var>& base, const juce::Array<Var>& mine, const juce::Array<Var>& theirs) {
        const std::array<juce::Array<Var>, 3> lists{base, mine, theirs};
        // Keyed lists carry their keys already; other lists are matched here.
        const auto keys = keysFor(lists, [&](const Var& item, int, int) { return signatures(kind, item); },
                                  [&](const Var& item) { const auto s = signatures(kind, item); return s.size() > 1 && kind != "points" && kind != "markers" && kind != "ranges" ? s[1] : s.front(); });
        std::array<std::map<Text, Var>, 3> byKey;
        for (std::size_t s = 0; s < 3; ++s)
            for (std::size_t i = 0; i < keys[s].size(); ++i) byKey[s][keys[s][i]] = lists[s].getReference(static_cast<int>(i));
        // Order: mine's, unless only theirs reordered the shared items; the other side's additions follow their neighbour.
        const auto shared = [&](std::size_t s) {
            std::vector<Text> out;
            for (const auto& k : keys[s]) if (byKey[1].count(k) && byKey[2].count(k) && byKey[0].count(k)) out.push_back(k);
            return out;
        };
        const std::size_t first = shared(1) == shared(0) && shared(2) != shared(0) ? 2 : 1, second = 3 - first;
        auto order = keys[first];
        for (std::size_t i = 0; i < keys[second].size(); ++i) {
            const auto& k = keys[second][i];
            if (byKey[first].count(k)) continue;
            auto where = order.begin();
            if (i > 0) { where = std::find(order.begin(), order.end(), keys[second][i - 1]); if (where != order.end()) ++where; }
            order.insert(where, k);
        }
        for (const auto& k : keys[0]) if (!byKey[1].count(k) && !byKey[2].count(k)) order.push_back(k);
        juce::Array<Var> out;
        const auto find = [&](std::size_t s, const Text& k) { const auto it = byKey[s].find(k); return it != byKey[s].end() ? Opt(it->second) : Opt(); };
        for (const auto& k : order) {
            const auto b = find(0, k), m = find(1, k), t = find(2, k);
            const auto& sample = m ? *m : t ? *t : *b;
            const auto value = merge(id + "/" + k, join(label, describe(kind == "keyed" ? name : kind, sample)), kind, b, m, t);
            if (value) out.add(*value);
        }
        if (const auto* by = orderOf(kind))
            std::stable_sort(out.begin(), out.end(), [by](const Var& x, const Var& y) { return static_cast<double>(part(x, by)) < static_cast<double>(part(y, by)); });
        return Var(out);
    }
};

// --- Positions to identities and back ------------------------------------------------------------------------------
// One saved file, parsed and written again so every side is in the current format with the same spellings.
inline bool canonical(const juce::String& text, const char* which, Var& out, juce::String& error) {
    SessionProjectData data;
    juce::String why;
    if (!parseSessionProject(text, data, why)) { error = Text(which) + ": " + why; return false; }
    out = juce::JSON::parse(serializeSessionProject(data));
    if (obj(out) == nullptr) { error = Text(which) + ": the project could not be read."; return false; }
    return true;
}
inline Text hexId(std::uint64_t value) { return instanceIdString(value); }

// Every plugin effect's sidechain that names a Session track, changed by `change`.
inline void eachTrackSidechain(const Var& node, const std::function<void(const Var&)>& change) {
    if (const auto* o = obj(node)) {
        if (o->hasProperty("sidechain")) {
            const auto from = o->getProperty("sidechainFrom").toString();
            if (from != "bus" && from != "return") change(node);
        }
        for (const auto& p : o->getProperties()) eachTrackSidechain(p.value, change);
    } else if (const auto* a = node.getArray()) for (const auto& v : *a) eachTrackSidechain(v, change);
}
inline bool sceneTarget(const Var& mapping) { const auto t = get(mapping, "target").toString(); return t == "scene" || t == "clip"; }
// Every list of saved clips that is one clip per scene, and every clip in the grid.
inline void eachClip(const Var& root, const std::function<void(const Var&, int scene)>& visit) {
    const auto scenes = items(root, "scenes");
    for (int s = 0; s < scenes.size(); ++s) if (const auto* row = scenes[s].getArray()) for (const auto& clip : *row) visit(clip, s);
    for (const auto& playlist : items(root, "sessionPlaylists")) {
        const auto column = items(playlist, "column");
        for (int s = 0; s < column.size(); ++s) visit(column[s], s);
    }
}

// Gives theirs' additions fresh ids where mine added something else under the same id: two copies made from one base
// hand out the same next track id (and Channel Rack lane) for different things.
inline void separateAddedIds(const std::array<Var, 3>& roots) {
    const auto registry = [](const Var& root) { return items(get(root, "trackRegistry"), "entries"); };
    const auto slotContent = [](const Var& root, const Var& entry) {
        const int role = static_cast<int>(get(entry, "role")), slot = static_cast<int>(get(entry, "slot"));
        if (role == 0) return json(at(items(root, "trackSettings"), slot)) + json(at(items(root, "plugins"), slot));
        if (role == 1) return json(at(items(get(root, "channelRack"), "channels"), slot));
        return Text(role) + "/" + Text(slot);
    };
    std::set<Text> inBase;
    for (const auto& e : registry(roots[0])) inBase.insert(get(e, "id").toString());
    std::map<Text, Text> minesAdded;
    std::uint64_t next = 0;
    for (const auto& root : roots) next = std::max(next, static_cast<std::uint64_t>(get(get(root, "trackRegistry"), "next").toString().getHexValue64()));
    for (const auto& e : registry(roots[1])) if (!inBase.count(get(e, "id").toString())) minesAdded[get(e, "id").toString()] = slotContent(roots[1], e);
    std::map<Text, Text> renamed;
    for (const auto& e : registry(roots[2])) {
        const auto id = get(e, "id").toString();
        const auto found = minesAdded.find(id);
        if (found == minesAdded.end() || found->second == slotContent(roots[2], e)) continue;
        renamed[id] = Text(library::toHex(next++));
        set(e, "id", renamed[id]);
    }
    const auto& theirs = roots[2];
    set(get(theirs, "trackRegistry"), "next", Text(library::toHex(next)));
    const auto rename = [&](const Var& holder, const char* name) {
        if (const auto found = renamed.find(get(holder, name).toString()); found != renamed.end()) set(holder, name, found->second);
    };
    for (const auto& settings : items(theirs, "trackSettings")) rename(settings, "auxSource");
    for (const auto& m : items(theirs, "controllerMappings")) rename(m, "track");
    for (const auto& s : items(get(theirs, "automationLinks"), "stamps")) rename(s, "track");
    for (const char* name : {"macroAutomation", "mixAutomation"})
        for (const auto& lane : items(get(theirs, "timeline"), name)) rename(lane, "track");
    const auto folders = get(theirs, "trackFolders");
    for (const auto& folder : items(folders, "folders"))
        if (auto* members = get(folder, "members").getArray())
            for (auto& member : *members) if (const auto found = renamed.find(member.toString()); found != renamed.end()) member = found->second;

    // Track folders are numbered the same way.
    const auto folderList = [](const Var& root) { return items(get(root, "trackFolders"), "folders"); };
    std::set<int> baseFolders;
    std::map<int, Text> mineFolders;
    int nextFolder = 1;
    for (const auto& root : roots) for (const auto& f : folderList(root)) nextFolder = std::max(nextFolder, static_cast<int>(get(f, "id")) + 1);
    for (const auto& f : folderList(roots[0])) baseFolders.insert(static_cast<int>(get(f, "id")));
    for (const auto& f : folderList(roots[1])) if (!baseFolders.count(static_cast<int>(get(f, "id")))) mineFolders[static_cast<int>(get(f, "id"))] = json(f);
    for (const auto& f : folderList(theirs)) {
        const auto found = mineFolders.find(static_cast<int>(get(f, "id")));
        if (found == mineFolders.end() || found->second == json(f)) continue;
        set(f, "id", nextFolder++);
        set(folders, "next", std::max(nextFolder, static_cast<int>(get(folders, "next"))));
    }

    // Channel Rack lanes.
    const auto channels = [](const Var& root) { return items(get(root, "channelRack"), "channels"); };
    std::set<Text> baseLanes;
    for (const auto& c : channels(roots[0])) baseLanes.insert(get(c, "lane").toString());
    std::map<Text, Text> mineLanes;
    std::uint64_t nextLane = 1;
    for (const auto& root : roots) for (const auto& c : channels(root)) nextLane = std::max(nextLane, static_cast<std::uint64_t>(get(c, "lane").toString().getHexValue64()) + 1);
    for (const auto& c : channels(roots[1])) if (!baseLanes.count(get(c, "lane").toString())) mineLanes[get(c, "lane").toString()] = without(c, {"output"});
    for (const auto& c : channels(theirs)) {
        const auto lane = get(c, "lane").toString();
        const auto found = mineLanes.find(lane);
        if (found == mineLanes.end() || found->second == without(c, {"output"})) continue;
        const Text fresh(library::toHex(nextLane++));
        for (const auto& m : items(theirs, "channelMacros")) if (get(m, "lane").toString().getHexValue64() == lane.getHexValue64()) set(m, "lane", hexId(static_cast<std::uint64_t>(fresh.getHexValue64())));
        set(c, "lane", fresh);
    }
}
inline std::uint64_t laneNumber(const Var& lane) { return static_cast<std::uint64_t>(lane.toString().getHexValue64()); }

// Re-keys the three files. After this nothing refers to a track, scene or pattern by position.
inline std::array<Var, 3> keyed(const std::array<Var, 3>& roots) {
    separateAddedIds(roots);
    std::array<std::map<int, Text>, 3> trackId;            // slot -> id
    for (std::size_t s = 0; s < 3; ++s)
        for (const auto& e : items(get(roots[s], "trackRegistry"), "entries"))
            if (static_cast<int>(get(e, "role")) == 0) trackId[s][static_cast<int>(get(e, "slot"))] = get(e, "id").toString();
    std::set<Text> baseTracks;
    for (const auto& [slot, id] : trackId[0]) baseTracks.insert(id);

    // Scenes and patterns: matched by content against the base, then by name, then by place.
    std::array<juce::Array<Var>, 3> scenes, patterns;
    for (std::size_t s = 0; s < 3; ++s) {
        const auto& root = roots[s];
        const auto names = items(root, "sceneNames"), follows = items(root, "sceneFollows"), triggers = items(root, "sceneTriggers");
        const auto grid = items(root, "scenes");
        for (int i = 0; i < grid.size(); ++i) {
            auto scene = object();
            set(scene, "name", at(names, i));
            if (i < follows.size()) set(scene, "follow", follows[i]);
            if (i < triggers.size()) set(scene, "trigger", triggers[i]);
            Text content;
            std::map<Text, Text> byTrack;
            if (const auto* row = grid[i].getArray())
                for (int t = 0; t < row->size(); ++t) if (baseTracks.count(trackId[s][t])) byTrack[trackId[s][t]] = without(row->getReference(t), {"link"});
            for (const auto& [id, clip] : byTrack) if (clip.contains("\"notes\": []") == false || clip.contains("\"audioFilePath\": \"\"") == false) content << id << clip;
            set(scene, "@content", content);
            scenes[s].add(scene);
        }
        for (const auto& p : items(get(root, "channelRack"), "patterns")) patterns[s].add(p);
    }
    const auto sceneKeys = keysFor(scenes,
        [](const Var& scene, int i, int) {
            const auto name = get(scene, "name").toString();
            const auto content = get(scene, "@content").toString();
            return Signatures{json(scene), content.isNotEmpty() ? content : Text(), name.isNotEmpty() ? name : Text(), Text(i)};
        },
        [](const Var& scene) { return without(scene, {}); });
    std::array<std::map<Text, int>, 3> rackClipPattern;   // saved pattern id -> index
    for (std::size_t s = 0; s < 3; ++s)
        for (int i = 0; i < patterns[s].size(); ++i) rackClipPattern[s][hexId(laneNumber(get(patterns[s][i], "clip")))] = i;
    const auto patternKeys = keysFor(patterns,
        [](const Var& p, int i, int) { return Signatures{without(p, {"clip"}), get(p, "name").toString(), Text(i)}; },
        [](const Var& p) { return without(p, {"clip"}); });
    const auto sceneKey = [&](std::size_t s, const Var& index) {
        const int i = static_cast<int>(index);
        return i >= 0 && i < static_cast<int>(sceneKeys[s].size()) ? Var(sceneKeys[s][static_cast<std::size_t>(i)]) : index;
    };
    const auto patternKey = [&](std::size_t s, int i) {
        return i >= 0 && i < static_cast<int>(patternKeys[s].size()) ? Var(patternKeys[s][static_cast<std::size_t>(i)]) : Var(i);
    };

    // Links are numbers handed out as a file is loaded: keep only which clips share one (cells and Session playlist
    // columns alike), named by the first cell of them.
    for (std::size_t s = 0; s < 3; ++s) {
        std::map<Text, std::vector<Var>> groups;
        std::map<Text, Text> firsts;
        const auto note = [&](const Var& clip, const Text& where) {
            if (!has(clip, "link")) return;
            const auto link = get(clip, "link").toString();
            groups[link].push_back(clip);
            if (!firsts.count(link) || where < firsts[link]) firsts[link] = where;
        };
        const auto grid = items(roots[s], "scenes");
        for (int scene = 0; scene < grid.size(); ++scene)
            if (const auto* row = grid[scene].getArray())
                for (int t = 0; t < row->size(); ++t) note(row->getReference(t), "cell " + trackId[s][t] + ":" + sceneKeys[s][static_cast<std::size_t>(scene)]);
        for (const auto& playlist : items(roots[s], "sessionPlaylists")) {
            const auto column = items(playlist, "column");
            for (int scene = 0; scene < column.size(); ++scene)
                note(column[scene], "playlist " + trackId[s][static_cast<int>(get(playlist, "track"))] + ":" + get(playlist, "name").toString()
                                        + ":" + sceneKeys[s][static_cast<std::size_t>(scene)]);
        }
        for (const auto& [link, clips] : groups) for (const auto& clip : clips) set(clip, "link", clips.size() > 1 ? "shared " + firsts[link] : Text("own"));
    }

    // Kit lists are 16 or 128 pads long, and the pad sounds are written only once changed: bring all three to one shape.
    int pads = 0;
    bool anyDrumPads = false;
    for (const auto& root : roots) {
        for (const auto& kit : items(root, "drumPaths")) if (const auto* a = kit.getArray()) pads = std::max(pads, a->size());
        anyDrumPads = anyDrumPads || has(root, "drumPads");
    }
    SessionProjectData reference(2, 1);
    reference.drumPaths[0][static_cast<std::size_t>(drumPadCount - 1)] = "x";
    reference.drumPads[0][static_cast<std::size_t>(drumPadCount - 1)].volume = 0.5f;
    const auto plain = juce::JSON::parse(serializeSessionProject(reference));
    const auto padded = [&](const Var& kit, const char* name) {
        juce::Array<Var> out = kit.getArray() != nullptr ? *kit.getArray() : juce::Array<Var>{};
        const auto defaults = at(items(plain, name), 1);
        for (int p = out.size(); p < pads; ++p) out.add(defaults.getArray() != nullptr ? (*defaults.getArray())[p] : Var());
        return Var(out);
    };

    std::array<Var, 3> result;
    for (std::size_t s = 0; s < 3; ++s) {
        const auto root = roots[s].clone();
        const auto timeline = get(root, "timeline");
        const auto settings = items(root, "trackSettings"), plugins = items(root, "plugins"), grid = items(root, "scenes");
        const auto rack = get(root, "channelRack");
        const auto channels = items(rack, "channels");
        const auto idOfSlot = [&](const Var& slot) {
            const auto found = trackId[s].find(static_cast<int>(slot));
            return found != trackId[s].end() ? Var(found->second) : slot;
        };
        for (const auto& rackVar : {get(root, "plugins"), get(root, "masterPlugins"), get(root, "returns"), get(root, "buses"), get(root, "channelMacros")})
            eachTrackSidechain(rackVar, [&](const Var& effect) { set(effect, "sidechain", idOfSlot(get(effect, "sidechain"))); });
        eachClip(root, [&](const Var& clip, int) {
            if (!has(clip, "rackClip")) return;
            const auto found = rackClipPattern[s].find(get(clip, "rackClip").toString());
            if (found != rackClipPattern[s].end()) set(clip, "rackClip", patternKey(s, found->second));
        });
        for (const auto& mapping : items(root, "controllerMappings"))
            if (sceneTarget(mapping) && has(mapping, "slot")) set(mapping, "slot", sceneKey(s, get(mapping, "slot")));

        // Song: placement clips move into the region that plays them; cell regions name a scene key, rack regions a pattern key.
        std::map<Text, Var> placed;
        for (const auto& clip : items(root, "placementClips")) {
            const auto copy = clip.clone(); drop(copy, "id"); drop(copy, "link");
            placed[get(clip, "id").toString()] = copy;
        }
        const auto versions = items(timeline, "playlists");
        std::map<int, juce::Array<Var>> trackRegions, trackVersions;
        juce::Array<Var> patternRegions;
        for (const auto& region : items(timeline, "regions")) {
            if (has(region, "version")) set(region, "version", get(at(versions, static_cast<int>(get(region, "version")) - 1), "name"));
            if (has(region, "clip")) { set(region, "content", placed[get(region, "clip").toString()]); drop(region, "clip"); }
            if (has(region, "lane")) {
                set(region, "source", patternKey(s, static_cast<int>(get(region, "source"))));
                drop(region, "rackClip");
                patternRegions.add(region);
            } else {
                const int row = static_cast<int>(get(region, "row"));
                if (!has(region, "content")) set(region, "source", sceneKey(s, get(region, "source")));
                drop(region, "row");
                trackRegions[row].add(region);
            }
        }
        for (const auto& v : versions) { const int row = static_cast<int>(get(v, "row")); drop(v, "row"); trackVersions[row].add(v); }
        const auto lanesOf = [&](const char* name, const Var& wanted) {
            juce::Array<Var> out;
            for (const auto& lane : items(timeline, name))
                if (get(lane, "track") == wanted) { const auto copy = lane.clone(); drop(copy, "track"); out.add(copy); }
            return Var(out);
        };

        juce::Array<Var> tracks;
        for (int t = 0; t < settings.size(); ++t) {
            const Text id = trackId[s][t];
            auto track = object();
            set(track, "@key", id);
            set(track, "@label", get(settings[t], "name").toString().isNotEmpty() ? get(settings[t], "name") : Var(Text(t + 1)));
            set(track, "settings", settings[t]);
            set(track, "plugins", at(plugins, t));
            set(track, "drumPaths", padded(at(items(root, "drumPaths"), t), "drumPaths"));
            set(track, "drumSlices", padded(at(items(root, "drumSlices"), t), "drumSlices"));
            if (anyDrumPads) set(track, "drumPads", padded(at(items(root, "drumPads"), t), "drumPads"));
            if (has(settings[t], "freezeScene") && static_cast<int>(get(settings[t], "freezeScene")) >= 0)
                set(settings[t], "freezeScene", sceneKey(s, get(settings[t], "freezeScene")));
            auto cells = object();
            for (int i = 0; i < grid.size(); ++i)
                set(cells, sceneKeys[s][static_cast<std::size_t>(i)], at(*grid[i].getArray(), t));
            set(track, "cells", cells);
            set(track, "regions", Var(trackRegions[t]));
            set(track, "playlists", Var(trackVersions[t]));
            set(track, "automation", lanesOf("automation", Var(t)));
            set(track, "midiFxAutomation", lanesOf("midiFxAutomation", Var(t)));
            set(track, "macroAutomation", lanesOf("macroAutomation", Var(id)));
            juce::Array<Var> sessionPlaylists;
            for (const auto& playlist : items(root, "sessionPlaylists")) {
                if (static_cast<int>(get(playlist, "track")) != t) continue;
                const auto copy = playlist.clone(); drop(copy, "track");
                if (has(copy, "column")) {
                    auto column = object();
                    const auto clips = items(copy, "column");
                    for (int i = 0; i < clips.size(); ++i) set(column, sceneKeys[s][static_cast<std::size_t>(i)], clips[i]);
                    set(copy, "column", column);
                }
                sessionPlaylists.add(copy);
            }
            set(track, "sessionPlaylists", Var(sessionPlaylists));
            tracks.add(track);
        }
        set(root, "tracks", Var(tracks));

        juce::Array<Var> sceneList;
        for (int i = 0; i < scenes[s].size(); ++i) {
            const auto scene = scenes[s][i].clone(); drop(scene, "@content");
            set(scene, "@key", sceneKeys[s][static_cast<std::size_t>(i)]);
            sceneList.add(scene);
        }
        set(root, "scenes", Var(sceneList));

        // Channel Rack: channels keyed by lane, each with its steps and notes in every pattern.
        juce::Array<Var> channelList, patternList;
        for (int c = 0; c < channels.size(); ++c) {
            const auto channel = channels[c].clone();
            const auto lane = laneNumber(get(channel, "lane"));
            set(channel, "@key", hexId(lane));
            set(channel, "@label", get(channel, "name"));
            drop(channel, "lane");
            set(channel, "output", idOfSlot(get(channel, "output")));
            if (has(channel, "layers")) {
                juce::Array<Var> layers;
                for (const auto& row : items(channel, "layers")) layers.add(hexId(laneNumber(get(at(channels, static_cast<int>(row)), "lane"))));
                set(channel, "layers", Var(layers));
            }
            auto steps = object(), rowLengths = object(), rowRates = object(), notes = object();
            for (int p = 0; p < patterns[s].size(); ++p) {
                const Text key = patternKeys[s][static_cast<std::size_t>(p)];
                auto mine = object();
                for (const auto& step : items(patterns[s][p], "steps"))
                    if (const auto* a = step.getArray(); a != nullptr && static_cast<int>(a->getReference(0)) == c) {
                        juce::Array<Var> rest = *a; rest.removeRange(0, 2);
                        set(mine, Text(static_cast<int>(a->getReference(1))), Var(rest));
                    }
                set(steps, key, mine);
                for (const auto& pair : items(patterns[s][p], "rowLengths")) if (static_cast<int>(pair[0]) == c) set(rowLengths, key, pair[1]);
                for (const auto& pair : items(patterns[s][p], "rowRates")) if (static_cast<int>(pair[0]) == c) set(rowRates, key, pair[1]);
                for (const auto& row : items(patterns[s][p], "noteRows"))
                    if (static_cast<int>(get(row, "channel")) == c) set(notes, key, get(row, "notes"));
            }
            auto perPattern = object();
            set(channel, "steps", steps); set(channel, "rowLengths", rowLengths); set(channel, "rowRates", rowRates);
            for (const auto& key : patternKeys[s]) if (!has(notes, key.toRawUTF8())) set(notes, key, list());
            set(channel, "rowNotes", notes);
            for (const auto& entry : items(root, "channelMacros")) if (laneNumber(get(entry, "lane")) == lane) set(channel, "rack", get(entry, "rack"));
            for (const auto& e : items(get(root, "trackRegistry"), "entries"))
                if (static_cast<int>(get(e, "role")) == 1 && static_cast<int>(get(e, "slot")) == c) set(channel, "owner", get(e, "id"));
            channelList.add(channel);
        }
        for (int p = 0; p < patterns[s].size(); ++p) {
            auto pattern = object();
            set(pattern, "@key", patternKeys[s][static_cast<std::size_t>(p)]);
            set(pattern, "name", get(patterns[s][p], "name"));
            set(pattern, "length", get(patterns[s][p], "length"));
            set(pattern, "@clip", get(patterns[s][p], "clip"));
            patternList.add(pattern);
        }
        set(rack, "channels", Var(channelList));
        set(rack, "patterns", Var(patternList));

        auto owners = object();   // returns, buses and the master keep their slot
        for (const auto& e : items(get(root, "trackRegistry"), "entries"))
            if (static_cast<int>(get(e, "role")) >= 2) set(owners, get(e, "role").toString() + ":" + get(e, "slot").toString(), get(e, "id"));
        set(root, "owners", owners);
        set(root, "nextTrackId", get(get(root, "trackRegistry"), "next"));
        set(timeline, "patternRegions", Var(patternRegions));
        // Lanes no Session track owns (a Channel Rack channel's macros, say) stay beside the tracks'.
        auto others = object();
        const auto isTrack = [&](const Var& owner) {
            if (owner.isString()) return std::any_of(trackId[s].begin(), trackId[s].end(), [&](const auto& t) { return t.second == owner.toString(); });
            return static_cast<int>(owner) >= 0 && static_cast<int>(owner) < settings.size();
        };
        for (const char* name : {"automation", "midiFxAutomation", "macroAutomation"}) {
            juce::Array<Var> loose;
            for (const auto& lane : items(timeline, name)) if (!isTrack(get(lane, "track"))) loose.add(lane);
            set(others, name, Var(loose));
        }
        set(timeline, "others", others);
        for (const char* name : {"regions", "playlists", "automation", "midiFxAutomation", "macroAutomation"}) drop(timeline, name);
        for (const char* name : {"trackRegistry", "trackReferences", "trackSettings", "plugins", "drumPaths", "drumSlices", "drumPads",
                                 "sessionPlaylists", "sceneNames", "sceneFollows", "sceneTriggers", "channelMacros", "placementClips",
                                 "selectedTrack", "selectedScene"})
            drop(root, name);
        drop(rack, "selectedPattern"); drop(rack, "nameColumnWidth");
        result[s] = root;
    }
    return result;
}

// Puts a merged, keyed tree back into a saved project. `views` supplies what is not merged (selection, column width).
inline Var positional(const Var& merged, const Var& views, const std::array<Var, 3>& keyedSides) {
    const auto root = merged.clone();
    const auto timeline = get(root, "timeline");
    const auto rack = get(root, "channelRack");
    const auto tracks = items(root, "tracks"), channels = items(rack, "channels");
    auto scenes = items(root, "scenes");
    auto patterns = items(rack, "patterns");

    // A clip or region that outlived the deletion of its scene (the other side changed it) brings the scene back.
    const auto revive = [&](juce::Array<Var>& keep, const Text& key, bool isScene) {
        for (const auto& k : keep) if (get(k, "@key").toString() == key) return;
        for (const std::size_t s : {std::size_t{2}, std::size_t{1}})
            for (const auto& item : isScene ? items(keyedSides[s], "scenes") : items(get(keyedSides[s], "channelRack"), "patterns"))
                if (get(item, "@key").toString() == key) { keep.add(item); return; }
    };
    for (const auto& track : tracks)
        if (const auto* cells = obj(get(track, "cells")))
            for (const auto& p : cells->getProperties()) {
                revive(scenes, p.name.toString(), true);
                if (has(p.value, "rackClip")) revive(patterns, get(p.value, "rackClip").toString(), false);
            }
    for (const auto& region : items(timeline, "patternRegions")) revive(patterns, get(region, "source").toString(), false);

    std::map<Text, int> slotOf, sceneOf, patternOf, rowOfLane;
    for (int t = 0; t < tracks.size(); ++t) slotOf[get(tracks[t], "@key").toString()] = t;
    for (int i = 0; i < scenes.size(); ++i) sceneOf[get(scenes[i], "@key").toString()] = i;
    for (int i = 0; i < patterns.size(); ++i) patternOf[get(patterns[i], "@key").toString()] = i;
    for (int c = 0; c < channels.size(); ++c) rowOfLane[get(channels[c], "@key").toString()] = c;
    const auto lookup = [](const std::map<Text, int>& map, const Var& key, int missing) {
        const auto found = map.find(key.toString());
        return found != map.end() ? found->second : missing;
    };

    // Track ids: the merged tracks', the channels', and the slots'. Anything used twice gets a new one.
    std::uint64_t next = static_cast<std::uint64_t>(get(root, "nextTrackId").toString().getHexValue64());
    std::set<Text> usedIds;
    juce::Array<Var> entries;
    const auto enter = [&](Text id, int role, int slot) {
        if (id.isEmpty() || !usedIds.insert(id).second) { id = Text(library::toHex(next++)); usedIds.insert(id); }
        next = std::max(next, static_cast<std::uint64_t>(id.getHexValue64()) + 1);
        auto e = object();
        set(e, "id", id); set(e, "role", role); set(e, "slot", slot);
        entries.add(e);
    };
    for (int t = 0; t < tracks.size(); ++t) enter(get(tracks[t], "@key").toString(), 0, t);
    for (int c = 0; c < channels.size(); ++c) enter(get(channels[c], "owner").toString(), 1, c);
    const auto owners = get(root, "owners");
    const auto slotOwner = [&](int role, int slot) { enter(get(owners, (Text(role) + ":" + Text(slot)).toRawUTF8()).toString(), role, slot); };
    slotOwner(2, 0);
    for (const auto& ret : items(root, "returns")) slotOwner(3, static_cast<int>(get(ret, "slot")));
    for (const auto& bus : items(root, "buses")) slotOwner(4, static_cast<int>(get(bus, "slot")));
    auto registry = object();
    set(registry, "next", Text(library::toHex(next))); set(registry, "entries", Var(entries));
    set(root, "trackRegistry", registry);

    // A pattern keeps its clip identity; one that two patterns were given gets another.
    std::vector<std::uint64_t> patternClips;
    std::uint64_t highestClip = 0;
    for (const auto& p : patterns) highestClip = std::max(highestClip, laneNumber(get(p, "@clip")));
    for (const auto& p : patterns) {
        auto id = laneNumber(get(p, "@clip"));
        if (id == 0 || std::find(patternClips.begin(), patternClips.end(), id) != patternClips.end()) id = ++highestClip;
        patternClips.push_back(id);
    }

    std::uint64_t nextId = 1;   // links and placement clips are numbered afresh
    std::map<Text, Text> links;
    const auto defaultClip = projectClipToVar(SessionProjectClip{});
    const auto placeClip = [&](const Var& clip) {
        const auto out = clip.isVoid() ? defaultClip.clone() : clip.clone();
        if (has(out, "link")) {
            const auto token = get(out, "link").toString();
            if (token == "own") set(out, "link", hexId(0x10000 + nextId++));
            else { if (!links.count(token)) links[token] = hexId(0x10000 + nextId++); set(out, "link", links[token]); }
        }
        if (has(out, "rackClip")) {
            const int p = lookup(patternOf, get(out, "rackClip"), -1);
            if (p >= 0) set(out, "rackClip", hexId(patternClips[static_cast<std::size_t>(p)])); else drop(out, "rackClip");
        }
        return out;
    };

    juce::Array<Var> settings, plugins, drumPaths, drumSlices, drumPads, sessionPlaylists, regions, versions, automation, fxAutomation, macroAutomation, placements;
    juce::Array<Var> grid;
    for (int i = 0; i < scenes.size(); ++i) {
        juce::Array<Var> row;
        for (int t = 0; t < tracks.size(); ++t)
            row.add(placeClip(get(get(tracks[t], "cells"), get(scenes[i], "@key").toString().toRawUTF8())));
        grid.add(Var(row));
    }
    // Lists the file keeps across all tracks stay in the order the open project has them; additions follow.
    std::map<int, Text> mineOwner;
    for (const auto& e : items(get(views, "trackRegistry"), "entries"))
        if (static_cast<int>(get(e, "role")) == 0) mineOwner[static_cast<int>(get(e, "slot"))] = get(e, "id").toString();
    const auto keepOrder = [&](juce::Array<Var>& list, const juce::Array<Var>& mine, std::initializer_list<const char*> fields) {
        const auto place = [&](const Var& item, bool ofMine) {
            Text key;
            for (const char* name : fields) {
                const auto value = get(item, name);
                if ((Text(name) == "track" || Text(name) == "row") && !value.isString() && !value.isVoid()) {
                    const int slot = static_cast<int>(value);
                    if (ofMine) key << mineOwner[slot];
                    else if (slot >= 0 && slot < tracks.size()) key << get(tracks[slot], "@key").toString();
                } else key << value.toString();
                key << "|";
            }
            return key;
        };
        std::map<Text, int> rank;
        for (int i = 0; i < mine.size(); ++i) rank.emplace(place(mine.getReference(i), true), i);
        const auto rankOf = [&](const Var& item) {
            const auto found = rank.find(place(item, false));
            return found != rank.end() ? found->second : mine.size();
        };
        std::stable_sort(list.begin(), list.end(), [&](const Var& x, const Var& y) { return rankOf(x) < rankOf(y); });
    };
    for (int t = 0; t < tracks.size(); ++t)
        for (const auto& v : items(tracks[t], "playlists")) { const auto copy = v.clone(); set(copy, "row", t); versions.add(copy); }
    keepOrder(versions, items(get(views, "timeline"), "playlists"), {"row", "name"});
    std::uint64_t nextPlacement = 1;
    const auto placeRegion = [&](const Var& region) {
        if (!has(region, "content")) return;
        const auto clip = get(region, "content").clone();
        const auto id = hexId(0x20000 + nextPlacement++);
        set(clip, "id", id); set(region, "clip", id); drop(region, "content");
        placements.add(clip);
    };
    for (int t = 0; t < tracks.size(); ++t) {
        const auto& track = tracks[t];
        const auto s = get(track, "settings").clone();
        if (get(s, "freezeScene").isString()) set(s, "freezeScene", lookup(sceneOf, get(s, "freezeScene"), -1));
        if (has(s, "auxSource") && !slotOf.count(get(s, "auxSource").toString())) { drop(s, "auxSource"); drop(s, "auxBus"); }
        settings.add(s);
        plugins.add(get(track, "plugins"));
        drumPaths.add(get(track, "drumPaths")); drumSlices.add(get(track, "drumSlices"));
        if (has(track, "drumPads")) drumPads.add(get(track, "drumPads"));
        for (const auto& region : items(track, "regions")) {
            const auto copy = region.clone();
            set(copy, "row", t);
            if (!has(copy, "content")) set(copy, "source", lookup(sceneOf, get(copy, "source"), 0));
            placeRegion(copy);
            if (has(copy, "version")) {
                const auto wanted = get(copy, "version").toString();
                set(copy, "version", 0);
                for (int v = 0; v < versions.size(); ++v)
                    if (static_cast<int>(get(versions[v], "row")) == t && get(versions[v], "name").toString() == wanted) set(copy, "version", v + 1);
            }
            regions.add(copy);
        }
        for (const auto& lane : items(track, "automation")) { const auto copy = lane.clone(); set(copy, "track", t); automation.add(copy); }
        for (const auto& lane : items(track, "midiFxAutomation")) { const auto copy = lane.clone(); set(copy, "track", t); fxAutomation.add(copy); }
        for (const auto& lane : items(track, "macroAutomation")) { const auto copy = lane.clone(); set(copy, "track", get(track, "@key")); macroAutomation.add(copy); }
        for (const auto& playlist : items(track, "sessionPlaylists")) {
            const auto copy = playlist.clone(); set(copy, "track", t);
            if (has(copy, "column")) {
                juce::Array<Var> column;
                for (int i = 0; i < scenes.size(); ++i) column.add(placeClip(get(get(copy, "column"), get(scenes[i], "@key").toString().toRawUTF8())));
                set(copy, "column", Var(column));
            }
            sessionPlaylists.add(copy);
        }
    }
    for (const auto& region : items(timeline, "patternRegions")) {
        const auto copy = region.clone();
        const int p = lookup(patternOf, get(copy, "source"), -1);
        if (p < 0) continue;
        set(copy, "source", p); set(copy, "rackClip", hexId(patternClips[static_cast<std::size_t>(p)]));
        placeRegion(copy);
        regions.add(copy);
    }

    for (auto [name, into] : {std::pair{"automation", &automation}, std::pair{"midiFxAutomation", &fxAutomation}, std::pair{"macroAutomation", &macroAutomation}})
        for (const auto& lane : items(get(timeline, "others"), name))
            if (!get(lane, "track").isString() || usedIds.count(get(lane, "track").toString())) into->add(lane);   // not a deleted owner's
    drop(timeline, "others");
    keepOrder(regions, items(get(views, "timeline"), "regions"), {"row", "lane", "start", "length", "take", "frozenOriginal"});
    keepOrder(automation, items(get(views, "timeline"), "automation"), {"track", "parameter"});
    keepOrder(fxAutomation, items(get(views, "timeline"), "midiFxAutomation"), {"track", "device", "param"});
    keepOrder(macroAutomation, items(get(views, "timeline"), "macroAutomation"), {"track", "macro"});
    keepOrder(sessionPlaylists, items(views, "sessionPlaylists"), {"track", "name"});

    // Channel Rack back to rows.
    juce::Array<Var> channelList, patternList, macros;
    for (int c = 0; c < channels.size(); ++c) {
        const auto channel = channels[c].clone();
        const auto lane = laneNumber(get(channel, "@key"));
        set(channel, "lane", Text(library::toHex(lane)));
        set(channel, "output", lookup(slotOf, get(channel, "output"), -1));
        if (has(channel, "layers")) {
            juce::Array<Var> rows;
            for (const auto& member : items(channel, "layers")) if (const int row = lookup(rowOfLane, member, -1); row >= 0) rows.add(row);
            set(channel, "layers", Var(rows));
        }
        if (has(channel, "rack")) { auto entry = object(); set(entry, "lane", hexId(lane)); set(entry, "rack", get(channel, "rack")); macros.add(entry); }
        for (const char* name : {"@key", "@label", "steps", "rowLengths", "rowRates", "rowNotes", "rack", "owner"}) drop(channel, name);
        channelList.add(channel);
    }
    for (int p = 0; p < patterns.size(); ++p) {
        const Text key = get(patterns[p], "@key").toString();
        juce::Array<Var> steps, rowLengths, rowRates, noteRows;
        for (int c = 0; c < channels.size(); ++c) {
            if (const auto* byStep = obj(get(get(channels[c], "steps"), key.toRawUTF8()))) {
                std::map<int, Var> sorted;
                for (const auto& p2 : byStep->getProperties()) sorted[p2.name.toString().getIntValue()] = p2.value;
                for (const auto& [step, rest] : sorted) {
                    juce::Array<Var> cell{Var(c), Var(step)};
                    if (const auto* a = rest.getArray()) cell.addArray(*a);
                    steps.add(Var(cell));
                }
            }
            for (auto [name, into] : {std::pair{"rowLengths", &rowLengths}, std::pair{"rowRates", &rowRates}})
                if (has(get(channels[c], name), key.toRawUTF8())) into->add(Var(juce::Array<Var>{Var(c), get(get(channels[c], name), key.toRawUTF8())}));
            auto events = items(get(channels[c], "rowNotes"), key.toRawUTF8());
            if (events.isEmpty()) continue;
            std::set<juce::int64> ids;
            juce::int64 highest = 0;
            for (const auto& e : events) highest = std::max(highest, static_cast<juce::int64>(e[0]));
            for (auto& e : events) {
                e = e.clone();
                if (!ids.insert(static_cast<juce::int64>(e[0])).second) e.getArray()->set(0, Var(++highest));
            }
            auto row = object(); set(row, "channel", c); set(row, "notes", Var(events)); noteRows.add(row);
        }
        auto pattern = object();
        set(pattern, "clip", Text(library::toHex(patternClips[static_cast<std::size_t>(p)])));
        set(pattern, "name", get(patterns[p], "name")); set(pattern, "length", get(patterns[p], "length"));
        set(pattern, "steps", Var(steps));
        if (!rowLengths.isEmpty()) set(pattern, "rowLengths", Var(rowLengths));
        if (!rowRates.isEmpty()) set(pattern, "rowRates", Var(rowRates));
        set(pattern, "noteRows", Var(noteRows));
        patternList.add(pattern);
    }
    set(rack, "channels", Var(channelList)); set(rack, "patterns", Var(patternList));
    const auto selectedPattern = static_cast<int>(get(get(views, "channelRack"), "selectedPattern"));
    set(rack, "selectedPattern", juce::jlimit(0, juce::jmax(0, patternList.size() - 1), selectedPattern));
    set(rack, "nameColumnWidth", get(get(views, "channelRack"), "nameColumnWidth"));

    juce::Array<Var> names, follows, triggers;
    bool anyFollow = false, anyTrigger = false;
    for (const auto& scene : scenes) {
        names.add(get(scene, "name"));
        anyFollow = anyFollow || has(scene, "follow"); anyTrigger = anyTrigger || has(scene, "trigger");
    }
    for (const auto& scene : scenes) {
        if (anyFollow) { auto f = has(scene, "follow") ? get(scene, "follow") : juce::JSON::parse("{\"action\":\"" + Text(followActionName(SceneFollow{}.action)) + "\",\"bars\":" + Text(SceneFollow{}.bars) + "}"); follows.add(f); }
        if (anyTrigger) { auto t = has(scene, "trigger") ? get(scene, "trigger") : object(); if (!has(scene, "trigger")) { set(t, "tempo", static_cast<int>(SceneTrigger{}.tempo)); set(t, "numerator", SceneTrigger{}.numerator); set(t, "denominator", SceneTrigger{}.denominator); } triggers.add(t); }
    }
    for (const auto& mapping : items(root, "controllerMappings"))
        if (sceneTarget(mapping) && has(mapping, "slot")) set(mapping, "slot", lookup(sceneOf, get(mapping, "slot"), 0));
    for (const auto& rackVar : {Var(plugins), get(root, "masterPlugins"), get(root, "returns"), get(root, "buses"), Var(macros)})
        eachTrackSidechain(rackVar, [&](const Var& effect) {
            if (!get(effect, "sidechain").isString()) return;
            const int slot = lookup(slotOf, get(effect, "sidechain"), -1);
            if (slot >= 0) set(effect, "sidechain", slot); else { drop(effect, "sidechain"); drop(effect, "sidechainFrom"); }
        });
    if (const auto folders = get(root, "trackFolders"); obj(folders) != nullptr) {
        juce::Array<Var> kept;
        for (const auto& folder : items(folders, "folders")) {
            juce::Array<Var> members;
            for (const auto& m : items(folder, "members")) if (slotOf.count(m.toString())) members.add(m);
            if (members.isEmpty()) continue;
            set(folder, "members", Var(members));
            kept.add(folder);
        }
        if (kept.isEmpty()) drop(root, "trackFolders"); else set(folders, "folders", Var(kept));
    }

    set(timeline, "regions", Var(regions));
    set(timeline, "automation", Var(automation));
    if (!versions.isEmpty()) set(timeline, "playlists", Var(versions));
    if (!fxAutomation.isEmpty()) set(timeline, "midiFxAutomation", Var(fxAutomation));
    if (!macroAutomation.isEmpty()) set(timeline, "macroAutomation", Var(macroAutomation));
    drop(timeline, "patternRegions");
    set(root, "trackSettings", Var(settings)); set(root, "plugins", Var(plugins));
    set(root, "drumPaths", Var(drumPaths)); set(root, "drumSlices", Var(drumSlices));
    if (!drumPads.isEmpty()) set(root, "drumPads", Var(drumPads));
    if (!sessionPlaylists.isEmpty()) set(root, "sessionPlaylists", Var(sessionPlaylists));
    set(root, "scenes", Var(grid)); set(root, "sceneNames", Var(names));
    if (anyFollow) set(root, "sceneFollows", Var(follows));
    if (anyTrigger) set(root, "sceneTriggers", Var(triggers));
    if (!macros.isEmpty()) set(root, "channelMacros", Var(macros));
    if (!placements.isEmpty()) set(root, "placementClips", Var(placements));
    set(root, "selectedTrack", juce::jlimit(0, juce::jmax(0, tracks.size() - 1), static_cast<int>(get(views, "selectedTrack"))));
    set(root, "selectedScene", juce::jlimit(0, juce::jmax(0, scenes.size() - 1), static_cast<int>(get(views, "selectedScene"))));
    drop(root, "tracks"); drop(root, "owners"); drop(root, "nextTrackId");
    return root;
}
} // namespace detail

inline Result merge(const juce::String& base, const juce::String& mine, const juce::String& theirs, const Choices& takeTheirs = {}) {
    Result out;
    std::array<juce::var, 3> roots;
    if (!detail::canonical(base, "The base project", roots[0], out.error)
        || !detail::canonical(mine, "The open project", roots[1], out.error)
        || !detail::canonical(theirs, "The other project", roots[2], out.error)) return out;
    const auto views = roots[1].clone();
    const auto keyed = detail::keyed(roots);
    detail::Merger merger{takeTheirs, out.conflicts};
    const auto tree = merger.merge("", "", "", keyed[0], keyed[1], keyed[2]);
    const auto file = detail::positional(tree ? *tree : keyed[1], views, keyed);
    SessionProjectData data;
    juce::String why;
    // The track references in the file are positions again only once it is written back, so this first read rebuilds them.
    if (!parseSessionProject(juce::JSON::toString(file), data, why, true)) {
        out.error = "The two sets of changes cannot be combined: " + why;
        return out;
    }
    out.project = serializeSessionProject(data);
    SessionProjectData check;
    if (out.project.isEmpty() || !parseSessionProject(out.project, check, why)) {
        out.error = "The two sets of changes cannot be combined: " + (why.isNotEmpty() ? why : juce::String("the result is not a valid project."));
        return out;
    }
    out.ok = true;
    return out;
}
} // namespace alien::project_merge
