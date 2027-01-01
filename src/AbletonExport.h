#pragma once

// EXPORT-ALS: writes a session as an Ableton Live set (gzipped XML, in Live 11's form so Live 11 and 12 open it):
// tracks, groups, returns, clips on the Arrangement and in Session, warping, tempo, markers, volume, pan and send
// automation, and VST3 plugins with their settings. Written from the format's published descriptions and from what
// Live 12 said about trial sets; no file or template of Ableton's. What a set cannot hold is named in `notes`.
//
// Live fills in whatever a set leaves out, so only what the session knows is written. It refuses a set that
// disagrees with itself, though: every track needs one clip slot (and one freeze slot) per scene, a group one slot
// per scene, every strip one send per return, and a group's tracks must follow it directly.

#include "DawProjectExport.h"
#include "PluginStateConvert.h"

namespace alien::ableton {

namespace detail {
inline constexpr double sendOff = 0.0003162277571;   // Live's "off" is -70 dB, not zero
inline constexpr double loudest = 1.99526231;        // +6 dB, the top of Live's faders
inline constexpr double firstEventTime = -63072000.0;   // where Live keeps a lane's starting value

struct SetWriter {
    const SessionProjectData& data;
    const dawproject::ExportContext& context;
    juce::StringArray& notes;

    struct Strip {
        int volume{}, pan{};
        std::array<int, maxReturns> send{};   // by return slot; 0: none
        juce::XmlElement* envelopes{};
        int envelopeCount{};
    };

    int pointee{1000}, trackId{1}, sceneCount{1};
    std::vector<int> liveReturns;             // the return slots in use, in Live's order
    std::array<bool, maxBuses> busWritten{};
    std::vector<Strip> trackStrips;
    std::array<Strip, maxBuses> busStrips{};
    std::array<Strip, maxReturns> returnStrips{};
    Strip master;
    int tempoTarget{}, meterTarget{};
    std::map<juce::String, std::optional<dawproject::AudioInfo>> audio;

    void say(const juce::String& text) { notes.addIfNotAlreadyThere(text); }
    static double beats(std::int64_t ticks) { return static_cast<double>(ticks) / timeline::ticksPerBeat; }

    static juce::XmlElement* child(juce::XmlElement& parent, const char* tag) { return parent.createNewChildElement(tag); }
    static juce::XmlElement* text(juce::XmlElement& parent, const char* tag, const juce::String& value) {
        auto* e = child(parent, tag);
        e->setAttribute("Value", value);
        return e;
    }
    static juce::XmlElement* number(juce::XmlElement& parent, const char* tag, double value) {
        auto* e = child(parent, tag);
        e->setAttribute("Value", value);
        return e;
    }
    static juce::XmlElement* whole(juce::XmlElement& parent, const char* tag, juce::int64 value) {
        auto* e = child(parent, tag);
        e->setAttribute("Value", juce::String(value));
        return e;
    }
    static juce::XmlElement* flag(juce::XmlElement& parent, const char* tag, bool value) { return text(parent, tag, value ? "true" : "false"); }

    // A value Live can automate: its setting now and the id an envelope names it by.
    int parameter(juce::XmlElement& parent, const char* tag, double manual) {
        auto* e = child(parent, tag);
        number(*e, "Manual", manual);
        child(*e, "AutomationTarget")->setAttribute("Id", ++pointee);
        return pointee;
    }

    static double volume(double gain) { return std::clamp(std::isfinite(gain) ? gain : 1.0, sendOff, loudest); }
    bool busUsed(int b) const { return b >= 0 && b < maxBuses && data.buses[static_cast<std::size_t>(b)].used; }

    // ---- mixer --------------------------------------------------------------------------------------
    void mixer(juce::XmlElement& chain, const TrackSettings& s, bool sends, Strip& strip) {
        auto* m = child(chain, "Mixer");
        auto* list = child(*m, "Sends");
        int holder = 0;
        for (const int r : liveReturns) {
            const auto at = static_cast<std::size_t>(r);
            auto* h = child(*list, "TrackSendHolder");
            h->setAttribute("Id", holder++);
            const double level = sends ? static_cast<double>(s.send[at]) : 0.0;
            strip.send[at] = parameter(*h, "Send", level > 0 ? std::min(level, 1.0) : sendOff);
            flag(*h, "EnabledByUser", true);
        }
        auto* speaker = child(*m, "Speaker");
        flag(*speaker, "Manual", !s.mute);
        child(*speaker, "AutomationTarget")->setAttribute("Id", ++pointee);
        flag(*m, "SoloSink", s.solo);
        strip.pan = parameter(*m, "Pan", std::clamp(static_cast<double>(s.pan), -1.0, 1.0));
        strip.volume = parameter(*m, "Volume", volume(s.gain));
    }

