#pragma once

// REQ-30: writes a session as a .dawproject archive (version 1.0): the Song's tracks, mixer, clips, automation,
// tempo, markers, launcher scenes, the audio they use and the plugins the caller can describe. What the format
// cannot hold is named in `notes`. No plugin or audio access of its own: the caller gives those as functions.

#include "DawProjectImport.h"
#include <algorithm>
#include <map>

namespace alien::dawproject {

struct AudioInfo {
    int channels{2};
    int sampleRate{48000};
    double seconds{};
};

struct ExportContext {
    std::function<bool(const juce::String& path, AudioInfo&)> audio;   // false: the file cannot be read
    // Identity and preset bytes of a hosted plugin; false: it cannot be described.
    std::function<bool(const PluginState&, bool instrument, PluginRef&)> plugin;
};

namespace detail {
struct Writer {
    const SessionProjectData& data;
    const ExportContext& context;
    juce::StringArray& notes;
    juce::ZipFile::Builder zip;
    int nextId{1}, files{};
    std::map<juce::String, juce::String> stored;   // audio path -> archive path
    std::map<juce::String, AudioInfo> infos;

    struct Ids {
        juce::String track, channel, volume, pan;
        std::array<juce::String, maxReturns> send;
    };
    std::vector<Ids> tracks;
    std::array<Ids, maxReturns> returns;
    std::array<Ids, maxBuses> buses;
    Ids master;
    juce::String tempoId, meterId;

    juce::String id() { return "id" + juce::String(nextId++); }
    void say(const juce::String& text) { notes.addIfNotAlreadyThere(text); }
    static double beats(std::int64_t ticks) { return static_cast<double>(ticks) / timeline::ticksPerBeat; }

    static juce::XmlElement* child(juce::XmlElement& parent, const char* tag) { return parent.createNewChildElement(tag); }
    juce::XmlElement* realParameter(juce::XmlElement& parent, const char* tag, const juce::String& id_, double value,
                                    const char* unit, const char* name) {
        auto* e = child(parent, tag);
        e->setAttribute("id", id_);
        e->setAttribute("name", name);
        e->setAttribute("unit", unit);
        e->setAttribute("value", value);
        return e;
    }

    void addBytes(const juce::MemoryBlock& bytes, const juce::String& path) {
        zip.addEntry(new juce::MemoryInputStream(bytes, true), 6, path, juce::Time::getCurrentTime());
    }

    // ---- mixer --------------------------------------------------------------------------------------
    void device(juce::XmlElement& list, const PluginState& state, bool instrument) {
        if (state.descriptionXml.isEmpty()) return;
        PluginRef ref;
        const bool described = context.plugin && context.plugin(state, instrument, ref);
        if (!described || (ref.format != "VST3" && ref.format != "CLAP")) {
            say("Some plugins or built-in effects could not be written; other programs will not have them.");
            return;
        }
        auto* e = child(list, ref.format == "VST3" ? "Vst3Plugin" : "ClapPlugin");
        e->setAttribute("id", id());
        e->setAttribute("name", ref.name);
        e->setAttribute("deviceID", ref.id);
        e->setAttribute("deviceName", ref.name);
        e->setAttribute("deviceRole", instrument ? "instrument" : "audioFX");
        e->setAttribute("deviceVendor", ref.vendor);
        auto* enabled = child(*e, "Enabled");
        enabled->setAttribute("value", state.bypass ? "false" : "true");
        if (ref.state.isEmpty()) return;
        const auto path = "plugins/" + juce::String(++files) + (ref.format == "VST3" ? ".vstpreset" : ".clap-preset");
        addBytes(ref.state, path);
        child(*e, "State")->setAttribute("path", path);
    }

