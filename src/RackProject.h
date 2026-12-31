#pragma once
// The Channel Rack inside a project file (format version 7, steps with gate, nudge
// and ratchet from version 12): channels with their sound and mixer settings, and
// the pattern bank. Built-in sounds are saved by
// name and regenerated on load; other samples are saved as file references and
// handled like drum-pad samples (relative paths, collected on a portable save,
// relinkable when missing).
#include "RackModel.h"
#include "UserSynthPatch.h"
#include "ClipLibrary.h"
#include "PluginState.h"
#include <limits>
#include <juce_core/juce_core.h>
#include <cmath>

namespace alien::rack {

namespace detail {
inline juce::String text(const std::string& value) { return juce::String::fromUTF8(value.c_str(), static_cast<int>(value.size())); }
inline bool isNumber(const juce::var& v) { return v.isInt() || v.isInt64() || v.isDouble(); }
inline bool integerIn(const juce::var& v, int low, int high, int& out) {
    if (!(v.isInt() || v.isInt64())) return false;
    const auto value = static_cast<juce::int64>(v);
    if (value < low || value > high) return false;
    out = static_cast<int>(value); return true;
}
inline bool floatIn(const juce::var& v, float low, float high, float& out) {
    if (!isNumber(v)) return false;
    const double value = static_cast<double>(v);
    if (!std::isfinite(value) || value < low || value > high) return false;
    out = static_cast<float>(value); return true;
}
// Drum and string settings (formats 57 and 58 on channels, 59 on Session tracks), as JSON objects and back.
inline juce::var drumToVar(const DrumSettings& d) {
    auto drum = juce::var(new juce::DynamicObject()); auto* o = drum.getDynamicObject();
    o->setProperty("tune", static_cast<double>(d.tune)); o->setProperty("decay", static_cast<double>(d.decay));
    o->setProperty("punch", static_cast<double>(d.punch)); o->setProperty("noise", static_cast<double>(d.noise));
    o->setProperty("tone", static_cast<double>(d.tone));
    return drum;
}
inline bool drumFromVar(const juce::var& value, DrumSettings& d) {
    using D = DrumSettings;
    const auto* o = value.getDynamicObject();
    return o != nullptr && floatIn(o->getProperty("tune"), -D::maxTune, D::maxTune, d.tune)
        && floatIn(o->getProperty("decay"), D::minDecay, D::maxDecay, d.decay) && floatIn(o->getProperty("punch"), 0.0f, D::maxPunch, d.punch)
        && floatIn(o->getProperty("noise"), 0.0f, D::maxNoise, d.noise) && floatIn(o->getProperty("tone"), -D::maxTone, D::maxTone, d.tone);
}
// A sample channel's shape (format 80), as a JSON object and back.
inline juce::var shapeToVar(const SampleShape& s) {
    auto shape = juce::var(new juce::DynamicObject()); auto* o = shape.getDynamicObject();
    o->setProperty("start", static_cast<double>(s.start)); o->setProperty("reverse", s.reverse);
    o->setProperty("fineCents", static_cast<double>(s.fineCents)); o->setProperty("envelope", s.envelope);
    o->setProperty("attackMs", static_cast<double>(s.attackMs)); o->setProperty("holdMs", static_cast<double>(s.holdMs));
    o->setProperty("decayMs", static_cast<double>(s.decayMs)); o->setProperty("sustain", static_cast<double>(s.sustain));
    o->setProperty("releaseMs", static_cast<double>(s.releaseMs)); o->setProperty("filter", static_cast<int>(s.filter));
    o->setProperty("cutoff", static_cast<double>(s.cutoff));
    if (s.loop || s.loopStart != 0.0f || s.loopEnd != 1.0f) {   // format 82
        o->setProperty("loop", s.loop); o->setProperty("pingPong", s.pingPong); o->setProperty("loopStart", static_cast<double>(s.loopStart));
        o->setProperty("loopEnd", static_cast<double>(s.loopEnd)); o->setProperty("crossfadeMs", static_cast<double>(s.crossfadeMs));
    }
    return shape;
}
inline bool shapeFromVar(const juce::var& value, SampleShape& s) {
    using S = SampleShape;
    const auto* o = value.getDynamicObject();
    int filter = 0;
    if (o == nullptr || !o->getProperty("reverse").isBool() || !o->getProperty("envelope").isBool()
        || !floatIn(o->getProperty("start"), 0.0f, S::maxStart, s.start) || !floatIn(o->getProperty("fineCents"), -S::maxFineCents, S::maxFineCents, s.fineCents)
        || !floatIn(o->getProperty("attackMs"), 0.0f, S::maxStageMs, s.attackMs) || !floatIn(o->getProperty("holdMs"), 0.0f, S::maxStageMs, s.holdMs)
        || !floatIn(o->getProperty("decayMs"), 0.0f, S::maxStageMs, s.decayMs) || !floatIn(o->getProperty("sustain"), 0.0f, 1.0f, s.sustain)
        || !floatIn(o->getProperty("releaseMs"), 0.0f, S::maxStageMs, s.releaseMs) || !integerIn(o->getProperty("filter"), 0, S::filterHighPass, filter)
        || !floatIn(o->getProperty("cutoff"), S::minCutoff, S::maxCutoff, s.cutoff)) return false;
    s.reverse = static_cast<bool>(o->getProperty("reverse")); s.envelope = static_cast<bool>(o->getProperty("envelope"));
    s.filter = static_cast<std::uint8_t>(filter);
    if (o->hasProperty("loop")) {   // absent before format 82
        if (!o->getProperty("loop").isBool() || !o->getProperty("pingPong").isBool() || !floatIn(o->getProperty("loopStart"), 0.0f, 1.0f, s.loopStart)
            || !floatIn(o->getProperty("loopEnd"), 0.0f, 1.0f, s.loopEnd) || !floatIn(o->getProperty("crossfadeMs"), 0.0f, S::maxCrossfadeMs, s.crossfadeMs)) return false;
        s.loop = static_cast<bool>(o->getProperty("loop")); s.pingPong = static_cast<bool>(o->getProperty("pingPong"));
    }
    return s.valid();
}
inline juce::var stringsToVar(const StringSettings& s) {
    auto strings = juce::var(new juce::DynamicObject()); auto* o = strings.getDynamicObject();
    o->setProperty("position", static_cast<double>(s.position)); o->setProperty("brightness", static_cast<double>(s.brightness));
    o->setProperty("ring", static_cast<double>(s.ring)); o->setProperty("stiffness", static_cast<double>(s.stiffness));
    o->setProperty("pressure", static_cast<double>(s.pressure)); o->setProperty("speed", static_cast<double>(s.speed));
    return strings;
}
inline bool stringsFromVar(const juce::var& value, StringSettings& s) {
    using S = StringSettings;
    const auto* o = value.getDynamicObject();
    return o != nullptr && floatIn(o->getProperty("position"), S::minPosition, S::maxPosition, s.position)
        && floatIn(o->getProperty("brightness"), -S::maxBrightness, S::maxBrightness, s.brightness)
        && floatIn(o->getProperty("ring"), S::minRing, S::maxRing, s.ring) && floatIn(o->getProperty("stiffness"), 0.0f, S::maxStiffness, s.stiffness)
        && floatIn(o->getProperty("pressure"), -S::maxBow, S::maxBow, s.pressure) && floatIn(o->getProperty("speed"), -S::maxBow, S::maxBow, s.speed);
}
} // namespace detail

inline std::uint64_t savedClipId(const Project& project, int slot) {
    auto id = project.clips[static_cast<std::size_t>(slot)];
    if (id == 0) {
        id = static_cast<std::uint64_t>(slot + 1);
        while (std::find(project.clips.begin(), project.clips.end(), id) != project.clips.end()) id += maxPatterns;
    }
    return id;
}
inline juce::var rackToVar(const Project& project, bool identities = false) {
    auto root = juce::var(new juce::DynamicObject());
    auto* object = root.getDynamicObject();
    object->setProperty("swing", static_cast<double>(project.swing));
    object->setProperty("selectedPattern", project.selectedPattern);
    object->setProperty("nameColumnWidth", project.nameColumnWidth);
    juce::Array<juce::var> channels;
    for (int c = 0; c < project.channelCount; ++c) {
        const auto i = static_cast<std::size_t>(c);
        auto value = juce::var(new juce::DynamicObject());
        auto* channel = value.getDynamicObject();
        channel->setProperty("name", detail::text(project.info[i].name));
        if (identities) channel->setProperty("lane", detail::text(library::toHex(project.lanes[i])));
        channel->setProperty("sample", detail::text(project.info[i].sample));
        if (project.info[i].soundFontPreset != 0) channel->setProperty("soundFontPreset", project.info[i].soundFontPreset);   // format 135
        if (!project.info[i].wholeSample()) {   // a slice of its file (format 37)
            channel->setProperty("sliceStart", static_cast<juce::int64>(project.info[i].sliceStart));
            channel->setProperty("sliceEnd", static_cast<juce::int64>(project.info[i].sliceEnd));
        }
        if (project.info[i].hasZones()) {   // parts of its file on keys (format 38)
            juce::Array<juce::var> zones;
            for (const auto& z : *project.info[i].zones) {
                auto zone = juce::var(new juce::DynamicObject());
                auto* o = zone.getDynamicObject();
                o->setProperty("start", static_cast<juce::int64>(z.start)); o->setProperty("end", static_cast<juce::int64>(z.end));
                o->setProperty("low", z.low); o->setProperty("high", z.high); o->setProperty("root", z.root);
                if (!z.file.empty()) o->setProperty("file", detail::text(z.file));   // a multisample's own file (format 39)
                zones.add(zone);
            }
            channel->setProperty("zones", zones);
        }
        channel->setProperty("volume", static_cast<double>(project.channels[i].volume));
        channel->setProperty("pan", static_cast<double>(project.channels[i].pan));
        channel->setProperty("mute", project.channels[i].mute);
        channel->setProperty("solo", project.channels[i].solo);
        channel->setProperty("output", static_cast<int>(project.channels[i].output));
        channel->setProperty("chokeGroup", static_cast<int>(project.channels[i].chokeGroup));
        channel->setProperty("instrumentPreset", project.channels[i].instrumentPreset);
        if (const auto& custom = project.channels[i].customPatch.value)
            channel->setProperty("userPatch", user_synth::toVar(project.channels[i].instrumentPreset, *custom));
        // A layer channel (format 43): its members as rows, so the file reads back the same with or without lanes.
        if (project.info[i].isLayer()) {
            juce::Array<juce::var> rows;
            for (const auto lane : project.info[i].layers) if (const int row = project.rowOfLane(lane); row >= 0) rows.add(row);
            channel->setProperty("layers", rows);
        }
        // Granular playback (format 42), written only when it differs from the default.
        if (const auto& g = project.channels[i].granular; !g.isDefault()) {
            auto granular = juce::var(new juce::DynamicObject()); auto* go = granular.getDynamicObject();
            go->setProperty("on", g.on); go->setProperty("position", static_cast<double>(g.position));
            go->setProperty("grainMs", static_cast<double>(g.grainMs)); go->setProperty("density", static_cast<double>(g.density));
            go->setProperty("spray", static_cast<double>(g.spray));
            channel->setProperty("granular", granular);
        }
        // Drum settings (format 57), written only when they differ from the default.
        if (const auto& d = project.channels[i].drum; !d.isDefault()) channel->setProperty("drum", detail::drumToVar(d));
        // String settings (format 58), written only when they differ from the default.
        if (const auto& s = project.channels[i].strings; !s.isDefault()) channel->setProperty("strings", detail::stringsToVar(s));
        // Sample shape (format 80), written only when it differs from the default.
        if (const auto& sh = project.channels[i].shape; !sh.isDefault()) channel->setProperty("shape", detail::shapeToVar(sh));
        // Resynthesis (format 46), written only when it differs from the default.
        if (const auto& r = project.channels[i].resynthesis; !r.isDefault()) {
            auto resynthesis = juce::var(new juce::DynamicObject()); auto* ro = resynthesis.getDynamicObject();
            ro->setProperty("on", r.on); ro->setProperty("position", static_cast<double>(r.position()));
            ro->setProperty("fundamental", static_cast<double>(r.fundamental()));
            juce::Array<juce::var> partials;
            for (int k = 0; k < Resynthesis::maxPartials; ++k) partials.add(static_cast<double>(r.partial(k)));
            ro->setProperty("partials", partials);
            channel->setProperty("resynthesis", resynthesis);
        }
        // A plugin instrument (format 31), saved like a track's instrument.
        if (project.info[i].hasPlugin()) {
            PluginState plugin;
            plugin.descriptionXml = juce::String::fromUTF8(project.info[i].pluginDescription().c_str());
            plugin.stateBase64 = juce::String::fromUTF8(project.info[i].pluginState().c_str());
            plugin.instanceId = project.info[i].pluginInstance();
            channel->setProperty("plugin", pluginToVar(plugin));
        }
        channels.add(value);
    }
    object->setProperty("channels", juce::var(channels));
    juce::Array<juce::var> patterns;
    for (int p = 0; p < project.patternCount; ++p) {
        const auto& source = project.pattern(p);
        auto value = juce::var(new juce::DynamicObject());
        auto* pattern = value.getDynamicObject();
        if (identities) pattern->setProperty("clip", detail::text(library::toHex(savedClipId(project, p))));
        pattern->setProperty("name", detail::text(project.patternNames[static_cast<std::size_t>(p)]));
        pattern->setProperty("length", source.length);
        // Only steps that are on, or that keep non-default values drawn earlier,
        // are written: [channel, step, on, velocity, pan, pitch, probability, gate, nudge, ratchet],
        // with a trigger condition after them when there is one (PROD-04, format 53).
        juce::Array<juce::var> steps;
        for (int c = 0; c < project.channelCount; ++c)
            for (int s = 0; s < maxSteps; ++s) {
                const auto& step = source.steps[static_cast<std::size_t>(c)][static_cast<std::size_t>(s)];
                if (step == Step{}) continue;
                juce::Array<juce::var> cell;
                cell.add(c); cell.add(s); cell.add(step.on ? 1 : 0); cell.add(static_cast<int>(step.velocity));
                cell.add(static_cast<int>(step.pan)); cell.add(static_cast<int>(step.pitch)); cell.add(static_cast<int>(step.probability));
                cell.add(static_cast<int>(step.gate)); cell.add(static_cast<int>(step.nudge)); cell.add(static_cast<int>(step.ratchet));
                if (step.condition != 0) cell.add(static_cast<int>(step.condition));
                steps.add(juce::var(cell));
            }
        pattern->setProperty("steps", juce::var(steps));
        // PROD-04 (format 51): [channel, steps] for each row with a loop length of its own.
        juce::Array<juce::var> rowLengths;
        for (int c = 0; c < project.channelCount; ++c)
            if (const int own = source.rowLengths[static_cast<std::size_t>(c)]; own != 0) {
                juce::Array<juce::var> pair; pair.add(c); pair.add(own); rowLengths.add(juce::var(pair));
            }
        if (!rowLengths.isEmpty()) pattern->setProperty("rowLengths", juce::var(rowLengths));
        // PROD-04 (format 52): [channel, rate index] for each row at a rate of its own.
        juce::Array<juce::var> rowRates;
        for (int c = 0; c < project.channelCount; ++c)
            if (const int rate = source.rowRates[static_cast<std::size_t>(c)]; rate != 0) {
                juce::Array<juce::var> pair; pair.add(c); pair.add(rate); rowRates.add(juce::var(pair));
            }
        if (!rowRates.isEmpty()) pattern->setProperty("rowRates", juce::var(rowRates));
        juce::Array<juce::var> noteRows;
        for (int c = 0; c < project.channelCount; ++c) {
            const auto& sequence = source.notes[static_cast<std::size_t>(c)];
            if (!sequence) continue;
            auto rowValue = juce::var(new juce::DynamicObject());
            rowValue.getDynamicObject()->setProperty("channel", c);
            juce::Array<juce::var> events;
            for (std::size_t n = 0; n < sequence->notes.size(); ++n) {
                const auto& note = sequence->notes[n];
                juce::Array<juce::var> event;
                event.add(static_cast<juce::int64>(note.id)); event.add(note.pitch);
                event.add(PianoRollPattern::toTicks(note.startStep)); event.add(PianoRollPattern::toTicks(note.lengthSteps));
                event.add(static_cast<double>(note.velocity)); event.add(static_cast<double>(note.probability));
                if (note.performance != NotePerformance{}) {
                    event.add(note.performance.channel);
                    event.add(note.performance.velocityDeviation);
                    event.add(note.performance.portamento);
                }
                events.add(juce::var(event));
            }
            rowValue.getDynamicObject()->setProperty("notes", juce::var(events));
            noteRows.add(rowValue);
        }
        pattern->setProperty("noteRows", juce::var(noteRows));
        patterns.add(value);
    }
    object->setProperty("patterns", juce::var(patterns));
    return root;
}

// Strict: anything unexpected rejects the whole rack, so a damaged file is
// reported instead of being opened as something different.
inline bool rackFromVar(const juce::var& value, Project& out, juce::String& error, bool identities = false) {
    auto fail = [&](const char* reason) { error = reason; return false; };
    const auto* object = value.getDynamicObject();
    if (object == nullptr) return fail("The project's Channel Rack is missing or invalid.");
    Project parsed;
    std::vector<std::pair<int, std::vector<int>>> layerRows;   // resolved to lanes once every channel is read
    float swing = 0.0f;
    int selected = 0;
    if (!detail::floatIn(object->getProperty("swing"), 0.0f, 1.0f, swing)
        || !detail::integerIn(object->getProperty("selectedPattern"), 0, maxPatterns - 1, selected))
        return fail("The Channel Rack's swing or selected pattern is invalid.");
    parsed.swing = swing;
    // Optional (projects saved before it existed use the default width); present but invalid rejects the rack.
    if (object->hasProperty("nameColumnWidth")
        && !detail::integerIn(object->getProperty("nameColumnWidth"), minNameColumn, maxNameColumn, parsed.nameColumnWidth))
        return fail("The Channel Rack's name column width is invalid.");

    const auto channelsValue = object->getProperty("channels");
    const auto* channels = channelsValue.getArray();
    if (channels == nullptr || channels->size() > maxChannels) return fail("The Channel Rack has an invalid channel list.");
    for (const auto& item : *channels) {
        const auto* channel = item.getDynamicObject();
        if (channel == nullptr) return fail("A Channel Rack channel is invalid.");
        const auto name = channel->getProperty("name"), sample = channel->getProperty("sample");
        const auto mute = channel->getProperty("mute"), solo = channel->getProperty("solo");
        Channel settings;
        int output = 0, choke = 0;
        if (!name.isString() || !sample.isString() || !mute.isBool() || !solo.isBool()
            || !detail::floatIn(channel->getProperty("volume"), 0.0f, 1.0f, settings.volume)
            || !detail::floatIn(channel->getProperty("pan"), -1.0f, 1.0f, settings.pan)
            || !detail::integerIn(channel->getProperty("output"), masterOutput, maxOutputTrack, output)
            || !detail::integerIn(channel->getProperty("chokeGroup"), 0, maxChokeGroup, choke))
            return fail("A Channel Rack channel has missing or out-of-range values.");
        if (channel->hasProperty("instrumentPreset")
            && !detail::integerIn(channel->getProperty("instrumentPreset"), -1, alien::presetCount - 1, settings.instrumentPreset))
            return fail("Invalid Channel Rack instrument preset.");
        if (channel->hasProperty("userPatch")) {
            const auto loaded = user_synth::fromVar(channel->getProperty("userPatch"));
            if (!loaded || loaded->base != settings.instrumentPreset) return fail("Invalid Channel Rack user synth patch.");
            settings.customPatch.value = std::make_shared<const Patch>(loaded->patch);
        }
        if (settings.isSynth() && !sample.toString().isEmpty()) return fail("A synth channel cannot also name a sample.");
        if (channel->hasProperty("granular")) {   // format 42
            const auto* go = channel->getProperty("granular").getDynamicObject();
            auto& g = settings.granular;
            if (go == nullptr || !go->getProperty("on").isBool()
                || !detail::floatIn(go->getProperty("position"), 0.0f, 1.0f, g.position)
                || !detail::floatIn(go->getProperty("grainMs"), Granular::minGrainMs, Granular::maxGrainMs, g.grainMs)
                || !detail::floatIn(go->getProperty("density"), Granular::minDensity, Granular::maxDensity, g.density)
                || !detail::floatIn(go->getProperty("spray"), 0.0f, 1.0f, g.spray))
                return fail("A Channel Rack channel's granular settings are invalid.");
            g.on = static_cast<bool>(go->getProperty("on"));
            if (g.on && settings.isSynth()) return fail("A synth channel cannot also play granular.");
        }
        if (channel->hasProperty("drum") && !detail::drumFromVar(channel->getProperty("drum"), settings.drum))   // format 57
            return fail("A Channel Rack channel's drum settings are invalid.");
        if (channel->hasProperty("strings") && !detail::stringsFromVar(channel->getProperty("strings"), settings.strings))   // format 58
            return fail("A Channel Rack channel's string settings are invalid.");
        if (channel->hasProperty("shape") && !detail::shapeFromVar(channel->getProperty("shape"), settings.shape))   // format 80
            return fail("A Channel Rack channel's sample shape is invalid.");
        if (channel->hasProperty("resynthesis")) {   // format 46
            const auto* ro = channel->getProperty("resynthesis").getDynamicObject();
            auto& r = settings.resynthesis;
            Resynthesis::Measurement m;
            const auto* partials = ro != nullptr ? ro->getProperty("partials").getArray() : nullptr;
            const auto fundamental = ro != nullptr ? ro->getProperty("fundamental") : juce::var{};
            if (ro == nullptr || !ro->getProperty("on").isBool() || partials == nullptr || partials->size() > Resynthesis::maxPartials
                || !detail::floatIn(ro->getProperty("position"), 0.0f, 1.0f, m.position)
                || !detail::floatIn(fundamental, 0.0f, Resynthesis::maxFundamental, m.fundamental))
                return fail("A Channel Rack channel's resynthesis is invalid.");
            for (int k = 0; k < partials->size(); ++k)
                if (!detail::floatIn(partials->getReference(k), 0.0f, 1.0f, m.partials[static_cast<std::size_t>(k)]))
                    return fail("A Channel Rack channel's resynthesis is invalid.");
            r = Resynthesis::of(static_cast<bool>(ro->getProperty("on")), m);
            if (!r.valid()) return fail("A Channel Rack channel's resynthesis is invalid.");
            if (r.on && (settings.isSynth() || settings.granular.on)) return fail("A synth or granular channel cannot also play resynthesis.");
        }
        PluginState plugin;
        if (channel->hasProperty("plugin")) {
            if (!pluginFromVar(channel->getProperty("plugin"), plugin) || plugin.descriptionXml.isEmpty() || plugin.instanceId == 0
                || settings.isSynth() || !sample.toString().isEmpty() || plugin.sidechain >= 0)
                return fail("A Channel Rack plugin instrument is invalid.");
        }
        settings.mute = static_cast<bool>(mute); settings.solo = static_cast<bool>(solo);
        settings.output = static_cast<std::int16_t>(output); settings.chokeGroup = static_cast<std::uint8_t>(choke);
        const auto sampleText = sample.toString().toStdString();
        if (sampleText.size() > maxSampleBytes) return fail("A Channel Rack sample path is too long.");
        if (!parsed.addChannel(Project::clean(name.toString().toStdString()), sampleText)) return fail("The Channel Rack has too many channels.");
        parsed.channels[static_cast<std::size_t>(parsed.channelCount - 1)] = settings;
        if (channel->hasProperty("soundFontPreset")) {   // format 135
            const auto preset = channel->getProperty("soundFontPreset");
            if (!preset.isInt() || static_cast<int>(preset) < 0 || static_cast<int>(preset) > maxSoundFontPreset || sampleText.empty() || sampleText.rfind("builtin:", 0) == 0)
                return fail("A Channel Rack SoundFont preset is invalid.");
            parsed.info[static_cast<std::size_t>(parsed.channelCount - 1)].soundFontPreset = static_cast<int>(preset);
        }
        if (channel->hasProperty("sliceStart") || channel->hasProperty("sliceEnd")) {
            const auto start = channel->getProperty("sliceStart"), end = channel->getProperty("sliceEnd");
            if (!(start.isInt() || start.isInt64()) || !(end.isInt() || end.isInt64())) return fail("A Channel Rack sample slice is invalid.");
            auto& info = parsed.info[static_cast<std::size_t>(parsed.channelCount - 1)];
            info.sliceStart = static_cast<std::int64_t>(static_cast<juce::int64>(start)); info.sliceEnd = static_cast<std::int64_t>(static_cast<juce::int64>(end));
            if (!info.isFile() || info.sliceStart < 0 || info.sliceEnd <= info.sliceStart) return fail("A Channel Rack sample slice is invalid.");
        }
        if (channel->hasProperty("zones")) {
            std::vector<KeyZone> zones;
            const auto list = channel->getProperty("zones");
            bool whole = list.isArray();
            if (whole) for (const auto& item : *list.getArray()) {
                const auto* o = item.getDynamicObject();
                std::array<std::int64_t, 5> n{};
                const std::array<const char*, 5> keys{"start", "end", "low", "high", "root"};
                for (std::size_t k = 0; k < keys.size() && whole; ++k) {
                    const auto v = o != nullptr ? o->getProperty(keys[k]) : juce::var{};
                    whole = v.isInt() || v.isInt64();
                    if (whole) n[k] = static_cast<std::int64_t>(static_cast<juce::int64>(v));
                }
                if (!whole || n[2] < 0 || n[2] > 127 || n[3] < 0 || n[3] > 127 || n[4] < 0 || n[4] > 127) { whole = false; break; }
                const auto file = o->getProperty("file");
                if (!file.isVoid() && (!file.isString() || file.toString().isEmpty())) { whole = false; break; }
                zones.push_back({n[0], n[1], static_cast<int>(n[2]), static_cast<int>(n[3]), static_cast<int>(n[4]), file.toString().toStdString()});
            }
            if (!whole || !parsed.setKeyZones(parsed.channelCount - 1, std::move(zones))) return fail("A Channel Rack sample's key zones are invalid.");
        }
        if (plugin.descriptionXml.isNotEmpty()
            && !parsed.setPlugin(parsed.channelCount - 1, plugin.descriptionXml.toStdString(), plugin.instanceId))
            return fail("A Channel Rack plugin instrument is invalid.");
        if (plugin.descriptionXml.isNotEmpty())
            parsed.setPluginState(plugin.instanceId, plugin.stateBase64.toStdString());
        if (channel->hasProperty("layers")) {   // format 43
            const auto* rows = channel->getProperty("layers").getArray();
            if (rows == nullptr || rows->size() > maxLayers) return fail("A Channel Rack layer is invalid.");
            std::vector<int> members;
            for (const auto& row : *rows) {
                int value = -1;
                if (!detail::integerIn(row, 0, maxChannels - 1, value)) return fail("A Channel Rack layer is invalid.");
                members.push_back(value);
            }
            layerRows.emplace_back(parsed.channelCount - 1, std::move(members));
        }
        if (identities) {
            if (!channel->getProperty("lane").isString()) return fail("Invalid rack lane identity.");
            const auto id = library::parseId<library::LaneKind>(channel->getProperty("lane").toString().toStdString());
            if (!id || id->value == std::numeric_limits<std::uint64_t>::max()) return fail("Invalid rack lane identity.");
            parsed.lanes[static_cast<std::size_t>(parsed.channelCount - 1)] = id->value;
            parsed.nextLane = std::max(parsed.nextLane, id->value + 1);
        }
    }

    for (const auto& [row, members] : layerRows)
        if (!parsed.setLayers(row, members) && !members.empty()) return fail("A Channel Rack layer names a channel that is not there.");
    const auto patternsValue = object->getProperty("patterns");
    const auto* patterns = patternsValue.getArray();
    if (patterns == nullptr || patterns->isEmpty() || patterns->size() > maxPatterns) return fail("The Channel Rack has an invalid pattern list.");
    parsed.patternCount = patterns->size();
    if (selected >= parsed.patternCount) return fail("The Channel Rack's selected pattern does not exist.");
    parsed.selectedPattern = selected;
    for (int p = 0; p < patterns->size(); ++p) {
        const auto* pattern = (*patterns)[p].getDynamicObject();
        if (pattern == nullptr) return fail("A Channel Rack pattern is invalid.");
        const auto name = pattern->getProperty("name");
        if (identities) {
            if (!pattern->getProperty("clip").isString()) return fail("Invalid rack clip identity.");
            const auto id = library::parseId<library::ClipKind>(pattern->getProperty("clip").toString().toStdString());
            if (!id) return fail("Invalid rack clip identity.");
            parsed.clips[static_cast<std::size_t>(p)] = id->value;
        }
        int length = 0;
        const auto stepsValue = pattern->getProperty("steps");
        const auto* steps = stepsValue.getArray();
        if (!name.isString() || !detail::integerIn(pattern->getProperty("length"), 16, maxSteps, length) || !validLength(length) || steps == nullptr
            || steps->size() > maxChannels * maxSteps)
            return fail("A Channel Rack pattern has missing or invalid values.");
        auto built = std::make_shared<Pattern>();
        built->length = length;
        for (const auto& item : *steps) {
            const auto* cell = item.getArray();
            int c = 0, s = 0, on = 0, velocity = 0, pan = 0, pitch = 0, probability = 0;
            int gate = fullGate, nudge = 0, ratchet = 1, condition = 0;
            // Seven values before version 12 (gate, nudge and ratchet take their defaults), ten from then on, and
            // eleven for a step with a trigger condition (format 53).
            if (cell == nullptr || (cell->size() != 7 && cell->size() != 10 && cell->size() != 11)
                || !detail::integerIn((*cell)[0], 0, parsed.channelCount - 1, c) || !detail::integerIn((*cell)[1], 0, maxSteps - 1, s)
                || !detail::integerIn((*cell)[2], 0, 1, on) || !detail::integerIn((*cell)[3], 1, 127, velocity)
                || !detail::integerIn((*cell)[4], -63, 63, pan) || !detail::integerIn((*cell)[5], -24, 24, pitch)
                || !detail::integerIn((*cell)[6], 0, 100, probability)
                || (cell->size() >= 10 && (!detail::integerIn((*cell)[7], 1, fullGate, gate) || !detail::integerIn((*cell)[8], 0, maxNudge, nudge)
                                           || !detail::integerIn((*cell)[9], 1, maxRatchet, ratchet)))
                || (cell->size() == 11 && !detail::integerIn((*cell)[10], 1, conditionCount - 1, condition)))
                return fail("A Channel Rack step is outside the supported range.");
            auto& step = built->steps[static_cast<std::size_t>(c)][static_cast<std::size_t>(s)];
            step.on = on != 0; step.velocity = static_cast<std::uint8_t>(velocity); step.pan = static_cast<std::int8_t>(pan);
            step.pitch = static_cast<std::int8_t>(pitch); step.probability = static_cast<std::uint8_t>(probability);
            step.gate = static_cast<std::uint8_t>(gate); step.nudge = static_cast<std::uint8_t>(nudge); step.ratchet = static_cast<std::uint8_t>(ratchet);
            step.condition = static_cast<std::uint8_t>(condition);
        }
        // Optional for older projects; present but malformed is never silently ignored.
        if (pattern->hasProperty("noteRows")) {
            const auto rowsValue = pattern->getProperty("noteRows");
            const auto* rows = rowsValue.getArray();
            if (!rows || rows->size() > parsed.channelCount) return fail("Invalid rack note rows.");
            for (const auto& rowValue : *rows) {
                const auto* row = rowValue.getDynamicObject();
                int c = 0;
                if (!row || !detail::integerIn(row->getProperty("channel"), 0, parsed.channelCount - 1, c)
                    || built->notes[static_cast<std::size_t>(c)]) return fail("Invalid or duplicate rack note channel.");
                const auto eventsValue = row->getProperty("notes");
                const auto* events = eventsValue.getArray();
                if (!events || events->size() > static_cast<int>(PianoRollPattern::maxNotes)) return fail("Invalid rack note list.");
                auto sequence = std::make_shared<PianoRollPattern>(); sequence->loopSteps = length;
                for (const auto& eventValue : *events) {
                    const auto* event = eventValue.getArray();
                    int pitch = 0, start = 0, duration = 0; float velocity = 0, probability = 0;
                    if (!event || (event->size() != 6 && event->size() != 9) || !((*event)[0].isInt() || (*event)[0].isInt64())
                        || static_cast<juce::int64>((*event)[0]) <= 0 || static_cast<juce::int64>((*event)[0]) > 0xffffffffLL
                        || !detail::integerIn((*event)[1], 0, 127, pitch)
                        || !detail::integerIn((*event)[2], 0, length * PianoRollPattern::ticksPerStep - 1, start)
                        || !detail::integerIn((*event)[3], 1, length * PianoRollPattern::ticksPerStep - start, duration)
                        || !detail::floatIn((*event)[4], 0, 1, velocity) || velocity <= 0
                        || !detail::floatIn((*event)[5], 0, 1, probability)) return fail("Invalid rack note event.");
                    if (!sequence->add(pitch, PianoRollPattern::fromTicks(start), PianoRollPattern::fromTicks(duration), velocity, probability))
                        return fail("Cannot load rack note event.");
                    auto& note = sequence->notes[sequence->notes.size() - 1];
                    note.id = static_cast<std::uint32_t>(static_cast<juce::int64>((*event)[0]));
                    note.velocity = velocity; note.probability = probability;
                    if (event->size() == 9) {
                        if (!detail::integerIn((*event)[6], 0, 16, note.performance.channel)
                            || !detail::integerIn((*event)[7], 0, 127, note.performance.velocityDeviation)
                            || !(*event)[8].isBool()) return fail("Invalid rack note performance settings.");
                        note.performance.portamento = static_cast<bool>((*event)[8]);
                    }
                }
                if (!sequence->valid()) return fail("Duplicate or invalid rack note IDs.");
                built->notes[static_cast<std::size_t>(c)] = std::move(sequence);
                built->noteRevisions[static_cast<std::size_t>(c)] = nextNoteRevision();
            }
        }
        if (pattern->hasProperty("rowLengths")) {   // PROD-04 (format 51)
            const auto lengthsValue = pattern->getProperty("rowLengths");
            const auto* lengths = lengthsValue.getArray();
            if (!lengths || lengths->size() > parsed.channelCount) return fail("Invalid rack row lengths.");
            for (const auto& item : *lengths) {
                const auto* pair = item.getArray();
                int c = 0, own = 0;
                if (!pair || pair->size() != 2 || !detail::integerIn((*pair)[0], 0, parsed.channelCount - 1, c)
                    || !detail::integerIn((*pair)[1], 1, length - 1, own) || built->rowLengths[static_cast<std::size_t>(c)] != 0
                    || built->notes[static_cast<std::size_t>(c)])
                    return fail("Invalid or duplicate rack row length.");
                built->rowLengths[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(own);
            }
        }
        if (pattern->hasProperty("rowRates")) {   // PROD-04 (format 52)
            const auto ratesValue = pattern->getProperty("rowRates");
            const auto* rates = ratesValue.getArray();
            if (!rates || rates->size() > parsed.channelCount) return fail("Invalid rack row rates.");
            for (const auto& item : *rates) {
                const auto* pair = item.getArray();
                int c = 0, rate = 0;
                if (!pair || pair->size() != 2 || !detail::integerIn((*pair)[0], 0, parsed.channelCount - 1, c)
                    || !detail::integerIn((*pair)[1], 1, rowRateCount - 1, rate) || built->rowRates[static_cast<std::size_t>(c)] != 0
                    || built->notes[static_cast<std::size_t>(c)])
                    return fail("Invalid or duplicate rack row rate.");
                built->rowRates[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(rate);
            }
        }
        parsed.patterns[static_cast<std::size_t>(p)] = std::move(built);
        std::string patternName = Project::clean(name.toString().toStdString());
        if (patternName.empty()) patternName = "Pattern " + std::to_string(p + 1);
        parsed.patternNames[static_cast<std::size_t>(p)] = std::move(patternName);
    }
    if (!parsed.valid()) return fail("The Channel Rack contains invalid data.");
    out = std::move(parsed);
    error.clear();
    return true;
}

} // namespace alien::rack