    static void name(juce::XmlElement& track, const juce::String& value) {
        auto* e = child(track, "Name");
        text(*e, "EffectiveName", value);
        text(*e, "UserName", value);
    }

    static juce::String hex(const juce::MemoryBlock& bytes) {
        return juce::String::toHexString(bytes.getData(), static_cast<int>(bytes.getSize()), 0).toUpperCase();
    }

    void devices(juce::XmlElement& chain, const PluginRackState& rack) {
        auto* list = child(*child(chain, "DeviceChain"), "Devices");
        int id = 0;
        const auto add = [&](const PluginState& state, bool instrument) {
            if (state.descriptionXml.isEmpty()) return;
            dawproject::PluginRef ref;
            if (!context.plugin || !context.plugin(state, instrument, ref) || ref.format != "VST3" || ref.id.length() != 32) {
                say("Plugins that are not VST3 and built-in effects could not be written; Live will not have them.");
                return;
            }
            auto* device = child(*list, "PluginDevice");
            device->setAttribute("Id", id++);
            auto* on = child(*device, "On");
            flag(*on, "Manual", !state.bypass);
            child(*on, "AutomationTarget")->setAttribute("Id", ++pointee);
            auto* info = child(*child(*device, "PluginDesc"), "Vst3PluginInfo");
            info->setAttribute("Id", 0);
            plugin_state::Vst3Chunks chunks;
            if (plugin_state::readVstPreset(ref.state, chunks) && !chunks.component.isEmpty()) {
                auto* preset = child(*child(*info, "Preset"), "Vst3Preset");
                preset->setAttribute("Id", 0);
                child(*preset, "ProcessorState")->addTextElement(hex(chunks.component));
                child(*preset, "ControllerState")->addTextElement(hex(chunks.controller));
            } else if (!ref.state.isEmpty())
                say("A plugin's settings could not be read; it loads in Live with its defaults.");
            text(*info, "Name", ref.name);
            auto* uid = child(*info, "Uid");
            for (int i = 0; i < 4; ++i)   // Live writes the class id as four signed 32-bit numbers
                whole(*uid, ("Fields." + juce::String(i)).toRawUTF8(),
                      static_cast<std::int32_t>(static_cast<std::uint32_t>(ref.id.substring(i * 8, i * 8 + 8).getHexValue64())));
            whole(*info, "DeviceType", instrument ? 1 : 2);
        };
        add(rack.instrument, true);
        for (const auto& effect : rack.effects) add(effect, false);
        if (!rack.layers.empty() || !rack.midiEffect.empty() || !rack.padInserts.empty() || rack.parallel.chains > 0)
            say("Layers, note effects, pad inserts and parallel chains are written only as far as a plain chain goes.");
    }

    // ---- clips --------------------------------------------------------------------------------------
    static juce::XmlElement* clip(juce::XmlElement& parent, const char* tag, int id, double start, double end, double loopStart,
                                  double loopEnd, double startRelative, bool loop, const juce::String& title, bool muted) {
        auto* c = child(parent, tag);
        c->setAttribute("Id", id);
        c->setAttribute("Time", start);
        number(*c, "CurrentStart", start);
        number(*c, "CurrentEnd", end);
        auto* l = child(*c, "Loop");
        number(*l, "LoopStart", loopStart);
        number(*l, "LoopEnd", loopEnd);
        number(*l, "StartRelative", startRelative);
        flag(*l, "LoopOn", loop);
        text(*c, "Name", title);
        flag(*c, "Disabled", muted);
        return c;
    }