    void channel(juce::XmlElement& track, const char* role, const Ids& ids, const juce::String& destination,
                 const TrackSettings& s, const PluginRackState* rack, const std::array<bool, maxReturns>* automatedSends) {
        auto* c = child(track, "Channel");
        c->setAttribute("id", ids.channel);
        c->setAttribute("audioChannels", 2);
        c->setAttribute("role", role);
        if (destination.isNotEmpty()) c->setAttribute("destination", destination);
        if (s.solo) c->setAttribute("solo", "true");
        if (rack != nullptr) {
            auto devices = std::make_unique<juce::XmlElement>("Devices");
            device(*devices, rack->instrument, true);
            for (const auto& effect : rack->effects) device(*devices, effect, false);
            if (!rack->layers.empty() || !rack->midiEffect.empty() || !rack->padInserts.empty() || rack->parallel.chains > 0)
                say("Layers, note effects, pad inserts and parallel chains are written only as far as a plain chain goes.");
            if (devices->getNumChildElements() > 0) c->addChildElement(devices.release());
        }
        auto* mute = child(*c, "Mute");
        mute->setAttribute("id", id());
        mute->setAttribute("name", "Mute");
        mute->setAttribute("value", s.mute ? "true" : "false");
        realParameter(*c, "Pan", ids.pan, (static_cast<double>(s.pan) + 1.0) / 2.0, "normalized", "Pan");
        if (automatedSends != nullptr) {
            auto list = std::make_unique<juce::XmlElement>("Sends");
            for (int r = 0; r < maxReturns; ++r) {
                const auto at = static_cast<std::size_t>(r);
                if (!data.returns[at].used || (s.send[at] <= 0.0f && !(*automatedSends)[at])) continue;
                auto* send = child(*list, "Send");
                send->setAttribute("id", id());
                send->setAttribute("destination", returns[at].channel);
                send->setAttribute("type", s.sendPre[at] ? "pre" : "post");
                realParameter(*send, "Volume", ids.send[at], s.send[at], "linear", "Send");
            }
            if (list->getNumChildElements() > 0) c->addChildElement(list.release());
        }
        realParameter(*c, "Volume", ids.volume, s.gain, "linear", "Volume");
    }

    Ids newIds() {
        Ids ids;
        ids.track = id();
        ids.channel = id();
        ids.volume = id();
        ids.pan = id();
        for (auto& send : ids.send) send = id();
        return ids;
    }

    static juce::XmlElement* track(juce::XmlElement& parent, const Ids& ids, const juce::String& name, const char* content) {
        auto* t = parent.createNewChildElement("Track");
        t->setAttribute("id", ids.track);
        t->setAttribute("name", name);
        t->setAttribute("contentType", content);
        t->setAttribute("loaded", "true");
        return t;
    }

    bool sendAutomated(int row, int r) const {
        const auto wanted = static_cast<automation::Parameter>(static_cast<int>(automation::Parameter::sendA) + r);
        return std::any_of(data.timeline.automationLanes.begin(), data.timeline.automationLanes.end(),
                           [&](const automation::Lane& lane) { return lane.track == row && lane.parameter == wanted; });
    }

    void sessionTrack(juce::XmlElement& parent, int row) {
        const auto at = static_cast<std::size_t>(row);
        const auto& s = data.trackSettings[at];
        const auto& ids = tracks[at];
        bool audio = false, midi = false;
        for (int scene = 0; scene < data.sceneCount(); ++scene) {
            const auto& cell = data.clips[static_cast<std::size_t>(scene)][at];
            audio = audio || cell.audioFilePath.isNotEmpty();
            midi = midi || !cell.pattern->empty();
        }
        for (const auto& region : data.timeline.regions)
            if (region.row == row && region.clip != 0) midi = true;
        auto* t = track(parent, ids, data.trackNames[at].isEmpty() ? "Track " + juce::String(row + 1) : data.trackNames[at],
                        audio && !midi ? "audio" : audio ? "audio notes" : "notes");
        std::array<bool, maxReturns> automated{};
        for (int r = 0; r < maxReturns; ++r) automated[static_cast<std::size_t>(r)] = sendAutomated(row, r);
        const bool toBus = s.output >= 0 && s.output < maxBuses && data.buses[static_cast<std::size_t>(s.output)].used;
        channel(*t, "regular", ids, toBus ? buses[static_cast<std::size_t>(s.output)].channel : master.channel, s,
                at < data.plugins.size() ? &data.plugins[at] : nullptr, &automated);
        if (midi && (at >= data.plugins.size() || data.plugins[at].instrument.descriptionXml.isEmpty()))
            say("Alien Studio's built-in instruments are not part of DAWproject; give those tracks an instrument in the other program.");
    }

