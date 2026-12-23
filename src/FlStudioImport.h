#pragma once

// IMPORT-FLP: reads an FL Studio project (.flp) into the neutral model. Written from published facts about the
// format and from files saved by FL Studio; no code from other parsers. The file is untrusted: every read is
// bounds checked.
//
// Layout: "FLhd" (length 6: format, channel count, ticks per beat), "FLdt" (length), then events. An event's id
// gives its size: under 64 one byte, under 128 two, under 192 four, else a length-prefixed block.
//
// FL's channels become tracks, its patterns scenes (and clips where the playlist puts them), and a mixer insert
// either folds into the one channel that uses it or becomes a group.

#include "DawProjectImport.h"
#include <cstring>
#include <map>
#include <optional>
#include <set>

namespace alien::flstudio {

inline constexpr std::size_t maxFileBytes = 256 * 1024 * 1024;

struct Context {
    std::function<juce::String(const juce::String&)> media;   // a sample path as FL wrote it -> a file, or empty
    std::function<bool(const dawproject::PluginRef&, PluginState&)> plugin;
};

namespace detail {
inline constexpr std::size_t maxItems = 200000;
inline constexpr int maxInserts = 128;

// A bounds-checked little-endian view; reading past the end gives zeros.
struct Bytes {
    const unsigned char* data{};
    std::size_t size{};
    bool holds(std::size_t at, std::size_t count) const { return at <= size && count <= size - at; }
    std::uint64_t number(std::size_t at, int count) const {
        if (!holds(at, static_cast<std::size_t>(count))) return 0;
        std::uint64_t value = 0;
        for (int i = count - 1; i >= 0; --i) value = (value << 8) | data[at + static_cast<std::size_t>(i)];
        return value;
    }
    int u8(std::size_t at) const { return static_cast<int>(number(at, 1)); }
    int u16(std::size_t at) const { return static_cast<int>(number(at, 2)); }
    std::uint32_t u32(std::size_t at) const { return static_cast<std::uint32_t>(number(at, 4)); }
    std::int32_t i32(std::size_t at) const { return static_cast<std::int32_t>(u32(at)); }
    double f32(std::size_t at) const {
        const auto raw = u32(at); float value; std::memcpy(&value, &raw, 4);
        return std::isfinite(value) ? value : 0.0;
    }
    double f64(std::size_t at) const {
        const auto raw = number(at, 8); double value; std::memcpy(&value, &raw, 8);
        return std::isfinite(value) ? value : 0.0;
    }
    Bytes part(std::size_t at, std::size_t count) const { return holds(at, count) ? Bytes{data + at, count} : Bytes{}; }
};

struct Note { double start{}, length{}; int channel{}, key{}; float velocity{}; bool slide{}; };
struct Pattern { juce::String name; double length{}; std::vector<Note> notes; };
struct Channel {
    int type{}, insert{};
    bool enabled{true};
    juce::String name, internalName, sample, pluginName, pluginVendor;
    int pan{6400}, volume{10000};
    std::vector<std::pair<double, double>> automation;   // beat within the clip, value 0 to 1
};
struct Item { double position{}, length{}, offset{}; int index{}; };
struct Target { int channel{}, param{}, destination{}; };
struct Effect { juce::String name, internalName, vendor; bool vst{}; };
struct Insert {
    juce::String name;
    int volume{12800}, pan{};
    std::vector<int> routes;
    std::map<int, int> sends;
    std::vector<Effect> effects;
};

struct Parser {
    const Context& context;
    foreign::Project& out;
    double ppq{96};
    int major{}, minor{};
    bool wide{true};   // strings are UTF-16 from FL 11.5
    std::map<int, Pattern> patterns;
    std::map<int, Channel> channels;
    std::vector<Insert> inserts;
    std::vector<Item> items;
    std::vector<Target> targets;
    std::size_t count{};