    void noteContent(juce::XmlElement& c, const PianoRollPattern& pattern) {
        std::map<int, std::vector<const PianoRollNote*>> keys;
        for (const auto& n : pattern.notes) keys[n.pitch].push_back(&n);
        auto* holder = child(c, "Notes");
        auto* tracks = child(*holder, "KeyTracks");
        int keyId = 0, noteId = 0;
        for (auto& [pitch, list] : keys) {
            std::stable_sort(list.begin(), list.end(), [](const auto* x, const auto* y) { return x->startStep < y->startStep; });
            auto* key = child(*tracks, "KeyTrack");
            key->setAttribute("Id", keyId++);
            auto* events = child(*key, "Notes");
            for (const auto* n : list) {
                auto* e = child(*events, "MidiNoteEvent");
                e->setAttribute("Time", n->startStep / 4.0);
                e->setAttribute("Duration", n->lengthSteps / 4.0);
                e->setAttribute("Velocity", static_cast<double>(n->velocity) * 127.0);
                e->setAttribute("VelocityDeviation", n->performance.velocityDeviation);
                e->setAttribute("OffVelocity", 64);
                e->setAttribute("Probability", static_cast<double>(std::clamp(n->probability, 0.0f, 1.0f)));
                e->setAttribute("IsEnabled", "true");
                e->setAttribute("NoteId", ++noteId);
            }
            whole(*key, "MidiKey", pitch);
        }
        whole(*child(*holder, "NoteIdGenerator"), "NextId", noteId + 1);
        if (!pattern.controllers.empty()) say("Controller, pitch bend and pressure data in clips was not exported.");
    }

    // A MIDI clip. It is a loop in Live only when it plays past the end of its notes.
    void midiClip(juce::XmlElement& parent, int id, double start, double length, double offset, const SessionProjectClip& source,
                  bool muted, bool alwaysLoop) {
        const double content = source.pattern->loopSteps / 4.0;
        const bool loop = alwaysLoop || offset + length > content + 1.0e-9;
        auto* c = loop ? clip(parent, "MidiClip", id, start, start + length, 0.0, content, std::fmod(offset, content), true, source.name, muted)
                       : clip(parent, "MidiClip", id, start, start + length, offset, offset + length, 0.0, false, source.name, muted);
        noteContent(*c, *source.pattern);
    }

    const dawproject::AudioInfo* audioInfo(const juce::String& path) {
        auto found = audio.find(path);
        if (found == audio.end()) {
            dawproject::AudioInfo info;
            const juce::File file(path);
            const bool read = file.existsAsFile() && context.audio && context.audio(path, info) && info.seconds > 0 && info.sampleRate > 0;
            if (!read) say("Audio file \"" + file.getFileName() + "\" could not be read and was left out.");
            found = audio.emplace(path, read ? std::optional<dawproject::AudioInfo>(info) : std::nullopt).first;
        }
        return found->second ? &*found->second : nullptr;
    }

    struct AudioPlay {
        double gain{1.0}, fadeIn{}, fadeOut{};
        int transpose{}, detune{}, mode{4};   // Live's warp modes: 0 Beats, 2 Texture, 3 Re-Pitch, 4 Complex
        std::vector<std::pair<double, double>> markers;   // seconds, beats; empty: not warped
    };

    static void audioContent(juce::XmlElement& c, const juce::String& path, const dawproject::AudioInfo& info, const AudioPlay& play,
                             double bpm) {
        flag(c, "IsWarped", !play.markers.empty());
        auto* sample = child(c, "SampleRef");
        auto* file = child(*sample, "FileRef");
        whole(*file, "RelativePathType", 0);
        text(*file, "RelativePath", {});
        text(*file, "Path", path.replaceCharacter('\\', '/'));   // Live wants the whole path, with forward slashes
        whole(*file, "Type", 1);
        whole(*sample, "DefaultDuration", static_cast<juce::int64>(std::llround(info.seconds * info.sampleRate)));
        whole(*sample, "DefaultSampleRate", info.sampleRate);
        whole(c, "WarpMode", play.mode);
        auto* fades = child(c, "Fades");
        number(*fades, "FadeInLength", play.fadeIn);
        number(*fades, "FadeOutLength", play.fadeOut);
        whole(c, "PitchCoarse", play.transpose);
        number(c, "PitchFine", play.detune);
        number(c, "SampleVolume", play.gain);
        auto* markers = child(c, "WarpMarkers");
        // An unwarped clip still carries the two markers Live starts every clip with.
        const std::vector<std::pair<double, double>> plain{{0.0, 0.0}, {0.03125 * 60.0 / bpm, 0.03125}};
        int id = 0;
        for (const auto& [seconds, beat] : play.markers.empty() ? plain : play.markers) {
            auto* m = child(*markers, "WarpMarker");
            m->setAttribute("Id", id++);
            m->setAttribute("SecTime", seconds);
            m->setAttribute("BeatTime", beat);
        }
    }