    // A group bus with its tracks and the buses that feed it.
    void bus(juce::XmlElement& parent, int b, int depth) {
        const auto at = static_cast<std::size_t>(b);
        const auto& info = data.buses[at];
        auto* t = track(parent, buses[at], info.name, "tracks");
        TrackSettings s;
        s.gain = info.settings.gain;
        s.pan = info.settings.pan;
        s.mute = info.settings.mute;
        const int to = info.settings.output;
        const bool nested = to >= 0 && to < maxBuses && data.buses[static_cast<std::size_t>(to)].used;
        channel(*t, "submix", buses[at], nested ? buses[static_cast<std::size_t>(to)].channel : master.channel, s,
                &data.busPlugins[at], nullptr);
        if (depth < maxBuses)
            for (int other = 0; other < maxBuses; ++other)
                if (other != b && data.buses[static_cast<std::size_t>(other)].used && data.buses[static_cast<std::size_t>(other)].settings.output == b)
                    bus(*t, other, depth + 1);
        for (int row = 0; row < data.trackCount(); ++row)
            if (data.trackSettings[static_cast<std::size_t>(row)].output == b) sessionTrack(*t, row);
    }

    void structure(juce::XmlElement& project) {
        auto* list = child(project, "Structure");
        const auto used = [&](int b) { return b >= 0 && b < maxBuses && data.buses[static_cast<std::size_t>(b)].used; };
        for (int b = 0; b < maxBuses; ++b)
            if (used(b) && !used(data.buses[static_cast<std::size_t>(b)].settings.output)) bus(*list, b, 0);
        for (int row = 0; row < data.trackCount(); ++row)
            if (!used(data.trackSettings[static_cast<std::size_t>(row)].output)) sessionTrack(*list, row);
        for (int r = 0; r < maxReturns; ++r) {
            const auto at = static_cast<std::size_t>(r);
            const auto& info = data.returns[at];
            if (!info.used) continue;
            auto* t = track(*list, returns[at], info.name, "audio");
            TrackSettings s;
            s.gain = info.settings.gain;
            s.pan = info.settings.pan;
            s.mute = info.settings.mute;
            channel(*t, "effect", returns[at], master.channel, s, &data.returnPlugins[at], nullptr);
        }
        auto* t = track(*list, master, "Master", "audio notes");
        TrackSettings s;
        s.gain = data.masterGain;
        channel(*t, "master", master, {}, s, &data.masterPlugins, nullptr);
    }

    // ---- clips --------------------------------------------------------------------------------------
    static void points(juce::XmlElement& parent, const PianoRollPattern& pattern) {
        std::map<int, juce::XmlElement*> lanes;
        for (const auto& c : pattern.controllers) {
            auto*& lane = lanes[c.controller];
            const bool program = c.controller == MidiControllerPoint::programChange;
            if (lane == nullptr) {
                lane = child(parent, "Points");
                if (!program) lane->setAttribute("unit", "normalized");
                auto* target = child(*lane, "Target");
                if (c.controller < 128) { target->setAttribute("expression", "channelController"); target->setAttribute("controller", c.controller); }
                else if (c.controller == MidiControllerPoint::pitchBend) target->setAttribute("expression", "pitchBend");
                else if (c.controller == MidiControllerPoint::channelPressure) target->setAttribute("expression", "channelPressure");
                else if (program) target->setAttribute("expression", "programChange");
                else { target->setAttribute("expression", "polyPressure"); target->setAttribute("key", MidiControllerPoint::polyKey(c.controller)); }
            }
            auto* point = child(*lane, program ? "IntegerPoint" : "RealPoint");
            point->setAttribute("time", static_cast<double>(c.tick) / timeline::ticksPerBeat);
            if (program) point->setAttribute("value", c.value);
            else {
                point->setAttribute("value", static_cast<double>(c.value) / MidiControllerPoint::maxValue(c.controller));
                point->setAttribute("interpolation", "hold");
            }
        }
    }