    int channel{-1}, pattern{1}, arrangement{-1};
    Insert pending;          // the insert being read; it is complete at its routing event
    Effect slot;             // the insert slot being read
    double marker{-1};

    void say(const juce::String& text) { out.notes.addIfNotAlreadyThere(text); }
    bool room() { if (++count <= maxItems) return true; say("The project holds more than can be read; the rest was left out."); return false; }

    juce::String text(Bytes b) const {
        juce::String result;
        const auto length = std::min<std::size_t>(b.size, 4096);
        if (wide) {
            for (std::size_t i = 0; i + 1 < length; i += 2) {
                const int c = b.u16(i);
                if (c == 0) break;
                result << juce::String::charToString(static_cast<juce::juce_wchar>(c >= 0xd800 && c < 0xe000 ? '?' : c));
            }
        } else
            for (std::size_t i = 0; i < length && b.data[i] != 0; ++i) result << juce::String::charToString(static_cast<juce::juce_wchar>(b.data[i]));
        return result;
    }

    // The plugin a VST wrapper's data names: records of {u32 id, u64 length, bytes} after a u32 marker.
    static void wrapper(Bytes b, juce::String& name, juce::String& vendor) {
        for (std::size_t at = 4; b.holds(at, 12);) {
            const auto id = b.u32(at);
            const auto length = b.number(at + 4, 8);
            at += 12;
            if (length > b.size - at) return;
            if (id == 54 || id == 56) {
                const auto value = juce::String::fromUTF8(reinterpret_cast<const char*>(b.data + at),
                                                          static_cast<int>(std::min<std::uint64_t>(length, 256)));
                (id == 54 ? name : vendor) = value.trim();
            }
            at += static_cast<std::size_t>(length);
        }
    }

    void notes(Bytes b) {
        auto& p = patterns[pattern];
        for (std::size_t at = 0; b.holds(at, 24) && room(); at += 24) {
            Note n;
            n.start = b.u32(at) / ppq;
            n.slide = (b.u16(at + 4) & 0x08) != 0;
            n.channel = b.u16(at + 6);
            n.length = b.u32(at + 8) / ppq;
            n.key = b.u16(at + 12);
            n.velocity = static_cast<float>(std::clamp(b.u8(at + 21) / 128.0, 1.0 / 127.0, 1.0));
            p.notes.push_back(n);
        }
    }

    // The playlist's record grew over FL's versions; the size that puts 0x5000 at byte 4 of every record is it.
    void playlist(Bytes b) {
        std::size_t stride = 0;
        for (const std::size_t candidate : {std::size_t{88}, std::size_t{80}, std::size_t{60}, std::size_t{32}}) {
            if (b.size == 0 || b.size % candidate != 0) continue;
            bool every = true;
            for (std::size_t at = 0; at < b.size && every; at += candidate) every = b.u16(at + 4) == 0x5000;
            if (every) { stride = candidate; break; }
        }
        if (stride == 0) { if (b.size != 0) say("The playlist is in a layout this import does not know."); return; }
        for (std::size_t at = 0; at < b.size && room(); at += stride) {
            Item item;
            item.position = b.u32(at) / ppq;
            item.index = b.u16(at + 6);
            item.length = b.u32(at + 8) / ppq;
            item.offset = std::max(0.0, b.f32(at + 24));
            items.push_back(item);
        }
    }

    void parameters(Bytes b) {
        const int base = major > 24 || (major == 24 && minor >= 2) ? 0x7000 : 0x2000;
        for (std::size_t at = 0; b.holds(at, 12); at += 12) {
            const int id = b.u8(at + 4), location = b.u16(at + 6);
            if (location < base) continue;
            const int insert = (location - base) >> 6, slotIndex = location & 0x3f;
            if (insert >= static_cast<int>(inserts.size()) || slotIndex != 0) continue;
            auto& to = inserts[static_cast<std::size_t>(insert)];
            const int value = b.i32(at + 8);
            if (id == 192) to.volume = value;
            else if (id == 193) to.pan = value;
            else if (id >= 64 && id < 64 + maxInserts) to.sends[id - 64] = value;
        }
    }