    // Markers that play the file at the project's tempo, so Live can loop it.
    std::vector<std::pair<double, double>> straight(const dawproject::AudioInfo& info) const {
        return {{0.0, 0.0}, {info.seconds, info.seconds * data.bpm / 60.0}};
    }

    void region(juce::XmlElement& events, int id, const timeline::Region& r, int row, bool audioTrack) {
        const SessionProjectClip* source = nullptr;
        if (r.clip != 0) {
            if (const auto found = data.placementClips.find(r.clip); found != data.placementClips.end()) source = &found->second;
        } else if (r.rackClip == 0 && r.source >= 0 && r.source < data.sceneCount())
            source = &data.clips[static_cast<std::size_t>(r.source)][static_cast<std::size_t>(row)];
        if (source == nullptr) { say("Channel Rack clips on the Song were not exported."); return; }
        const double start = beats(r.start), length = beats(r.length);
        if (source->audioFilePath.isEmpty()) {
            if (!source->pattern->empty() && !audioTrack) midiClip(events, id, start, length, beats(r.offset), *source, r.muted, false);
            return;
        }
        if (!audioTrack) return;   // said once, where the track is written
        const auto* info = audioInfo(source->audioFilePath);
        if (info == nullptr) return;
        if (r.reversed) say("Reversed audio clips play forwards in Live.");
        AudioPlay play;
        play.gain = r.gain;
        play.fadeIn = beats(r.fadeIn);
        play.fadeOut = beats(r.fadeOut);
        play.transpose = r.transpose;
        play.detune = r.detune;
        play.mode = r.warpMode == timeline::WarpMode::repitch ? 3 : r.warpMode == timeline::WarpMode::beats || r.warpMode == timeline::WarpMode::slices ? 0
                  : r.warpMode == timeline::WarpMode::texture || r.warpMode == timeline::WarpMode::cycles ? 2 : r.warpMode == timeline::WarpMode::complex ? 6 : 4;
        for (const auto& marker : r.warp) play.markers.emplace_back(marker.seconds, beats(marker.tick));
        juce::XmlElement* c = nullptr;
        if (play.markers.empty() && !r.loopSource) {   // an unwarped clip's start and end are in seconds
            c = clip(events, "AudioClip", id, start, start + length, r.audioOffset, r.audioOffset + length * 60.0 / data.bpm, 0.0, false,
                     source->name, r.muted);
        } else {
            double from = beats(r.offset);
            if (play.markers.empty()) {
                play.markers = straight(*info);
                from = r.audioOffset * data.bpm / 60.0;
                say("Looped audio was warped at the project's tempo so that Live can loop it.");
            }
            c = r.loopSource ? clip(events, "AudioClip", id, start, start + length, 0.0, play.markers.back().second, from, true, source->name, r.muted)
                             : clip(events, "AudioClip", id, start, start + length, from, from + length, 0.0, false, source->name, r.muted);
        }
        audioContent(*c, source->audioFilePath, *info, play, data.bpm);
    }