    void noteContent(juce::XmlElement& clip, const PianoRollPattern& pattern) {
        auto* parent = pattern.controllers.empty() ? &clip : child(clip, "Lanes");
        auto* list = child(*parent, "Notes");
        for (const auto& n : pattern.notes) {
            auto* e = child(*list, "Note");
            e->setAttribute("time", n.startStep / 4.0);
            e->setAttribute("duration", n.lengthSteps / 4.0);
            e->setAttribute("channel", n.performance.channel > 0 ? n.performance.channel - 1 : 0);
            e->setAttribute("key", n.pitch);
            e->setAttribute("vel", static_cast<double>(n.velocity));
            if (n.probability < 1.0f || n.performance.velocityDeviation != 0)
                say("Note probability and velocity range are not part of DAWproject.");
        }
        if (parent != &clip) points(*parent, pattern);
    }

    // The archive's copy of an audio file; empty when it cannot be read.
    juce::String audioEntry(const juce::String& path) {
        if (const auto found = stored.find(path); found != stored.end()) return found->second;
        const juce::File file(path);
        AudioInfo info;
        if (!file.existsAsFile() || !context.audio || !context.audio(path, info)) {
            say("Audio file \"" + file.getFileName() + "\" could not be read and was left out.");
            return stored[path] = {};
        }
        const auto entry = "audio/" + juce::String(++files) + "_" + file.getFileName();
        zip.addFile(file, 0, entry);
        infos[entry] = info;
        return stored[path] = entry;
    }

    void audioElement(juce::XmlElement& parent, const juce::String& entry) {
        const auto& info = infos[entry];
        auto* audio = child(parent, "Audio");
        audio->setAttribute("channels", info.channels);
        audio->setAttribute("sampleRate", info.sampleRate);
        audio->setAttribute("duration", info.seconds);
        child(*audio, "File")->setAttribute("path", entry);
    }

