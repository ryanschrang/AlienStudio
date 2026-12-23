#pragma once

// IMPORT-ALS: reads an Ableton Live set (a gzipped XML file, Live 10 to 12) into the neutral model. Written from
// the format's published descriptions. The file is untrusted: its size is capped and DTDs are refused.

#include "DawProjectImport.h"
#include "PluginStateConvert.h"
#include <cstdlib>
#include <memory>

namespace alien::ableton {

inline constexpr juce::int64 maxSetBytes = 256 * 1024 * 1024;   // decompressed

struct Context {
    // The audio file a set means, from its relative and absolute paths; empty: not found.
    std::function<juce::String(const juce::String& relative, const juce::String& absolute)> media;
    std::function<bool(const dawproject::PluginRef&, PluginState&)> plugin;
};

namespace detail {
inline constexpr std::size_t maxItems = 200000;
inline constexpr double initialEventBeat = -1.0e6;   // Live writes a lane's starting value at a huge negative time

struct Reader {
    const juce::XmlElement& live;
    const Context& context;
    foreign::Project& out;
    std::map<int, int> groups;   // Live track Id -> index in out.tracks
    std::vector<bool> sendPre;
    std::size_t items{};

    void say(const juce::String& text) { out.notes.addIfNotAlreadyThere(text); }

    // The element at a path of child tags, or nullptr.
    static const juce::XmlElement* at(const juce::XmlElement* e, const char* path) {
        for (const auto& step : juce::StringArray::fromTokens(path, "/", "")) {
            if (e == nullptr) break;
            e = e->getChildByName(step);
        }
        return e;
    }
    static juce::String text(const juce::XmlElement* e, const char* path, const juce::String& fallback = {}) {
        const auto* found = at(e, path);
        return found != nullptr ? found->getStringAttribute("Value", fallback) : fallback;
    }
    static double number(const juce::XmlElement* e, const char* path, double fallback) {
        const auto* found = at(e, path);
        if (found == nullptr || !found->hasAttribute("Value")) return fallback;
        const auto value = found->getDoubleAttribute("Value");
        return std::isfinite(value) ? value : fallback;
    }
    static bool flag(const juce::XmlElement* e, const char* path, bool fallback) {
        return text(e, path, fallback ? "true" : "false") == "true";
    }
    static double attribute(const juce::XmlElement& e, const char* name) {
        const auto value = e.getDoubleAttribute(name);
        return std::isfinite(value) ? value : 0.0;
    }
    static juce::String trackName(const juce::XmlElement& track) {
        const auto user = text(&track, "Name/UserName");
        return user.isNotEmpty() ? user : text(&track, "Name/EffectiveName");
    }

    // ---- plugins ------------------------------------------------------------------------------------
    static juce::MemoryBlock hex(const juce::XmlElement* e) {
        juce::MemoryBlock bytes;
        if (e == nullptr) return bytes;
        const auto written = e->getAllSubText();
        if (written.getNumBytesAsUTF8() <= plugin_state::maxStateBytes * 3) bytes.loadFromHexString(written);
        return bytes;
    }