    void slots(juce::XmlElement& sequencer, int row, bool audioTrack, bool filled) {
        auto* list = child(sequencer, "ClipSlotList");
        for (int scene = 0; scene < sceneCount; ++scene) {
            auto* slot = child(*list, "ClipSlot");
            slot->setAttribute("Id", scene);
            auto* value = child(*child(*slot, "ClipSlot"), "Value");
            if (!filled || scene >= data.sceneCount()) continue;
            const auto& cell = data.clips[static_cast<std::size_t>(scene)][static_cast<std::size_t>(row)];
            if (cell.audioFilePath.isEmpty()) {
                if (!cell.pattern->empty() && !audioTrack) midiClip(*value, 0, 0.0, cell.pattern->loopSteps / 4.0, 0.0, cell, false, true);
                continue;
            }
            if (!audioTrack) continue;
            const auto* info = audioInfo(cell.audioFilePath);
            if (info == nullptr) continue;
            AudioPlay play;
            const double length = info->seconds * data.bpm / 60.0;
            if (cell.audioLoop) play.markers = straight(*info);
            auto* c = cell.audioLoop ? clip(*value, "AudioClip", 0, 0.0, length, 0.0, length, 0.0, true, cell.name, false)
                                     : clip(*value, "AudioClip", 0, 0.0, length, 0.0, info->seconds, 0.0, false, cell.name, false);
            audioContent(*c, cell.audioFilePath, *info, play, data.bpm);
        }
    }

    // ---- tracks -------------------------------------------------------------------------------------
    juce::XmlElement* envelopesOf(juce::XmlElement& track) { return child(*child(track, "AutomationEnvelopes"), "Envelopes"); }

    void sessionTrack(juce::XmlElement& tracks, int row, int group) {
        const auto at = static_cast<std::size_t>(row);
        const auto& s = data.trackSettings[at];
        bool hasAudio = false, hasNotes = false;
        for (int scene = 0; scene < data.sceneCount(); ++scene) {
            const auto& cell = data.clips[static_cast<std::size_t>(scene)][at];
            hasAudio = hasAudio || cell.audioFilePath.isNotEmpty();
            hasNotes = hasNotes || (cell.audioFilePath.isEmpty() && !cell.pattern->empty());
        }
        std::vector<const timeline::Region*> regions;
        for (const auto& r : data.timeline.regions)
            if (r.row == row) {
                regions.push_back(&r);
                if (r.clip != 0) hasNotes = true;
            }
        std::stable_sort(regions.begin(), regions.end(), [](const auto* x, const auto* y) { return x->start < y->start; });
        const bool audioTrack = hasAudio && !hasNotes;
        if (hasAudio && hasNotes)
            say("A track with both notes and audio became a MIDI track; Live has no track for both, so its audio clips were left out.");

        auto* t = child(tracks, audioTrack ? "AudioTrack" : "MidiTrack");
        t->setAttribute("Id", trackId++);
        name(*t, data.trackNames[at].isEmpty() ? "Track " + juce::String(row + 1) : data.trackNames[at]);
        whole(*t, "TrackGroupId", group);
        auto& strip = trackStrips[at];
        strip.envelopes = envelopesOf(*t);
        auto* chain = child(*t, "DeviceChain");
        mixer(*chain, s, true, strip);
        auto* sequencer = child(*chain, "MainSequencer");
        slots(*sequencer, row, audioTrack, true);
        auto* events = child(*child(*child(*sequencer, audioTrack ? "Sample" : "ClipTimeable"), "ArrangerAutomation"), "Events");
        int id = 0;
        for (const auto* r : regions) region(*events, id++, *r, row, audioTrack);
        slots(*child(*chain, "FreezeSequencer"), row, audioTrack, false);
        const PluginRackState none;
        const auto& rack = at < data.plugins.size() ? data.plugins[at] : none;
        devices(*chain, rack);
        if (hasNotes && rack.instrument.descriptionXml.isEmpty())
            say("Alien Studio's built-in instruments are not part of a Live set; give those tracks an instrument in Live.");
    }

    // A group bus, then the buses and tracks that feed it: Live wants a group's tracks directly after it.
    void bus(juce::XmlElement& tracks, int b, int parent, int depth) {
        const auto at = static_cast<std::size_t>(b);
        busWritten[at] = true;
        const int id = trackId++;
        auto* t = child(tracks, "GroupTrack");
        t->setAttribute("Id", id);
        name(*t, data.buses[at].name);
        whole(*t, "TrackGroupId", parent);
        busStrips[at].envelopes = envelopesOf(*t);
        auto* groupSlots = child(*t, "Slots");
        for (int scene = 0; scene < sceneCount; ++scene) child(*groupSlots, "GroupTrackSlot")->setAttribute("Id", scene);
        auto* chain = child(*t, "DeviceChain");
        mixer(*chain, data.buses[at].settings.asTrack(), false, busStrips[at]);
        devices(*chain, data.busPlugins[at]);
        if (depth < maxBuses)
            for (int other = 0; other < maxBuses; ++other)
                if (busUsed(other) && !busWritten[static_cast<std::size_t>(other)] && data.buses[static_cast<std::size_t>(other)].settings.output == b)
                    bus(tracks, other, id, depth + 1);
        for (int row = 0; row < data.trackCount(); ++row)
            if (data.trackSettings[static_cast<std::size_t>(row)].output == b) sessionTrack(tracks, row, id);
    }