    void region(juce::XmlElement& clips, const timeline::Region& r, int row) {
        const SessionProjectClip* source = nullptr;
        if (r.clip != 0) {
            if (const auto found = data.placementClips.find(r.clip); found != data.placementClips.end()) source = &found->second;
        } else if (r.rackClip == 0 && r.source >= 0 && r.source < data.sceneCount())
            source = &data.clips[static_cast<std::size_t>(r.source)][static_cast<std::size_t>(row)];
        if (source == nullptr) { say("Channel Rack clips on the Song were not exported."); return; }
        const bool audio = source->audioFilePath.isNotEmpty();
        const auto entry = audio ? audioEntry(source->audioFilePath) : juce::String{};
        if (audio && entry.isEmpty()) return;
        if (!audio && source->pattern->empty()) return;
        auto e = std::make_unique<juce::XmlElement>("Clip");
        e->setAttribute("time", beats(r.start));
        e->setAttribute("duration", beats(r.length));
        if (source->name.isNotEmpty()) e->setAttribute("name", source->name);
        if (r.muted) e->setAttribute("enable", "false");
        if (r.fadeIn > 0 || r.fadeOut > 0) {
            e->setAttribute("fadeTimeUnit", "beats");
            e->setAttribute("fadeInTime", beats(r.fadeIn));
            e->setAttribute("fadeOutTime", beats(r.fadeOut));
        }
        if (audio) {
            if (r.gain != 1.0 || r.reversed || r.pitchShifted()) say("Clip gain, reverse and transpose are not part of DAWproject.");
            const double seconds = infos[entry].seconds;
            if (r.warp.empty()) {
                e->setAttribute("contentTimeUnit", "seconds");
                e->setAttribute("playStart", r.audioOffset);
                if (r.loopSource) { e->setAttribute("loopStart", 0.0); e->setAttribute("loopEnd", seconds); }
                audioElement(*e, entry);
            } else {
                e->setAttribute("contentTimeUnit", "beats");
                e->setAttribute("playStart", beats(r.offset));
                auto* warps = child(*e, "Warps");
                warps->setAttribute("timeUnit", "beats");
                warps->setAttribute("contentTimeUnit", "seconds");
                audioElement(*warps, entry);
                for (const auto& marker : r.warp) {
                    auto* w = child(*warps, "Warp");
                    w->setAttribute("time", beats(marker.tick));
                    w->setAttribute("contentTime", marker.seconds);
                }
            }
        } else {
            const double length = source->pattern->loopSteps / 4.0;
            e->setAttribute("contentTimeUnit", "beats");
            e->setAttribute("playStart", beats(r.offset));
            if (beats(r.offset + r.length) > length + 1.0e-9) {
                e->setAttribute("loopStart", 0.0);
                e->setAttribute("loopEnd", length);
            }
            noteContent(*e, *source->pattern);
        }
        clips.addChildElement(e.release());
    }

    // ---- arrangement --------------------------------------------------------------------------------
    void automationPoints(juce::XmlElement& lanes, const juce::String& parameter, const std::vector<automation::Point>& source,
                          bool pan, bool enabled) {
        if (!enabled) say("Switched-off automation was exported as ordinary automation.");
        auto* list = child(lanes, "Points");
        list->setAttribute("unit", pan ? "normalized" : "linear");
        child(*list, "Target")->setAttribute("parameter", parameter);
        for (const auto& p : source) {
            auto* point = child(*list, "RealPoint");
            point->setAttribute("time", beats(p.tick));
            const auto value = static_cast<double>(p.value);
            point->setAttribute("value", pan ? (value + 1.0) / 2.0 : value);
            point->setAttribute("interpolation", p.curve == automation::Curve::hold ? "hold" : "linear");
            if (p.curve == automation::Curve::exponential || p.curve == automation::Curve::bezier)
                say("Curved automation was written as straight lines.");
        }
    }