    void points(Bytes b) {
        const auto found = channels.find(channel);
        if (found == channels.end()) return;
        const auto total = b.u32(17);
        double beat = 0.0;
        for (std::uint32_t i = 0; i < total && i < 4096 && room(); ++i) {
            const auto at = 21 + static_cast<std::size_t>(i) * 24;
            if (!b.holds(at, 24)) break;
            beat += std::max(0.0, b.f64(at));
            found->second.automation.emplace_back(beat, std::clamp(b.f64(at + 8), 0.0, 1.0));
        }
    }

    void event(int id, std::uint32_t value, Bytes b) {
        const auto current = [&]() -> Channel* {
            const auto found = channels.find(channel);
            return found != channels.end() ? &found->second : nullptr;
        };
        switch (id) {
        case 199: {
            const auto version = juce::String::fromUTF8(reinterpret_cast<const char*>(b.data), static_cast<int>(std::min<std::size_t>(b.size, 64)));
            const auto parts = juce::StringArray::fromTokens(version, ".", "");
            major = parts[0].getIntValue();
            minor = parts[1].getIntValue();
            wide = major > 11 || (major == 11 && minor >= 5);
            break;
        }
        case 156: out.bpm = value / 1000.0; break;
        case 66: if (out.bpm <= 0) out.bpm = value; break;
        case 17: if (value >= 1 && value <= 32) out.numerator = static_cast<int>(value); break;
        case 18: if (value == 2 || value == 4 || value == 8 || value == 16) out.denominator = static_cast<int>(value); break;
        case 64: channel = static_cast<int>(value); channels[channel]; break;
        case 65: pattern = static_cast<int>(value); patterns[pattern]; break;
        case 21: if (auto* c = current()) c->type = static_cast<int>(value); break;
        case 22: if (auto* c = current()) c->insert = value < static_cast<std::uint32_t>(maxInserts) ? static_cast<int>(value) : 0; break;
        case 0: if (auto* c = current()) c->enabled = value != 0; break;
        case 196: if (auto* c = current()) c->sample = text(b); break;
        case 201:
            if (pendingStarted) slot.internalName = text(b);
            else if (auto* c = current()) c->internalName = text(b);
            break;
        case 203:
            if (pendingStarted) slot.name = text(b);
            else if (auto* c = current()) c->name = text(b);
            break;
        case 213:
            if (pendingStarted) { if (slot.internalName == "Fruity Wrapper") { slot.vst = true; wrapper(b, slot.name, slot.vendor); } }
            else if (auto* c = current(); c != nullptr && c->internalName == "Fruity Wrapper") wrapper(b, c->pluginName, c->pluginVendor);
            break;
        case 219:
            if (auto* c = current(); c != nullptr && b.size >= 8) { c->pan = b.i32(0); c->volume = b.i32(4); }
            break;
        case 224: notes(b); break;
        case 193: patterns[pattern].name = text(b); break;
        case 164: patterns[pattern].length = value / ppq; break;
        case 99: arrangement = static_cast<int>(value); break;
        case 233:
            if (arrangement <= 0) playlist(b); else say("Only the first arrangement was imported.");
            break;
        case 148: marker = arrangement <= 0 && (value & 0x08000000u) == 0 ? value / ppq : -1.0;
            if ((value & 0x08000000u) != 0) say("Time signature changes along the song were left out.");
            break;
        case 205:
            if (marker >= 0 && out.markers.size() < 4096) out.markers.push_back({marker, text(b)});
            marker = -1;
            break;
        case 227:
            if (b.size >= 12 && room()) targets.push_back({b.u16(2), b.u16(8), b.u16(10)});
            break;
        case 234: points(b); break;
        case 204: pendingStarted = true; pending.name = text(b); break;
        case 236: pendingStarted = true; break;
        case 98:   // the end of one of an insert's ten slots
            if (pendingStarted && (slot.internalName.isNotEmpty() || slot.name.isNotEmpty())) pending.effects.push_back(slot);
            slot = {};
            break;
        case 235:
            for (std::size_t i = 0; i < std::min<std::size_t>(b.size, maxInserts); ++i)
                if (b.data[i] != 0) pending.routes.push_back(static_cast<int>(i));
            if (static_cast<int>(inserts.size()) < maxInserts) inserts.push_back(std::move(pending));
            pending = {};
            slot = {};
            break;
        case 225: parameters(b); break;
        default: break;
        }
    }
    bool pendingStarted{};   // the mixer's events have begun: plugin events now belong to insert slots