    // The outermost group a bus sits in.
    int outermost(int b) const {
        for (int step = 0; step < maxBuses; ++step) {
            const int to = data.buses[static_cast<std::size_t>(b)].settings.output;
            if (!busUsed(to) || to == b) break;
            b = to;
        }
        return b;
    }

    void allTracks(juce::XmlElement& tracks) {
        for (int row = 0; row < data.trackCount(); ++row) {
            const int to = data.trackSettings[static_cast<std::size_t>(row)].output;
            if (!busUsed(to)) sessionTrack(tracks, row, -1);
            else if (const int top = outermost(to); !busWritten[static_cast<std::size_t>(top)]) bus(tracks, top, -1, 0);
        }
        for (int b = 0; b < maxBuses; ++b)   // groups nothing plays into
            if (busUsed(b) && !busWritten[static_cast<std::size_t>(b)]) {
                const int top = outermost(b);
                bus(tracks, busWritten[static_cast<std::size_t>(top)] ? b : top, -1, 0);
            }
        for (const int r : liveReturns) {
            const auto at = static_cast<std::size_t>(r);
            auto* t = child(tracks, "ReturnTrack");
            t->setAttribute("Id", trackId++);
            name(*t, data.returns[at].name);
            whole(*t, "TrackGroupId", -1);
            returnStrips[at].envelopes = envelopesOf(*t);
            auto* chain = child(*t, "DeviceChain");
            mixer(*chain, data.returns[at].settings.asTrack(), false, returnStrips[at]);
            devices(*chain, data.returnPlugins[at]);
        }
    }

    // ---- automation ---------------------------------------------------------------------------------
    static juce::XmlElement* envelope(Strip& strip, int target) {
        auto* e = child(*strip.envelopes, "AutomationEnvelope");
        e->setAttribute("Id", strip.envelopeCount++);
        whole(*child(*e, "EnvelopeTarget"), "PointeeId", target);
        return child(*child(*e, "Automation"), "Events");
    }
    static juce::XmlElement* eventAt(juce::XmlElement& events, const char* tag, double time) {
        auto* e = child(events, tag);
        e->setAttribute("Id", events.getNumChildElements() - 1);
        e->setAttribute("Time", time);
        return e;
    }
    static void event(juce::XmlElement& events, const char* tag, double time, double value) {
        eventAt(events, tag, time)->setAttribute("Value", value);
    }
    static void wholeEvent(juce::XmlElement& events, double time, int value) { eventAt(events, "EnumEvent", time)->setAttribute("Value", value); }

    void lane(Strip& strip, int target, const std::vector<automation::Point>& points, bool enabled, double lowest, double highest) {
        if (points.empty() || target == 0 || strip.envelopes == nullptr) return;
        if (!enabled) say("Switched-off automation was exported as ordinary automation.");
        auto& events = *envelope(strip, target);
        const auto fit = [&](float value) { return std::clamp(static_cast<double>(value), lowest, highest); };
        event(events, "FloatEvent", firstEventTime, fit(points.front().value));
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = points[i];
            event(events, "FloatEvent", beats(p.tick), fit(p.value));
            // Live has no held point: the value stays until a second event at the next point's time.
            if (p.curve == automation::Curve::hold && i + 1 < points.size()) event(events, "FloatEvent", beats(points[i + 1].tick), fit(p.value));
            if (p.curve == automation::Curve::exponential || p.curve == automation::Curve::bezier)
                say("Curved automation was written as straight lines.");
        }
    }