    void arrangement(juce::XmlElement& project) {
        const auto& timeline_ = data.timeline;
        auto* a = child(project, "Arrangement");
        a->setAttribute("id", id());
        auto* lanes = child(*a, "Lanes");
        lanes->setAttribute("id", id());
        lanes->setAttribute("timeUnit", "beats");
        std::vector<const timeline::Region*> regions;
        for (const auto& r : timeline_.regions) {
            if (r.row >= 0 && r.row < data.trackCount()) regions.push_back(&r);
            else say("Channel Rack lanes were not exported.");
        }
        std::stable_sort(regions.begin(), regions.end(), [](const auto* x, const auto* y) { return x->start < y->start; });
        for (int row = 0; row < data.trackCount(); ++row) {
            auto lane = std::make_unique<juce::XmlElement>("Lanes");
            lane->setAttribute("id", id());
            lane->setAttribute("track", tracks[static_cast<std::size_t>(row)].track);
            auto clips = std::make_unique<juce::XmlElement>("Clips");
            clips->setAttribute("id", id());
            for (const auto* r : regions)
                if (r->row == row) region(*clips, *r, row);
            if (clips->getNumChildElements() > 0) lane->addChildElement(clips.release());
            for (const auto& l : timeline_.automationLanes) {
                if (l.track != row || l.points.empty()) continue;
                const auto& ids = tracks[static_cast<std::size_t>(row)];
                const int send = automation::sendIndex(l.parameter);
                if (l.parameter == automation::Parameter::volume) automationPoints(*lane, ids.volume, l.points, false, l.enabled);
                else if (l.parameter == automation::Parameter::pan) automationPoints(*lane, ids.pan, l.points, true, l.enabled);
                else if (send >= 0 && data.returns[static_cast<std::size_t>(send)].used)
                    automationPoints(*lane, ids.send[static_cast<std::size_t>(send)], l.points, false, l.enabled);
                else if (l.parameter == automation::Parameter::mute) say("Mute automation was not exported.");
                else say("Automation of built-in synth settings is not part of DAWproject.");
            }
            if (lane->getNumChildElements() > 0) lanes->addChildElement(lane.release());
        }
        for (const auto& l : timeline_.mixLanes) {
            if (l.points.empty()) continue;
            if (l.stage == automation::MixStage::master && l.parameter == automation::Parameter::volume) {
                auto* lane = child(*lanes, "Lanes");
                lane->setAttribute("id", id());
                lane->setAttribute("track", master.track);
                automationPoints(*lane, master.volume, l.points, false, l.enabled);
            } else say("Automation of groups, returns, Channel Rack channels and mutes was not exported.");
        }
        if (!timeline_.markers.empty()) {
            auto* markers = child(*a, "Markers");
            markers->setAttribute("id", id());
            for (const auto& m : timeline_.markers) {
                auto* e = child(*markers, "Marker");
                e->setAttribute("time", beats(m.tick));
                e->setAttribute("name", juce::String::fromUTF8(m.name.c_str()));
            }
        }
        if (!timeline_.tempoChanges.empty()) {
            auto* tempo = child(*a, "TempoAutomation");
            tempo->setAttribute("id", id());
            tempo->setAttribute("timeUnit", "beats");
            tempo->setAttribute("unit", "bpm");
            child(*tempo, "Target")->setAttribute("parameter", tempoId);
            for (const auto& c : timeline_.tempoChanges) {
                auto* point = child(*tempo, "RealPoint");
                point->setAttribute("time", beats(c.tick));
                point->setAttribute("value", c.bpm);
                point->setAttribute("interpolation", "hold");
            }
        }
        const auto meter = timeline_.meterMap();
        if (!meter.changes.empty()) {
            auto* signatures = child(*a, "TimeSignatureAutomation");
            signatures->setAttribute("id", id());
            signatures->setAttribute("timeUnit", "beats");
            child(*signatures, "Target")->setAttribute("parameter", meterId);
            for (const auto& c : meter.changes) {
                auto* point = child(*signatures, "TimeSignaturePoint");
                point->setAttribute("time", beats(meter.tickOfBar(c.bar)));
                point->setAttribute("numerator", c.numerator);
                point->setAttribute("denominator", c.denominator);
            }
        }
    }