    PluginRackState devices(const juce::XmlElement& track) {
        PluginRackState rack;
        const auto* list = at(&track, "DeviceChain/DeviceChain/Devices");
        if (list == nullptr) return rack;
        for (const auto* device : list->getChildIterator()) {
            if (!device->hasTagName("PluginDevice") && !device->hasTagName("AuPluginDevice")) {
                say("The Live device \"" + device->getTagName() + "\" was not imported.");
                continue;
            }
            dawproject::PluginRef ref;
            const auto* desc = device->getChildByName("PluginDesc");
            if (const auto* vst3 = at(desc, "Vst3PluginInfo")) {
                ref.format = "VST3";
                ref.name = text(vst3, "Name");
                if (const auto* uid = vst3->getChildByName("Uid"))
                    for (int i = 0; i < 4; ++i)
                        ref.id << juce::String::toHexString(static_cast<int>(number(uid, ("Fields." + juce::String(i)).toRawUTF8(), 0.0)))
                                      .paddedLeft('0', 8).toUpperCase();
                const auto* preset = at(vst3, "Preset/Vst3Preset");
                plugin_state::Vst3Chunks chunks;
                chunks.classId = ref.id;
                chunks.component = hex(at(preset, "ProcessorState"));
                chunks.controller = hex(at(preset, "ControllerState"));
                if (!chunks.component.isEmpty()) ref.state = plugin_state::writeVstPreset(chunks);
            } else if (const auto* vst2 = at(desc, "VstPluginInfo")) {
                ref.format = "VST2";
                ref.name = text(vst2, "PlugName");
            } else {
                ref.format = "AU";
                ref.name = text(at(desc, "AuPluginInfo"), "Name");
            }
            PluginState loaded;
            if (!context.plugin || !context.plugin(ref, loaded)) {
                say("Plugin \"" + ref.name + "\" (" + ref.format + ") could not be loaded here.");
                continue;
            }
            loaded.bypass = !flag(device, "On/Manual", true);
            const auto description = juce::parseXML(loaded.descriptionXml);
            const bool instrument = description != nullptr && description->getBoolAttribute("isInstrument");
            if (instrument && rack.instrument.descriptionXml.isEmpty()) rack.instrument = loaded;
            else if (rack.effects.size() < static_cast<std::size_t>(maxEffectSlots)) rack.effects.push_back(loaded);
            else say("A track held more effects than fit; the last ones were left out.");
        }
        return rack;
    }

    // ---- clips --------------------------------------------------------------------------------------
    void notes(const juce::XmlElement& clip, foreign::Clip& to) {
        const auto* keys = at(&clip, "Notes/KeyTracks");
        if (keys == nullptr) return;
        for (const auto* key : keys->getChildWithTagNameIterator("KeyTrack")) {
            const int pitch = static_cast<int>(number(key, "MidiKey", -1.0));
            const auto* list = key->getChildByName("Notes");
            if (list == nullptr) continue;
            for (const auto* event : list->getChildWithTagNameIterator("MidiNoteEvent")) {
                if (event->getStringAttribute("IsEnabled", "true") != "true") continue;
                if (++items > maxItems) { say("The set holds more notes than can be read; the rest were left out."); return; }
                foreign::Note n;
                n.pitch = pitch;
                n.start = attribute(*event, "Time");
                n.length = attribute(*event, "Duration");
                n.velocity = static_cast<float>(attribute(*event, "Velocity") / 127.0);
                to.notes.push_back(n);
            }
        }
    }

    void sample(const juce::XmlElement& clip, foreign::Clip& to) {
        const auto* file = at(&clip, "SampleRef/FileRef");
        if (file == nullptr) return;
        auto relative = text(file, "RelativePath");
        if (relative.isEmpty()) {   // Live 10 writes the folders one element each
            if (const auto* folders = file->getChildByName("RelativePath")) {
                for (const auto* folder : folders->getChildWithTagNameIterator("RelativePathElement"))
                    relative << folder->getStringAttribute("Dir") << "/";
                relative << text(file, "Name");
            }
        }
        const auto absolute = text(file, "Path");
        const auto found = context.media ? context.media(relative, absolute) : juce::String{};
        if (found.isEmpty())
            say("Audio file \"" + (relative.isNotEmpty() ? relative : absolute) + "\" was not found.");
        to.audioFile = found;
    }