    void mixLane(Strip& strip, automation::Parameter parameter, const std::vector<automation::Point>& points, bool enabled) {
        if (parameter == automation::Parameter::volume) lane(strip, strip.volume, points, enabled, sendOff, loudest);
        else if (parameter == automation::Parameter::pan) lane(strip, strip.pan, points, enabled, -1.0, 1.0);
        else if (!points.empty()) say("Mute automation was not exported.");
    }

    void automation_() {
        for (const auto& l : data.timeline.automationLanes) {
            if (l.track < 0 || l.track >= data.trackCount() || l.points.empty()) continue;
            auto& strip = trackStrips[static_cast<std::size_t>(l.track)];
            const int send = automation::sendIndex(l.parameter);
            if (send >= 0 && send < maxReturns) lane(strip, strip.send[static_cast<std::size_t>(send)], l.points, l.enabled, sendOff, 1.0);
            else if (l.parameter == automation::Parameter::volume || l.parameter == automation::Parameter::pan
                     || l.parameter == automation::Parameter::mute)
                mixLane(strip, l.parameter, l.points, l.enabled);
            else say("Automation of built-in synth settings is not part of a Live set.");
        }
        for (const auto& l : data.timeline.mixLanes) {
            if (l.points.empty()) continue;
            if (l.stage == automation::MixStage::master) mixLane(master, l.parameter, l.points, l.enabled);
            else if (l.stage == automation::MixStage::bus && busUsed(l.index)) mixLane(busStrips[static_cast<std::size_t>(l.index)], l.parameter, l.points, l.enabled);
            else if (l.stage == automation::MixStage::returnTrack && l.index >= 0 && l.index < maxReturns
                     && data.returns[static_cast<std::size_t>(l.index)].used)
                mixLane(returnStrips[static_cast<std::size_t>(l.index)], l.parameter, l.points, l.enabled);
            else say("Automation of Channel Rack channels was not exported.");
        }
    }

    // Live stores a time signature as (numerator - 1) + 99 * log2(denominator).
    static int signature(int numerator, int denominator) {
        int power = 0;
        while ((1 << (power + 1)) <= denominator && power < 4) ++power;
        return std::clamp(numerator, 1, 99) - 1 + 99 * power;
    }

    void masterTrack(juce::XmlElement& live) {
        auto* t = child(live, "MasterTrack");
        name(*t, "Master");
        master.envelopes = envelopesOf(*t);
        auto* chain = child(*t, "DeviceChain");
        auto* m = child(*chain, "Mixer");
        if (data.masterGain > loudest + 1.0e-6) say("The master volume was lowered to +6 dB, the loudest Live's master can be.");
        master.pan = parameter(*m, "Pan", 0.0);
        master.volume = parameter(*m, "Volume", volume(data.masterGain));
        const double bpm = std::clamp(data.bpm, 20.0, 999.0);
        tempoTarget = parameter(*m, "Tempo", bpm);
        const auto meter = data.timeline.meterMap();
        const auto first = meter.meterAtBar(0);
        auto* time = child(*m, "TimeSignature");   // a whole number: Live refuses "200.0" here
        whole(*time, "Manual", signature(first.numerator, first.denominator));
        child(*time, "AutomationTarget")->setAttribute("Id", ++pointee);
        meterTarget = pointee;
        devices(*chain, data.masterPlugins);

        if (!data.timeline.tempoChanges.empty()) {   // a sudden change is two events at one time
            auto& events = *envelope(master, tempoTarget);
            event(events, "FloatEvent", firstEventTime, bpm);
            double previous = bpm;
            for (const auto& c : data.timeline.tempoChanges) {
                const double next = std::clamp(c.bpm, 20.0, 999.0);
                event(events, "FloatEvent", beats(c.tick), previous);
                event(events, "FloatEvent", beats(c.tick), next);
                previous = next;
            }
        }
        bool changes = false;
        for (const auto& c : meter.changes) changes = changes || meter.tickOfBar(c.bar) > 0;
        if (changes) {
            auto& events = *envelope(master, meterTarget);
            wholeEvent(events, firstEventTime, signature(first.numerator, first.denominator));
            for (const auto& c : meter.changes)
                if (const auto tick = meter.tickOfBar(c.bar); tick > 0) wholeEvent(events, beats(tick), signature(c.numerator, c.denominator));
        }
    }