    // ---- launcher -----------------------------------------------------------------------------------
    void scenes(juce::XmlElement& project) {
        const auto filled = [](const SessionProjectClip& cell) { return cell.audioFilePath.isNotEmpty() || !cell.pattern->empty(); };
        int count = 0;
        for (int s = 0; s < data.sceneCount(); ++s) {
            const auto at = static_cast<std::size_t>(s);
            if (data.sceneNames[at].isNotEmpty() || std::any_of(data.clips[at].begin(), data.clips[at].end(), filled)) count = s + 1;
        }
        auto* list = child(project, "Scenes");
        for (int s = 0; s < count; ++s) {
            auto* scene = child(*list, "Scene");
            scene->setAttribute("id", id());
            scene->setAttribute("name", data.sceneNames[static_cast<std::size_t>(s)]);
            auto* lanes = child(*scene, "Lanes");
            lanes->setAttribute("id", id());
            lanes->setAttribute("timeUnit", "beats");
            for (int row = 0; row < data.trackCount(); ++row) {
                const auto& cell = data.clips[static_cast<std::size_t>(s)][static_cast<std::size_t>(row)];
                if (!filled(cell)) continue;
                const bool audio = cell.audioFilePath.isNotEmpty();
                const auto entry = audio ? audioEntry(cell.audioFilePath) : juce::String{};
                if (audio && entry.isEmpty()) continue;
                auto* slot = child(*lanes, "ClipSlot");
                slot->setAttribute("id", id());
                slot->setAttribute("track", tracks[static_cast<std::size_t>(row)].track);
                auto* clip = child(*slot, "Clip");
                clip->setAttribute("time", 0.0);
                if (audio) {
                    const double seconds = infos[entry].seconds;
                    clip->setAttribute("duration", seconds * data.bpm / 60.0);
                    clip->setAttribute("contentTimeUnit", "seconds");
                    clip->setAttribute("playStart", 0.0);
                    if (cell.audioLoop) { clip->setAttribute("loopStart", 0.0); clip->setAttribute("loopEnd", seconds); }
                    audioElement(*clip, entry);
                } else {
                    const double length = cell.pattern->loopSteps / 4.0;
                    clip->setAttribute("duration", length);
                    clip->setAttribute("contentTimeUnit", "beats");
                    clip->setAttribute("playStart", 0.0);
                    clip->setAttribute("loopStart", 0.0);
                    clip->setAttribute("loopEnd", length);
                    noteContent(*clip, *cell.pattern);
                }
            }
        }
    }

    std::unique_ptr<juce::XmlElement> project() {
        auto root = std::make_unique<juce::XmlElement>("Project");
        root->setAttribute("version", "1.0");
        auto* application = child(*root, "Application");
        application->setAttribute("name", "Alien Studio");
        application->setAttribute("version", "1.0");

        for (int row = 0; row < data.trackCount(); ++row) tracks.push_back(newIds());
        for (auto& r : returns) r = newIds();
        for (auto& b : buses) b = newIds();
        master = newIds();
        tempoId = id();
        meterId = id();

        const auto meter = data.timeline.meterMap().meterAtBar(0);
        auto* transport = child(*root, "Transport");
        realParameter(*transport, "Tempo", tempoId, data.bpm, "bpm", "Tempo");
        auto* signature = child(*transport, "TimeSignature");
        signature->setAttribute("id", meterId);
        signature->setAttribute("numerator", meter.numerator);
        signature->setAttribute("denominator", meter.denominator);

        structure(*root);
        arrangement(*root);
        scenes(*root);
        return root;
    }
};
} // namespace detail

// Writes `data` to `target`, replacing it only when the whole archive was written.
inline bool write(const SessionProjectData& data, const juce::File& target, const ExportContext& context,
                  juce::StringArray& notes, juce::String& error) {
    detail::Writer writer{data, context, notes, {}, 1, 0, {}, {}, {}, {}, {}, {}, {}, {}};
    const auto xml = writer.project();
    const auto text = xml->toString(juce::XmlElement::TextFormat().withoutHeader());
    juce::MemoryOutputStream bytes;
    bytes << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n" << text;
    writer.addBytes(bytes.getMemoryBlock(), "project.xml");
    juce::MemoryOutputStream meta;
    meta << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<MetaData/>\n";
    writer.addBytes(meta.getMemoryBlock(), "metadata.xml");

    juce::TemporaryFile temporary(target);
    {
        juce::FileOutputStream stream(temporary.getFile());
        if (!stream.openedOk() || !writer.zip.writeToStream(stream, nullptr) || (stream.flush(), stream.getStatus().failed())) {
            error = "The file could not be written.";
            return false;
        }
    }
    if (!temporary.overwriteTargetFileWithTemporary()) { error = "The file could not be replaced."; return false; }
    return true;
}

} // namespace alien::dawproject