    // `inArrangement`: the clip has a place on the timeline; a Session clip has only its own length.
    bool clip(const juce::XmlElement& e, bool inArrangement, foreign::Clip& to) {
        const bool audio = e.hasTagName("AudioClip");
        if (!audio && !e.hasTagName("MidiClip")) return false;
        if (++items > maxItems) return false;
        to.name = text(&e, "Name");
        to.muted = flag(&e, "Disabled", false);
        const double loopStart = number(&e, "Loop/LoopStart", 0.0), loopEnd = number(&e, "Loop/LoopEnd", 0.0);
        const double from = loopStart + number(&e, "Loop/StartRelative", 0.0);
        const bool loop = flag(&e, "Loop/LoopOn", false) && loopEnd > loopStart;
        const double currentStart = number(&e, "CurrentStart", 0.0), currentEnd = number(&e, "CurrentEnd", 0.0);
        to.start = inArrangement ? e.getDoubleAttribute("Time", currentStart) : 0.0;
        to.length = inArrangement ? currentEnd - currentStart : loop ? loopEnd - loopStart : loopEnd - from;
        to.loop = loop;
        if (!audio) {
            to.offset = from;
            if (loop) { to.loopStart = loopStart; to.loopLength = loopEnd - loopStart; }
            notes(e, to);
            return to.length > 0 && !to.notes.empty();
        }
        sample(e, to);
        if (to.audioFile.isEmpty()) return false;
        if (flag(&e, "IsWarped", false)) {
            to.offset = from;
            if (const auto* markers = e.getChildByName("WarpMarkers"))
                for (const auto* marker : markers->getChildWithTagNameIterator("WarpMarker")) {
                    if (to.warps.size() >= 4096) break;
                    to.warps.push_back({attribute(*marker, "BeatTime"), attribute(*marker, "SecTime")});
                }
        } else {
            to.audioOffsetSeconds = std::max(0.0, from);   // an unwarped clip's markers are in seconds
            if (!inArrangement) to.length = std::max(0.0, to.length) * out.bpm / 60.0;
        }
        to.gain = number(&e, "SampleVolume", 1.0);
        to.transpose = static_cast<int>(number(&e, "PitchCoarse", 0.0));
        to.detune = static_cast<int>(std::lround(number(&e, "PitchFine", 0.0)));
        if (inArrangement) {
            to.fadeIn = number(&e, "Fades/FadeInLength", 0.0);
            to.fadeOut = number(&e, "Fades/FadeOutLength", 0.0);
        }
        return to.length > 0;
    }

    void sessionClips(const juce::XmlElement& track, foreign::Track& to) {
        const auto* list = at(&track, "DeviceChain/MainSequencer/ClipSlotList");
        if (list == nullptr) return;
        int scene = 0;
        for (const auto* slot : list->getChildWithTagNameIterator("ClipSlot")) {
            if (scene >= 1024) break;
            if (const auto* value = at(slot, "ClipSlot/Value"))
                for (const auto* child : value->getChildIterator()) {
                    foreign::Clip c;
                    if (clip(*child, false, c)) to.slots.push_back({scene, std::move(c)});
                    break;
                }
            ++scene;
        }
    }

    void arrangementClips(const juce::XmlElement& track, foreign::Track& to) {
        for (const char* path : {"DeviceChain/MainSequencer/ClipTimeable/ArrangerAutomation/Events",
                                 "DeviceChain/MainSequencer/Sample/ArrangerAutomation/Events"})
            if (const auto* events = at(&track, path))
                for (const auto* child : events->getChildIterator()) {
                    foreign::Clip c;
                    if (clip(*child, true, c)) to.clips.push_back(std::move(c));
                }
    }

    // ---- mixer and automation -----------------------------------------------------------------------
    static std::map<int, std::vector<std::pair<double, double>>> envelopes(const juce::XmlElement& track) {
        std::map<int, std::vector<std::pair<double, double>>> result;
        const auto* list = at(&track, "AutomationEnvelopes/Envelopes");
        if (list == nullptr) return result;
        std::size_t total = 0;
        for (const auto* envelope : list->getChildWithTagNameIterator("AutomationEnvelope")) {
            const int target = static_cast<int>(number(envelope, "EnvelopeTarget/PointeeId", -1.0));
            const auto* events = at(envelope, "Automation/Events");
            if (target < 0 || events == nullptr) continue;
            auto& points = result[target];
            for (const auto* event : events->getChildIterator()) {
                if (++total > maxItems) return result;
                const double beat = attribute(*event, "Time");
                points.emplace_back(beat < initialEventBeat ? 0.0 : beat, attribute(*event, "Value"));
            }
        }
        return result;
    }
    static int targetOf(const juce::XmlElement* parameter) {
        const auto* target = at(parameter, "AutomationTarget");
        return target != nullptr ? target->getIntAttribute("Id", -1) : -1;
    }