    // ---- building -----------------------------------------------------------------------------------
    std::optional<PluginState> load(const juce::String& name, const juce::String& vendor, bool instrument) {
        dawproject::PluginRef ref;
        ref.format = "VST3";
        ref.name = name;
        ref.vendor = vendor;
        ref.instrument = instrument;
        PluginState state;
        if (context.plugin && context.plugin(ref, state)) {
            say("Plugins start with their default settings: FL Studio's saved settings are not carried over.");
            return state;
        }
        say("Plugin \"" + name + "\" could not be loaded here.");
        return {};
    }

    void effects(const Insert& insert, PluginRackState& rack) {
        for (const auto& e : insert.effects) {
            if (!e.vst) {
                const auto name = e.name.isNotEmpty() ? e.name : e.internalName;
                say("The FL Studio effect \"" + name + "\" was not imported.");
                continue;
            }
            if (const auto state = load(e.name, e.vendor, false)) {
                if (rack.effects.size() < static_cast<std::size_t>(maxEffectSlots)) rack.effects.push_back(*state);
                else say("A mixer insert held more effects than fit; the last ones were left out.");
            }
        }
    }

    static double insertGain(const Insert& i) { return std::clamp(i.volume / 12800.0, 0.0, 2.0); }
    static double insertPan(const Insert& i) { return std::clamp(i.pan / 6400.0, -1.0, 1.0); }

    juce::String channelName(int id, const Channel& c) const {
        if (c.name.isNotEmpty()) return c.name;
        if (c.pluginName.isNotEmpty()) return c.pluginName;
        return "Channel " + juce::String(id + 1);
    }

    static double patternBeats(const Pattern& p, int numerator, int denominator) {
        if (p.length > 0) return p.length;
        double end = 0.0;
        for (const auto& n : p.notes) end = std::max(end, n.start + n.length);
        const double bar = numerator * 4.0 / denominator;
        return std::max(bar, std::ceil(end / bar - 1.0e-9) * bar);
    }

    foreign::Clip patternClip(const Pattern& p, int channelId) {
        foreign::Clip clip;
        clip.name = p.name;
        for (const auto& n : p.notes) {
            if (n.channel != channelId) continue;
            if (n.slide) { say("Slide notes were left out."); continue; }
            foreign::Note note;
            note.start = n.start;
            // A step with no length (the step sequencer's) lasts one sixteenth.
            note.length = n.length > 0 ? n.length : 0.25;
            note.pitch = n.key;
            note.velocity = n.velocity;
            clip.notes.push_back(note);
        }
        return clip;
    }