    std::unique_ptr<juce::XmlElement> set() {
        auto root = std::make_unique<juce::XmlElement>("Ableton");
        root->setAttribute("MajorVersion", "5");
        root->setAttribute("MinorVersion", "11.0_433");
        root->setAttribute("SchemaChangeCount", "3");
        root->setAttribute("Creator", "Ableton Live 11.0");
        root->setAttribute("Revision", "");
        auto& live = *child(*root, "LiveSet");
        auto* next = whole(live, "NextPointeeId", 0);

        const auto filled = [](const SessionProjectClip& cell) { return cell.audioFilePath.isNotEmpty() || !cell.pattern->empty(); };
        for (int s = 0; s < data.sceneCount(); ++s) {
            const auto at = static_cast<std::size_t>(s);
            if (data.sceneNames[at].isNotEmpty() || std::any_of(data.clips[at].begin(), data.clips[at].end(), filled)) sceneCount = s + 1;
        }
        for (int r = 0; r < maxReturns; ++r)
            if (data.returns[static_cast<std::size_t>(r)].used) liveReturns.push_back(r);
        trackStrips.resize(static_cast<std::size_t>(data.trackCount()));

        allTracks(*child(live, "Tracks"));
        for (const auto& r : data.timeline.regions)
            if (r.row < 0 || r.row >= data.trackCount()) say("Channel Rack lanes were not exported.");
        masterTrack(live);
        automation_();

        // Live sets pre or post fader once for each return, not for each track's send.
        auto* pre = child(live, "SendsPre");
        int holder = 0;
        for (const int r : liveReturns) {
            const auto at = static_cast<std::size_t>(r);
            bool before = false, after = false;
            for (const auto& s : data.trackSettings)
                if (s.send[at] > 0.0f) (s.sendPre[at] ? before : after) = true;
            if (before && after) say("Live sets pre or post fader for a whole return; \"" + data.returns[at].name + "\" became pre-fader for every track.");
            auto* e = child(*pre, "SendPreBool");
            e->setAttribute("Id", holder++);
            e->setAttribute("Value", before ? "true" : "false");
        }
        auto* scenes = child(live, "Scenes");
        for (int s = 0; s < sceneCount; ++s) {
            auto* scene = child(*scenes, "Scene");
            scene->setAttribute("Id", s);
            text(*scene, "Name", s < data.sceneCount() ? data.sceneNames[static_cast<std::size_t>(s)] : juce::String{});
        }
        auto* locators = child(*child(live, "Locators"), "Locators");
        int id = 0;
        for (const auto& m : data.timeline.markers) {
            auto* locator = child(*locators, "Locator");
            locator->setAttribute("Id", id++);
            number(*locator, "Time", beats(m.tick));
            text(*locator, "Name", juce::String::fromUTF8(m.name.c_str()));
        }
        next->setAttribute("Value", pointee + 1);
        return root;
    }
};
} // namespace detail

// The set as XML, before it is compressed.
inline std::unique_ptr<juce::XmlElement> document(const SessionProjectData& data, const dawproject::ExportContext& context,
                                                  juce::StringArray& notes) {
    detail::SetWriter writer{data, context, notes};
    return writer.set();
}

// Writes `data` to `target`, replacing it only when the whole set was written.
inline bool write(const SessionProjectData& data, const juce::File& target, const dawproject::ExportContext& context,
                  juce::StringArray& notes, juce::String& error) {
    const auto xml = document(data, context, notes);
    juce::TemporaryFile temporary(target);
    {
        juce::FileOutputStream stream(temporary.getFile());
        if (!stream.openedOk()) { error = "The file could not be written."; return false; }
        {
            juce::GZIPCompressorOutputStream zip(stream, 6, juce::GZIPCompressorOutputStream::windowBitsGZIP);
            zip << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
            xml->writeTo(zip, juce::XmlElement::TextFormat().withoutHeader());
        }
        stream.flush();
        if (stream.getStatus().failed()) { error = "The file could not be written."; return false; }
    }
    if (!temporary.overwriteTargetFileWithTemporary()) { error = "The file could not be replaced."; return false; }
    return true;
}

} // namespace alien::ableton