    static void lane(const std::map<int, std::vector<std::pair<double, double>>>& all, const juce::XmlElement* parameter,
                     foreign::Target target, int send, std::vector<foreign::Automation>& to) {
        const auto found = all.find(targetOf(parameter));
        if (found == all.end() || found->second.empty()) return;
        foreign::Automation a;
        a.target = target;
        a.send = send;
        for (const auto& [beat, value] : found->second) a.points.push_back({beat, value, false});
        to.push_back(std::move(a));
    }

    void strip(const juce::XmlElement& track, foreign::Strip& to, std::vector<foreign::Automation>* lanes) {
        const auto* mixer = at(&track, "DeviceChain/Mixer");
        if (mixer == nullptr) return;
        to.gain = number(mixer, "Volume/Manual", 1.0);
        to.pan = number(mixer, "Pan/Manual", 0.0);
        to.mute = !flag(mixer, "Speaker/Manual", true);
        to.solo = flag(mixer, "SoloSink", false);
        const auto all = lanes != nullptr ? envelopes(track) : std::map<int, std::vector<std::pair<double, double>>>{};
        if (lanes != nullptr) {
            lane(all, mixer->getChildByName("Volume"), foreign::Target::volume, 0, *lanes);
            lane(all, mixer->getChildByName("Pan"), foreign::Target::pan, 0, *lanes);
        }
        if (const auto* sends = mixer->getChildByName("Sends")) {
            int index = 0;
            for (const auto* holder : sends->getChildWithTagNameIterator("TrackSendHolder")) {
                if (index >= static_cast<int>(out.returns.size())) break;
                const auto* send = holder->getChildByName("Send");
                const double level = number(send, "Manual", 0.0);
                const std::size_t before = lanes != nullptr ? lanes->size() : 0;
                if (lanes != nullptr) lane(all, send, foreign::Target::send, index, *lanes);
                // Live's "off" is a very small gain rather than zero.
                if (level > 0.001 || (lanes != nullptr && lanes->size() > before))
                    to.sends.push_back({index, level > 0.001 ? level : 0.0,
                                        index < static_cast<int>(sendPre.size()) && sendPre[static_cast<std::size_t>(index)]});
                ++index;
            }
        }
    }

    // ---- the set ------------------------------------------------------------------------------------
    void master(const juce::XmlElement& track) {
        const auto* mixer = at(&track, "DeviceChain/Mixer");
        out.bpm = number(mixer, "Tempo/Manual", 120.0);
        // Live stores a time signature as (numerator - 1) + 99 * log2(denominator).
        const auto signature = [](double value, int& numerator, int& denominator) {
            const int code = static_cast<int>(value);
            if (code < 0 || code >= 99 * 5) return false;
            numerator = code % 99 + 1;
            denominator = 1 << (code / 99);
            return true;
        };
        signature(number(mixer, "TimeSignature/Manual", 201.0), out.numerator, out.denominator);
        const auto all = envelopes(track);
        if (const auto found = all.find(targetOf(at(mixer, "Tempo"))); found != all.end()) {
            // Two events at one time are a jump; Alien Studio's tempo changes are all jumps.
            double previousBeat = 0.0, previous = out.bpm;
            for (const auto& [beat, bpm] : found->second) {
                if (bpm <= 0 || out.tempoChanges.size() >= 4096) continue;
                if (beat > previousBeat && bpm != previous) say("Gradual tempo changes became sudden ones.");
                if (beat <= 0) out.bpm = bpm;
                else if (!out.tempoChanges.empty() && out.tempoChanges.back().beat >= beat) out.tempoChanges.back().bpm = bpm;
                else if (bpm != previous) out.tempoChanges.push_back({beat, bpm});
                previousBeat = beat;
                previous = bpm;
            }
        }
        if (const auto found = all.find(targetOf(at(mixer, "TimeSignature"))); found != all.end())
            for (const auto& [beat, value] : found->second) {
                foreign::MeterPoint m;
                m.beat = beat;
                if (out.meterChanges.size() < 4096 && beat > 0 && signature(value, m.numerator, m.denominator)) out.meterChanges.push_back(m);
            }
        lane(all, at(mixer, "Volume"), foreign::Target::volume, 0, out.masterAutomation);
        out.master.gain = number(mixer, "Volume/Manual", 1.0);
        out.masterDevices = devices(track);
    }