    void build() {
        if (out.bpm <= 0) out.bpm = 130.0;
        std::vector<int> patternOrder;
        for (const auto& [id, p] : patterns)
            if (!p.notes.empty() && patternOrder.size() < 1024) {
                patternOrder.push_back(id);
                out.scenes.push_back(p.name.isNotEmpty() ? p.name : "Pattern " + juce::String(id));
            }

        std::map<int, int> trackOf;   // channel -> track
        std::map<int, std::vector<int>> onInsert;   // insert -> tracks that use it
        std::set<int> used;
        for (const auto& [id, p] : patterns) for (const auto& n : p.notes) used.insert(n.channel);
        for (const auto& item : items) if (item.index <= 0x5000) used.insert(item.index);

        for (const auto& [id, c] : channels) {
            if (!used.count(id) || c.type == 5 || out.tracks.size() >= 1024) continue;
            const bool hasNotes = std::any_of(patterns.begin(), patterns.end(), [&](const auto& p) {
                return std::any_of(p.second.notes.begin(), p.second.notes.end(), [&](const Note& n) { return n.channel == id; }); });
            foreign::Track t;
            t.name = channelName(id, c);
            t.kind = hasNotes ? foreign::TrackKind::midi : foreign::TrackKind::audio;
            t.strip.mute = !c.enabled;
            // FL's default channel level is unity here.
            t.strip.gain = std::clamp(c.volume / 10000.0, 0.0, 2.0);
            t.strip.pan = std::clamp((c.pan - 6400) / 6400.0, -1.0, 1.0);
            if (hasNotes) {
                if (c.pluginName.isNotEmpty()) {
                    if (const auto state = load(c.pluginName, c.pluginVendor, true)) t.devices.instrument = *state;
                } else if (c.sample.isNotEmpty())
                    say("\"" + t.name + "\" plays the sample " + c.sample.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false)
                        + " in FL Studio; its notes were imported without it.");
                else if (c.type != 0 || c.internalName.isNotEmpty())
                    say("The FL Studio instrument of \"" + t.name + "\" was not imported.");
            }
            for (std::size_t s = 0; s < patternOrder.size(); ++s) {
                const auto& p = patterns[patternOrder[s]];
                auto clip = patternClip(p, id);
                if (clip.notes.empty()) continue;
                clip.length = patternBeats(p, out.numerator, out.denominator);
                t.slots.push_back({static_cast<int>(s), std::move(clip)});
            }
            trackOf[id] = static_cast<int>(out.tracks.size());
            if (c.insert > 0) onInsert[c.insert].push_back(static_cast<int>(out.tracks.size()));
            out.tracks.push_back(std::move(t));
        }

        // The playlist.
        std::map<std::pair<int, int>, std::vector<std::pair<double, double>>> lanes;   // (insert, param) -> points
        for (const auto& item : items) {
            if (item.index > 0x5000) {
                const auto found = patterns.find(item.index - 0x5000);
                if (found == patterns.end()) continue;
                const double loop = patternBeats(found->second, out.numerator, out.denominator);
                for (const auto& [id, track] : trackOf) {
                    auto clip = patternClip(found->second, id);
                    if (clip.notes.empty() || !room()) continue;
                    clip.start = item.position;
                    clip.length = item.length;
                    clip.offset = item.offset / ppq;
                    clip.loop = item.length + clip.offset > loop + 1.0e-9;
                    clip.loopLength = clip.loop ? loop : 0.0;
                    out.tracks[static_cast<std::size_t>(track)].clips.push_back(std::move(clip));
                }
                continue;
            }
            const auto found = channels.find(item.index);
            if (found == channels.end()) continue;
            const auto& c = found->second;
            if (c.type == 5) {
                for (const auto& target : targets) {
                    if (target.channel != item.index) continue;
                    const int base = major > 24 || (major == 24 && minor >= 2) ? 0x7000 : 0x2000;
                    const int param = target.param & 0xff;
                    if ((target.param & 0x8000) != 0 || target.destination < base || (param != 192 && param != 193)) {
                        say("Some automation was left out: only mixer volume and pan carry over.");
                        continue;
                    }
                    auto& lane = lanes[{(target.destination - base) >> 6, param}];
                    for (const auto& [beat, v] : c.automation)
                        if (beat <= item.length + 1.0e-9 && lane.size() < 4096) lane.emplace_back(item.position + beat, v);
                }
                continue;
            }
            const auto track = trackOf.find(item.index);
            if (track == trackOf.end() || c.sample.isEmpty()) continue;
            const auto file = context.media ? context.media(c.sample) : juce::String{};
            if (file.isEmpty()) {
                say("Audio file \"" + c.sample.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false) + "\" was not found.");
                continue;
            }
            foreign::Clip clip;
            clip.name = channelName(item.index, c);
            clip.start = item.position;
            clip.length = item.length;
            clip.audioFile = file;
            clip.audioOffsetSeconds = item.offset / 1000.0;
            out.tracks[static_cast<std::size_t>(track->second)].clips.push_back(std::move(clip));
        }
        mixer(onInsert, lanes);
    }

    void mixer(const std::map<int, std::vector<int>>& onInsert,
               const std::map<std::pair<int, int>, std::vector<std::pair<double, double>>>& lanes) {
        static const Insert plain{};
        const auto insert = [&](int i) -> const Insert& {
            return i >= 0 && i < static_cast<int>(inserts.size()) ? inserts[static_cast<std::size_t>(i)] : plain;
        };
        const auto& master = insert(0);
        if (!inserts.empty()) {
            out.master.gain = insertGain(master);
            out.master.pan = insertPan(master);
            effects(master, out.masterDevices);
        }
        // Where an insert's sound goes: an insert that channels use (a submix), else the master; the rest are sends.
        std::set<int> submixTargets;
        for (const auto& [i, tracks] : onInsert)
            for (const int to : insert(i).routes)
                if (to > 0 && to != i && onInsert.count(to)) submixTargets.insert(to);

        std::map<int, int> returnOf, holder;   // insert -> return index, insert -> the track that carries it
        const auto returnFor = [&](int i) {
            if (const auto found = returnOf.find(i); found != returnOf.end()) return found->second;
            const auto& from = insert(i);
            foreign::Return r;
            r.name = from.name.isNotEmpty() ? from.name : "Insert " + juce::String(i);
            r.strip.gain = insertGain(from);
            r.strip.pan = insertPan(from);
            effects(from, r.devices);
            const int index = static_cast<int>(out.returns.size());
            out.returns.push_back(std::move(r));
            return returnOf[i] = index;
        };
        const auto sendsOf = [&](int i, foreign::Strip& strip) {
            for (const int to : insert(i).routes) {
                if (to <= 0 || to == i || onInsert.count(to)) continue;
                const auto level = insert(i).sends.find(to);
                strip.sends.push_back({returnFor(to), level != insert(i).sends.end() ? level->second / 12800.0 : 1.0, false});
            }
        };

        for (const auto& [i, tracks] : onInsert) {
            const auto& from = insert(i);
            if (tracks.size() == 1 && !submixTargets.count(i)) {
                auto& t = out.tracks[static_cast<std::size_t>(tracks.front())];
                t.strip.gain *= insertGain(from);
                t.strip.pan = std::clamp(t.strip.pan + insertPan(from), -1.0, 1.0);
                effects(from, t.devices);
                sendsOf(i, t.strip);
                holder[i] = tracks.front();
                continue;
            }
            foreign::Track group;
            group.kind = foreign::TrackKind::group;
            group.name = from.name.isNotEmpty() ? from.name : "Insert " + juce::String(i);
            group.strip.gain = insertGain(from);
            group.strip.pan = insertPan(from);
            effects(from, group.devices);
            sendsOf(i, group.strip);
            const int index = static_cast<int>(out.tracks.size());
            for (const int t : tracks) out.tracks[static_cast<std::size_t>(t)].group = index;
            holder[i] = index;
            out.tracks.push_back(std::move(group));
        }
        for (const auto& [i, tracks] : onInsert) {
            const auto& routes = insert(i).routes;
            if (routes.empty() || std::find(routes.begin(), routes.end(), 0) != routes.end()) continue;
            for (const int to : routes)
                if (const auto found = holder.find(to); found != holder.end() && to != i
                    && out.tracks[static_cast<std::size_t>(found->second)].kind == foreign::TrackKind::group) {
                    out.tracks[static_cast<std::size_t>(holder[i])].group = found->second;
                    break;
                }
        }

        for (const auto& [key, points] : lanes) {
            const auto& [i, param] = key;
            if (points.empty()) continue;
            foreign::Automation lane;
            lane.target = param == 192 ? foreign::Target::volume : foreign::Target::pan;
            // FL's mixer fader reaches 125 %; automation runs over that whole travel.
            double scale = 1.0;
            const auto carrier = holder.find(i);
            if (i != 0 && carrier == holder.end()) { say("Automation of a mixer insert nothing plays into was left out."); continue; }
            if (i != 0 && param == 192 && insert(i).volume > 0)
                scale = out.tracks[static_cast<std::size_t>(carrier->second)].strip.gain / insertGain(insert(i));
            for (const auto& [beat, v] : points)
                lane.points.push_back({beat, param == 192 ? v * 1.25 * scale : v * 2.0 - 1.0, false});
            if (i == 0) out.masterAutomation.push_back(std::move(lane));
            else if (out.tracks[static_cast<std::size_t>(carrier->second)].kind == foreign::TrackKind::group)
                say("Automation of a group was left out.");
            else out.tracks[static_cast<std::size_t>(carrier->second)].automation.push_back(std::move(lane));
        }
    }
};
} // namespace detail