    void read() {
        if (const auto* pre = live.getChildByName("SendsPre"))
            for (const auto* entry : pre->getChildIterator()) sendPre.push_back(entry->getStringAttribute("Value") == "true");
        const auto* main = live.getChildByName("MainTrack");
        if (main == nullptr) main = live.getChildByName("MasterTrack");   // up to Live 11
        if (main != nullptr) master(*main);
        if (const auto* scenes = live.getChildByName("Scenes"))
            for (const auto* scene : scenes->getChildWithTagNameIterator("Scene"))
                if (out.scenes.size() < 1024) out.scenes.push_back(text(scene, "Name", scene->getStringAttribute("Value")));
        if (const auto* locators = at(&live, "Locators/Locators"))
            for (const auto* locator : locators->getChildWithTagNameIterator("Locator"))
                if (out.markers.size() < 4096) out.markers.push_back({number(locator, "Time", 0.0), text(locator, "Name")});
        const auto* tracks = live.getChildByName("Tracks");
        if (tracks == nullptr) return;
        // Returns first: sends name them by position.
        for (const auto* track : tracks->getChildWithTagNameIterator("ReturnTrack")) {
            if (out.returns.size() >= 64) break;
            foreign::Return r;
            r.name = trackName(*track);
            strip(*track, r.strip, nullptr);
            r.devices = devices(*track);
            out.returns.push_back(std::move(r));
        }
        for (const auto* track : tracks->getChildIterator()) {
            const bool group = track->hasTagName("GroupTrack");
            const bool audio = track->hasTagName("AudioTrack");
            if (!group && !audio && !track->hasTagName("MidiTrack")) continue;
            if (out.tracks.size() >= 1024) break;
            foreign::Track t;
            t.name = trackName(*track);
            t.kind = group ? foreign::TrackKind::group : audio ? foreign::TrackKind::audio : foreign::TrackKind::midi;
            if (const auto found = groups.find(static_cast<int>(number(track, "TrackGroupId", -1.0))); found != groups.end())
                t.group = found->second;
            strip(*track, t.strip, &t.automation);
            t.devices = devices(*track);
            if (!group) {
                sessionClips(*track, t);
                arrangementClips(*track, t);
            } else groups[track->getIntAttribute("Id", -1)] = static_cast<int>(out.tracks.size());
            out.tracks.push_back(std::move(t));
        }
    }
};
} // namespace detail

inline bool read(const juce::XmlElement& root, const Context& context, foreign::Project& out, juce::String& error) {
    const auto* live = root.hasTagName("Ableton") ? root.getChildByName("LiveSet") : nullptr;
    if (live == nullptr) { error = "This is not an Ableton Live set."; return false; }
    out = {};
    detail::Reader reader{*live, context, out, {}, {}, 0};
    reader.read();
    return true;
}

inline bool open(const juce::File& file, const Context& context, foreign::Project& out, juce::String& error) {
    auto source = std::make_unique<juce::FileInputStream>(file);
    if (!source->openedOk()) { error = "The file could not be opened."; return false; }
    if (source->readByte() != 0x1f || static_cast<unsigned char>(source->readByte()) != 0x8b || !source->setPosition(0)) {
        error = "This is not an Ableton Live set.";
        return false;
    }
    juce::GZIPDecompressorInputStream gzip(source.release(), true, juce::GZIPDecompressorInputStream::gzipFormat);
    juce::MemoryOutputStream text;
    juce::HeapBlock<char> buffer(65536);
    for (;;) {
        const int got = gzip.read(buffer, 65536);
        if (got < 0) { error = "The set is damaged."; return false; }
        if (got == 0) break;
        if (static_cast<juce::int64>(text.getDataSize()) + got > maxSetBytes) { error = "The set is too large."; return false; }
        text.write(buffer, static_cast<std::size_t>(got));
    }
    const auto written = text.toString();
    if (written.contains("<!DOCTYPE") || written.contains("<!ENTITY")) { error = "The set declares a document type, which Live does not."; return false; }
    const auto xml = juce::parseXML(written);
    if (xml == nullptr) { error = "The set is damaged."; return false; }
    return read(*xml, context, out, error);
}

} // namespace alien::ableton