inline bool read(const juce::MemoryBlock& bytes, const Context& context, foreign::Project& out, juce::String& error) {
    const detail::Bytes file{static_cast<const unsigned char*>(bytes.getData()), bytes.getSize()};
    if (file.size < 22 || std::memcmp(file.data, "FLhd", 4) != 0 || file.u32(4) != 6 || std::memcmp(file.data + 14, "FLdt", 4) != 0) {
        error = "This is not an FL Studio project.";
        return false;
    }
    out = {};
    out.bpm = 0;
    detail::Parser parser{context, out};
    parser.ppq = std::max(1, file.u16(12));
    const std::size_t end = std::min<std::size_t>(file.size, 22 + static_cast<std::size_t>(file.u32(18)));
    std::size_t at = 22;
    while (at < end) {
        const int id = file.data[at++];
        std::uint32_t value = 0;
        detail::Bytes block;
        // FL 25 added an event that carries three bytes although its id says four.
        if (id == 0xac && parser.major >= 25) at += 3;
        else if (id < 64) { value = static_cast<std::uint32_t>(file.number(at, 1)); at += 1; }
        else if (id < 128) { value = static_cast<std::uint32_t>(file.number(at, 2)); at += 2; }
        else if (id < 192) { value = static_cast<std::uint32_t>(file.number(at, 4)); at += 4; }
        else {
            std::uint64_t length = 0;
            int shift = 0;
            for (; at < end && shift < 35; shift += 7) {
                const auto part = file.data[at++];
                length |= static_cast<std::uint64_t>(part & 0x7f) << shift;
                if ((part & 0x80) == 0) break;
            }
            if (length > end - at) break;   // cut short
            block = {file.data + at, static_cast<std::size_t>(length)};
            at += static_cast<std::size_t>(length);
        }
        if (at > end) break;
        parser.event(id, value, block);
    }
    if (parser.channels.empty() && parser.patterns.empty()) { error = "The project is damaged or empty."; return false; }
    parser.build();
    return true;
}

inline bool open(const juce::File& file, const Context& context, foreign::Project& out, juce::String& error) {
    juce::MemoryBlock bytes;
    if (file.getSize() > static_cast<juce::int64>(maxFileBytes) || !file.loadFileAsData(bytes)) {
        error = "The file is too large or could not be read.";
        return false;
    }
    return read(bytes, context, out, error);
}

} // namespace alien::flstudio
