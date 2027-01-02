#include "CommandEngine.h"
#include "presets/FactoryPresetCommand.h"

namespace alien::command {

namespace {
// PARITY-19: a new port or channel keeps the output's clock, timecode, program change and offset. Turning the output
// off drops them, as the project only saves them with a port.
MidiOutputTarget retargetedMidiOutput(MidiOutputTarget current, const SetTrackMidiOutput& c) {
    if (c.device.isEmpty()) return {{}, {}, c.channel};
    current.deviceIdentifier = c.device; current.deviceName = c.deviceName; current.channel = c.channel;
    return current;
}
// SetTrackDrum and SetTrackStrings as the settings they give a track.
template <typename C> DrumSettings drumOf(const C& c) {
    return {static_cast<float>(c.tune), static_cast<float>(c.decay), static_cast<float>(c.punch), static_cast<float>(c.noise), static_cast<float>(c.tone)};
}
template <typename C> StringSettings stringsOf(const C& c) {
    return {static_cast<float>(c.position), static_cast<float>(c.brightness), static_cast<float>(c.ring),
            static_cast<float>(c.stiffness), static_cast<float>(c.pressure), static_cast<float>(c.speed)};
}
// Why drum or string settings are out of range, or empty when they are in range.
juce::String drumRangeRefusal(const DrumSettings& dr) {
    using D = DrumSettings;
    if (!std::isfinite(dr.tune) || std::abs(dr.tune) > D::maxTune) return "A drum's tune moves it up to 24 semitones either way.";
    if (!std::isfinite(dr.decay) || dr.decay < D::minDecay || dr.decay > D::maxDecay) return "A drum's decay is 0.25 to 4 times the preset's.";
    if (!std::isfinite(dr.punch) || dr.punch < 0 || dr.punch > D::maxPunch) return "A drum's punch is 0 to 2 times the preset's.";
    if (!std::isfinite(dr.noise) || dr.noise < 0 || dr.noise > D::maxNoise) return "A drum's noise is 0 to 2 times the preset's.";
    if (!std::isfinite(dr.tone) || std::abs(dr.tone) > D::maxTone) return "A drum's tone moves its noise up to 2 octaves either way.";
    return {};
}
juce::String stringRangeRefusal(const StringSettings& s) {
    using S = StringSettings;
    const auto in = [](float x, float low, float high) { return std::isfinite(x) && x >= low && x <= high; };
    if (!in(s.position, S::minPosition, S::maxPosition)) return "A string's position is 0.25 to 2 times the preset's.";
    if (!in(s.brightness, -S::maxBrightness, S::maxBrightness)) return "A string's brightness moves up to 0.5 either way.";
    if (!in(s.ring, S::minRing, S::maxRing)) return "A string's ring is 0.25 to 4 times the preset's.";
    if (!in(s.stiffness, 0.0f, S::maxStiffness)) return "A string's added stiffness is 0 to 0.01.";
    if (!in(s.pressure, -S::maxBow, S::maxBow) || !in(s.speed, -S::maxBow, S::maxBow)) return "A bow's pressure and speed move up to 0.5 either way.";
    return {};
}
bool presetIs(int preset, Waveform kind) {
    return preset >= 0 && preset < presetCount && presets[static_cast<std::size_t>(preset)].waveform == kind;
}
// Whether a track plays a synth preset of this kind (not the drum kit).
bool tracksPlay(const TrackSettings& s, Waveform kind) {
    return s.instrument == 0 && s.preset >= 0 && s.preset < presetCount && presets[static_cast<std::size_t>(s.preset)].waveform == kind;
}
// P0 WS-3: a MapController's target as the table keeps it (a track by its identity). Only for a command refusal accepts.
controller_map::Target controllerTarget(const ProjectDocument& d, const MapController& c) {
    using controller_map::Kind;
    controller_map::Target t{c.target, 0, -1};
    if (controller_map::needsTrack(c.target)) t.track = d.trackId(TrackRole::session, c.track).value;
    if (controller_map::takesSlot(c.target)) t.slot = c.slot;
    if (c.target == Kind::pluginParameter) { t.instance = c.instance; t.parameterId = c.parameterId; }
    if (c.target == Kind::synth) t.parameterId = c.parameterId;
    return t;
}
juce::String controlName(int channel, int controller, controller_map::Source source = controller_map::Source::cc) {
    return "channel " + juce::String(channel + 1) + (source == controller_map::Source::note ? " note " : " CC ") + juce::String(controller);
}
juce::String controllerRefusal(const ProjectDocument& d, const MapController& c) {
    using controller_map::Kind;
    if (!controller_map::validControl(c.channel, c.controller)) return "A MIDI control is a channel from 0 to 15 and a CC from 0 to 127.";
    if (!controller_map::validKind(c.target)) return "A MIDI control's target is scene, stopAll, play, stop, volume, pan, mute, solo, send, macro, parameter, clip, crossfader or synth.";
    if (c.source != controller_map::Source::cc && c.source != controller_map::Source::note) return "A MIDI control source must be a CC or a note.";
    if (c.source == controller_map::Source::note && controller_map::continuous(c.target)) return "A note can only press: choose a clip, scene, Stop all, Play, Stop, mute or solo.";
    if (c.target == Kind::pluginParameter) {
        if (c.track != -1 || c.slot != -1) return "A plugin parameter target takes an instance and parameter ID, not a track or slot.";
        if (!controller_map::validParameter(c.instance, c.parameterId)) return "A plugin parameter target needs a plugin instance and a parameter ID.";
    } else if (c.target == Kind::synth) {
        if (c.instance != 0 || !user_synth::controlFor(c.parameterId)) return "A synth target takes a track and the patch key of a synth setting as its parameter ID.";
    } else if (c.instance != 0 || !c.parameterId.empty()) return "Only a plugin parameter target takes an instance and parameter ID.";
    if (controller_map::needsTrack(c.target)) {
        if (c.track < 0 || c.track >= d.trackCount()) return "There is no track " + juce::String(c.track) + ".";
        if (c.target == Kind::send) {
            if (c.slot < 0 || c.slot >= maxReturns || !d.returns[static_cast<std::size_t>(c.slot)].used) return "A send target needs a return that exists.";
        } else if (c.target == Kind::macro) {
            if (c.slot < 0 || c.slot >= controller_map::macroCount) return "A macro target's slot is the macro, 0 to " + juce::String(controller_map::macroCount - 1) + ".";
        } else if (c.target == Kind::clip) {
            if (c.slot < 0 || c.slot >= d.sceneCount()) return "There is no scene " + juce::String(c.slot) + ".";
        } else if (c.slot != -1) return "Only a scene, clip, send or macro target takes a slot.";
    } else {
        if (c.track != -1) return "Only a track's volume, pan, mute, solo, send, macro, clip or synth setting takes a track.";
        if (c.target == Kind::scene) { if (c.slot < 0 || c.slot >= d.sceneCount()) return "There is no scene " + juce::String(c.slot) + "."; }
        else if (c.slot != -1) return "Only a scene, clip, send or macro target takes a slot.";
    }
    const auto target = controllerTarget(d, c);
    if (target.kind != Kind::scene && controller_map::needsTrack(target.kind) && target.track == 0) return "The project cannot resolve that track's identity.";
    auto table = d.controllerMappings;
    const controller_map::Mapping mapping{c.channel, c.controller, target, c.source, c.options};
    if (!controller_map::validOptions(mapping)) return "Set a range from 0 to 100% on a continuous CC target. Pickup needs an absolute mode, and 14-bit controls need a primary CC from 0 to 31.";
    for (const auto& existing : table) {
        if (existing.target != target && existing.code() != mapping.code() && controller_map::overlaps(existing, mapping))
            return "The paired CC is already assigned to another target.";
    }
    controller_map::bind(table, mapping);
    if (table.size() > controller_map::maxMappings) return "A project maps at most " + juce::String(static_cast<int>(controller_map::maxMappings)) + " MIDI controls.";
    return {};
}
std::vector<controller_map::Mapping> mappingsAfter(const ProjectDocument& d, const Command& command) {
    auto table = d.controllerMappings;
    if (const auto* c = std::get_if<MapController>(&command)) controller_map::bind(table, {c->channel, c->controller, controllerTarget(d, *c), c->source, c->options});
    if (const auto* c = std::get_if<ClearControllerMapping>(&command))
        std::erase_if(table, [&](const controller_map::Mapping& m) { return m.channel == c->channel && m.controller == c->controller && m.source == c->source; });
    return table;
}
}

juce::String describe(const ProjectDocument& d, const Command& command) {
    auto returnName = [&](int r) { return "\"" + d.returns[static_cast<std::size_t>(r)].name + "\""; };
    auto busName = [&](int b) { return "\"" + d.buses[static_cast<std::size_t>(b)].name + "\""; };
    if (const auto edit = clipNotesEdit(command)) {
        const int count = edit->notes != nullptr ? static_cast<int>(edit->notes->notes.size()) : 0;
        const auto notes = " (" + juce::String(count) + (count == 1 ? " note)" : " notes)");
        if (edit->kind == clip_notes::Kind::placement) return "Set the notes of placement clip " + juce::String(static_cast<juce::int64>(edit->placement)) + notes;
        return "Set the notes of the clip on track " + juce::String(edit->track + 1) + ", scene " + juce::String(edit->scene + 1) + notes;
    }
    if (const auto edit = rackChannelEdit(command)) {
        using Kind = rack_channel::Kind;
        if (edit->kind == Kind::add) return edit->text.isEmpty() ? juce::String("Add an empty sampler channel") : "Add a channel playing \"" + edit->text + "\"";
        if (edit->kind == Kind::addSynth) return "Add a synth channel playing " + juce::String(alien::presetNames[static_cast<std::size_t>(edit->value)]);
        const auto channel = "rack channel " + juce::String(edit->channel + 1) + " \"" + juce::String::fromUTF8(d.channelRack.info[static_cast<std::size_t>(edit->channel)].name.c_str()) + "\"";
        switch (edit->kind) {
        case Kind::remove: return "Delete " + channel;
        case Kind::move: return "Move " + channel + " to position " + juce::String(edit->value + 1);
        case Kind::duplicate: return "Duplicate " + channel;
        case Kind::rename: return "Rename " + channel + " to \"" + edit->text + "\"";
        case Kind::volume: return "Set the volume of " + channel + " to " + juce::String(edit->level, 2);
        case Kind::pan: return "Set the pan of " + channel + " to " + juce::String(edit->level, 2);
        case Kind::mute: return juce::String(edit->on ? "Mute " : "Unmute ") + channel;
        case Kind::solo: return juce::String(edit->on ? "Solo " : "Unsolo ") + channel;
        case Kind::output: return "Route " + channel + (edit->value < 0 ? juce::String(" to the master") : " to " + detail::trackTitle(d, edit->value));
        case Kind::choke: return "Put " + channel + (edit->value == 0 ? juce::String(" in no choke group") : " in choke group " + juce::String(edit->value));
        case Kind::layers: {
            if (edit->members.empty()) return "Make " + channel + " an ordinary channel again (no layer)";
            juce::StringArray rows;
            for (const int row : edit->members) rows.add(juce::String(row + 1));
            return "Make " + channel + " a layer of channels " + rows.joinIntoString(", ");
        }
        case Kind::shape: {
            const auto& sh = edit->shape;
            if (sh.isDefault()) return "Play " + channel + "'s sample unshaped";
            return "Shape " + channel + "'s sample: start " + juce::String(juce::roundToInt(sh.start * 100.0f)) + "%" + (sh.reverse ? ", reversed" : "")
                + ", fine tune " + juce::String(sh.fineCents, 1) + " cents" + (sh.envelope ? ", with an envelope" : "")
                + (sh.filter == rack::SampleShape::filterOff ? juce::String() : juce::String(sh.filter == rack::SampleShape::filterLowPass ? ", low-pass at " : ", high-pass at ") + juce::String(sh.cutoff, 0) + " Hz");
        }
        case Kind::granular: {
            const auto& g = edit->granular;
            if (!g.on) return "Play " + channel + "'s sample normally (granular off)";
            return "Play " + channel + " as grains of " + juce::String(g.grainMs, 0) + " ms, " + juce::String(g.density, 0) + " a second, from "
                + juce::String(juce::roundToInt(g.position * 100.0f)) + "% of the sample with " + juce::String(juce::roundToInt(g.spray * 100.0f)) + "% spray";
        }
        case Kind::drum: {
            const auto& dr = edit->drum;
            if (dr.isDefault()) return "Play " + channel + "'s drum as its preset sounds";
            return "Set " + channel + "'s drum to tune " + juce::String(dr.tune, 1) + " semitones, decay x" + juce::String(dr.decay, 2)
                + ", punch x" + juce::String(dr.punch, 2) + ", noise x" + juce::String(dr.noise, 2) + ", tone " + juce::String(dr.tone, 1) + " octaves";
        }
        case Kind::strings: {
            const auto& s = edit->strings;
            if (s.isDefault()) return "Play " + channel + "'s string as its preset sounds";
            return "Set " + channel + "'s string to position x" + juce::String(s.position, 2) + ", brightness " + juce::String(s.brightness, 2)
                + ", ring x" + juce::String(s.ring, 2) + ", stiffness +" + juce::String(s.stiffness, 4) + ", bow pressure "
                + juce::String(s.pressure, 2) + " and bow speed " + juce::String(s.speed, 2);
        }
        case Kind::resynthesis: {
            const auto& r = edit->resynthesis;
            if (!r.on) return "Play " + channel + "'s sample normally (resynthesis off)";
            int partials = 0;
            for (int k = 0; k < rack::Resynthesis::maxPartials; ++k) if (r.partial(k) > 0) ++partials;
            return "Play " + channel + " as resynthesis of " + juce::String(partials) + " partials of " + juce::String(r.fundamental(), 1) + " Hz, measured at "
                + juce::String(juce::roundToInt(r.position() * 100.0f)) + "% of the sample";
        }
        case Kind::sound: return "Give " + channel + " the built-in sound \"" + edit->text + "\"";
        case Kind::silence: return "Silence " + channel;
        case Kind::synth: return "Give " + channel + (edit->patch ? " a user patch based on " : " the synth preset ") + juce::String(alien::presetNames[static_cast<std::size_t>(edit->value)]);
        case Kind::plugin: return "Give " + channel + " the plugin instrument \"" + edit->text + "\"";
        case Kind::sample: return "Load \"" + edit->text + "\" into " + channel;
        case Kind::multisample: return "Load a multisample of " + juce::String(static_cast<int>(edit->files.size())) + " files into " + channel;
        case Kind::soundFontPreset: return "Play " + channel + "'s SoundFont preset " + juce::String(edit->value + 1);
        case Kind::slice: return "Slice " + channel + " into " + juce::String(static_cast<int>(edit->bounds.size()) - 1) + " channels";
        case Kind::keys:
            return edit->bounds.empty() ? "Play " + channel + "'s sample on every key"
                                        : "Put " + juce::String(static_cast<int>(edit->bounds.size()) - 1) + " slices of " + channel + " on keys from note " + juce::String(edit->value);
        case Kind::zone: {
            const auto note = [](int n) { return n >= 0 && n <= 127 ? juce::MidiMessage::getMidiNoteName(n, true, true, 4) : "note " + juce::String(n); };
            const auto frames = edit->frameStart < 0 ? juce::String()
                : edit->frameStart == 0 && edit->frameEnd == 0 ? juce::String(", playing the whole file")
                : ", playing frames " + juce::String(static_cast<juce::int64>(edit->frameStart)) + " to " + juce::String(static_cast<juce::int64>(edit->frameEnd));
            return "Put key zone " + juce::String(edit->zone + 1) + " of " + channel + " on " + note(edit->low) + " to " + note(edit->high) + ", root " + note(edit->root) + frames;
        }
        case Kind::removeZone: return "Remove key zone " + juce::String(edit->zone + 1) + " of " + channel;
        case Kind::add: case Kind::addSynth: break;
        }
    }
    if (const auto edit = linkedAutomationEdit(command)) {   // T1-07
        const auto& r = edit->lane;
        const auto name = juce::String::fromUTF8(edit->clip.name.c_str());
        if (edit->kind == automation_link::Kind::editClip) return "Edit the linked automation clip \"" + name + "\" everywhere it is stamped";   // no lane: its track is -1
        const auto where = r.isPlugin() ? "plugin " + juce::String(static_cast<juce::uint64>(r.plugin.instance)) + "'s parameter \"" + juce::String::fromUTF8(r.plugin.parameterId.c_str()) + "\""
            : juce::String(automation_edit::parameterName(r.parameter)) + " automation of " + detail::trackTitle(d, r.track);
        if (edit->kind == automation_link::Kind::stamp) return "Stamp the linked automation clip \"" + name + "\" on " + where;
        return "Unlink the automation stamps on " + where;
    }
    if (const auto edit = automationEdit(command)) {
        const auto& r = edit->lane;
        const auto lane = r.isMix()
            ? "the " + juce::String(automation_edit::parameterName(r.parameter)) + " automation of "
                + (r.mixStage == 0 ? juce::String("the master") : r.mixStage == 1 ? "return " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + r.mixIndex)) : r.mixStage == 2 ? "bus " + juce::String(r.mixIndex + 1) : "Channel Rack channel " + juce::String(r.mixIndex + 1))
            : r.isMidiFx()
            ? "the automation of MIDI effect " + juce::String(r.fxDevice) + " parameter " + juce::String(r.fxParam + 1) + " of " + detail::trackTitle(d, r.track)
            : r.isMacro()
            ? "the automation of macro " + juce::String(r.macro + 1) + " of " + detail::rackTitle(d, r.stage, r.rack)
            : r.isPlugin()
            ? "the automation of plugin " + juce::String(static_cast<juce::uint64>(r.plugin.instance)) + "'s parameter \"" + juce::String::fromUTF8(r.plugin.parameterId.c_str()) + "\""
            : "the " + juce::String(automation_edit::parameterName(r.parameter)) + " automation of " + detail::trackTitle(d, r.track);
        const auto point = [](const automation::Point& p) {
            return "tick " + juce::String(p.tick) + ", value " + juce::String(p.value, 3) + (p.curve == automation::Curve::hold ? ", held" : p.curve == automation::Curve::exponential ? ", exponential"
                   : p.curve == automation::Curve::bezier ? ", bezier " + juce::String(p.handle1, 2) + "/" + juce::String(p.handle2, 2) : "");
        };
        switch (edit->kind) {
        case automation_edit::Kind::setRead: return juce::String(edit->enabled ? "Play " : "Stop playing ") + lane;
        case automation_edit::Kind::addPoint: return "Add a point at " + point(edit->point) + " to " + lane;
        case automation_edit::Kind::movePoint: return "Move the point at tick " + juce::String(edit->from) + " of " + lane + " to " + point(edit->point);
        case automation_edit::Kind::removePoint: return "Delete the point at tick " + juce::String(edit->from) + " of " + lane;
        case automation_edit::Kind::setMode: return "Set " + lane + " to " + juce::String(automation::modeName(edit->mode));
        case automation_edit::Kind::writeRange:
            return "Record " + juce::String(static_cast<int>(automation_edit::writtenCount(*edit))) + " points from tick " + juce::String(edit->from)
                + " to " + juce::String(edit->to) + " of " + lane;
        }
    }
    if (songEdit(command)) {
        const auto markerTitle = [&](std::uint32_t id) {
            const auto* m = d.timeline.findMarker(id);
            return m != nullptr ? "the marker \"" + juce::String::fromUTF8(m->name.c_str()) + "\"" : "marker " + juce::String(static_cast<juce::int64>(id));
        };
        if (const auto* c = std::get_if<AddSongMarker>(&command)) return "Add the marker \"" + c->name.trim() + "\" at tick " + juce::String(c->tick);
        if (const auto* c = std::get_if<MoveSongMarker>(&command)) return "Move " + markerTitle(c->marker) + " to tick " + juce::String(c->tick);
        if (const auto* c = std::get_if<RenameSongMarker>(&command)) return "Rename " + markerTitle(c->marker) + " to \"" + c->name.trim() + "\"";
        if (const auto* c = std::get_if<ColourSongMarker>(&command)) return "Give " + markerTitle(c->marker) + " colour " + juce::String(c->colour);
        if (const auto* c = std::get_if<RemoveSongMarker>(&command)) return "Delete " + markerTitle(c->marker);
        if (const auto* c = std::get_if<SetSongMarkerNote>(&command)) return (c->note.isEmpty() ? "Clear the note on " : "Write a note on ") + markerTitle(c->marker);
        if (const auto* c = std::get_if<SetSongMarkerLock>(&command)) return (c->locked ? "Lock to its time " : "Unlock from its time ") + markerTitle(c->marker);
        const auto range = [](std::int64_t start, std::int64_t end) { return " from tick " + juce::String(start) + " to " + juce::String(end); };
        const auto chordName = [](int root, ChordType quality, const ChordShape& shape = {}) {
            auto name = juce::String(timeline::chordText({0, 0, 0, root, quality, shape}));
            if (shape.voicing != ChordVoicing::close) name << ", " << juce::String(timeline::chordVoicingName(shape.voicing)).toLowerCase() << " voicing";
            if (shape.inversion != 0) name << ", inversion " << shape.inversion;
            return name;
        };
        const auto sectionTitle = [&](std::uint32_t id) {
            const auto* s = d.timeline.findSection(id);
            return s != nullptr ? "the section \"" + juce::String::fromUTF8(s->name.c_str()) + "\"" : "section " + juce::String(static_cast<juce::int64>(id));
        };
        const auto chordTitle = [&](std::uint32_t id) {
            const auto* c = d.timeline.findChord(id);
            return c != nullptr ? "the " + chordName(c->root, c->quality, c->shape) + " chord at tick " + juce::String(c->start) : "chord " + juce::String(static_cast<juce::int64>(id));
        };
        if (const auto* c = std::get_if<AddSongSection>(&command)) return "Add the section \"" + c->name.trim() + "\"" + range(c->start, c->end);
        if (const auto* c = std::get_if<EditSongSection>(&command)) return "Make " + sectionTitle(c->section) + " \"" + c->name.trim() + "\", colour " + juce::String(c->colour) + "," + range(c->start, c->end);
        if (const auto* c = std::get_if<RemoveSongSection>(&command)) return "Delete " + sectionTitle(c->section);
        if (const auto* c = std::get_if<AddSongChord>(&command)) return "Add " + chordName(c->root, c->quality, c->shape) + range(c->start, c->end);
        if (const auto* c = std::get_if<EditSongChord>(&command)) return "Make " + chordTitle(c->chord) + " " + chordName(c->root, c->quality, c->shape) + range(c->start, c->end);
        if (const auto* c = std::get_if<RemoveSongChord>(&command)) return "Delete " + chordTitle(c->chord);
        if (const auto* c = std::get_if<SetSongLength>(&command)) return "Make the song " + juce::String(c->bars) + (c->bars == 1 ? " bar long" : " bars long");
        const auto& loop = std::get<SetSongLoop>(command);
        return "Loop ticks " + juce::String(loop.start) + " to " + juce::String(loop.end) + (loop.enabled ? ", with the loop on" : ", with the loop off");
    }
    if (const auto edit = songClipEdit(command)) {
        using Kind = song_clip::Kind;
        const auto count = edit->clips.size();
        const juce::String clips = count == 1 ? "Song clip " + juce::String(static_cast<juce::int64>(edit->clips[0])) : juce::String(static_cast<int>(count)) + " Song clips";
        const auto ticks = juce::String(edit->ticks);
        switch (edit->kind) {
        case Kind::move: return "Move " + clips + " by " + ticks + " ticks" + (edit->lanes != 0 ? " and " + juce::String(edit->lanes) + " lanes" : juce::String{});
        case Kind::trimStart: return "Trim the start of " + clips + " to tick " + ticks;
        case Kind::trimEnd: return "End " + clips + " at tick " + ticks;
        case Kind::stretch: return "Stretch " + clips + " to end at tick " + ticks;
        case Kind::envelope: return juce::String(edit->points.empty() ? "Remove the " : "Set the ")
            + timeline::envelopeTargetName(edit->target) + " envelope of " + clips;
        case Kind::addVersion: return "Start a new playlist of track " + juce::String(edit->row + 1);
        case Kind::playVersion: return "Play playlist " + juce::String(edit->index) + " of track " + juce::String(edit->row + 1);
        case Kind::renameVersion: return "Rename playlist " + juce::String(edit->index) + " of track " + juce::String(edit->row + 1) + " to \"" + juce::String::fromUTF8(edit->name.c_str()).trim() + "\"";
        case Kind::removeVersion: return "Delete playlist " + juce::String(edit->index) + " of track " + juce::String(edit->row + 1);
        case Kind::compPlaylist: return "Comp ticks " + ticks + " to " + juce::String(edit->end) + " from playlist " + juce::String(edit->index) + " of track " + juce::String(edit->row + 1);
        case Kind::slip: return "Slip the source under " + clips + " by " + ticks + " ticks";
        case Kind::remove: return "Delete " + clips;
        case Kind::mute: return (edit->on ? "Mute " : "Unmute ") + clips;
        case Kind::gain: return "Set the gain of " + clips + " to " + juce::String(edit->gain, 3);
        case Kind::fades: return "Fade " + clips + " in over " + ticks + " ticks and out over " + juce::String(edit->fadeOut);
        case Kind::fadeIn: return "Fade " + clips + " in over " + ticks + " ticks";
        case Kind::fadeOut: return "Fade " + clips + " out over " + ticks + " ticks";
        case Kind::fadeShape: return juce::String(edit->edge == timeline::FadeEdge::in ? "Shape the fade in of " : edit->edge == timeline::FadeEdge::out ? "Shape the fade out of " : "Shape the crossfade of ")
                                  + clips + " " + (timeline::validFadeCurve(edit->curve) ? juce::String(timeline::fadeCurveLabel(edit->curve)) : juce::String("?"));
        case Kind::clearFades: return "Remove the fades of " + clips;
        case Kind::crossfade: return "Crossfade Song clip " + juce::String(static_cast<juce::int64>(edit->clips[0])) + " into Song clip "
                                  + juce::String(static_cast<juce::int64>(edit->clips[1])) + " over " + ticks + " ticks";
        case Kind::group: return "Group " + clips;
        case Kind::ungroup: return "Ungroup " + clips;
        case Kind::loopSource: return (edit->on ? "Loop the source of " : "Stop looping the source of ") + clips;
        case Kind::reverse: return (edit->on ? "Reverse " : "Play forward ") + clips;
        case Kind::split: return "Split " + clips + " at tick " + ticks;
        case Kind::duplicate: return "Duplicate " + clips;
        case Kind::copy: return "Copy " + clips + " " + ticks + " ticks later" + (edit->lanes != 0 ? " and " + juce::String(edit->lanes) + " lanes down" : juce::String{});
        case Kind::comp: return "Comp ticks " + ticks + " to " + juce::String(edit->end) + " from take " + juce::String(static_cast<juce::int64>(edit->take));
        case Kind::forget: return "Forget take " + juce::String(static_cast<juce::int64>(edit->take));
        case Kind::pitch: return "Set audio pitch of " + clips + " to " + juce::String(edit->semitones)
            + " semitones and " + juce::String(edit->cents) + " cents";
        case Kind::setWarp: return edit->warp.empty() ? "Turn off warp for " + clips : "Warp " + clips + " with " + juce::String(static_cast<int>(edit->warp.size())) + " markers";
        case Kind::addWarp: return "Add a warp marker to " + clips + " at content tick " + ticks;
        case Kind::moveWarp: return "Move warp marker " + juce::String(edit->index) + " of " + clips + " to content tick " + ticks;
        case Kind::removeWarp: return "Remove warp marker " + juce::String(edit->index) + " of " + clips;
        case Kind::place: {
            const auto where = song_clip::placement(d, edit->row, edit->source);
            const auto what = timeline::isPatternRow(where.row)
                ? "rack pattern " + juce::String(where.source + 1) + " on rack lane " + juce::String(where.row - timeline::rackRowBase + 1)
                : "scene " + juce::String(edit->source + 1) + " of track " + juce::String(edit->row + 1);
            return "Place " + what + " in the song at tick " + ticks + (edit->length > 0 ? " for " + juce::String(edit->length) + " ticks" : juce::String{});
        }
        case Kind::moveSection: {
            const auto* section = d.timeline.findSection(edit->section);
            return "Move " + (section != nullptr ? "the section \"" + juce::String::fromUTF8(section->name.c_str()) + "\"" : "section " + juce::String(static_cast<juce::int64>(edit->section)))
                 + " and the clips and chords inside it to tick " + ticks;
        }
        case Kind::swapSections: {
            const auto name = [&](std::uint32_t id) {
                const auto* section = d.timeline.findSection(id);
                return section != nullptr ? "the section \"" + juce::String::fromUTF8(section->name.c_str()) + "\"" : "section " + juce::String(static_cast<juce::int64>(id));
            };
            return "Swap " + name(edit->section) + " and " + name(edit->other) + ", with their clips, chords and what lies between them";
        }
        case Kind::copySection: {
            const auto* section = d.timeline.findSection(edit->section);
            return "Copy " + (section != nullptr ? "the section \"" + juce::String::fromUTF8(section->name.c_str()) + "\"" : "section " + juce::String(static_cast<juce::int64>(edit->section)))
                 + " and the clips and chords inside it to tick " + ticks;
        }
        case Kind::paste: {
            const int pasted = edit->pasted != nullptr ? static_cast<int>(edit->pasted->clips.regions.size()) : 0;
            return "Paste " + juce::String(pasted) + (pasted == 1 ? " copied Song clip" : " copied Song clips") + " at tick " + ticks
                 + (edit->lanes != 0 ? ", rack patterns " + juce::String(edit->lanes) + (std::abs(edit->lanes) == 1 ? " lane down" : " lanes down") : juce::String{});
        }
        }
    }
    if (const auto edit = rackPatternEdit(command)) {
        using Kind = rack_pattern::Kind;
        if (edit->kind == Kind::swing) return "Set the rack's swing to " + juce::String(edit->amount, 2);
        if (edit->kind == Kind::groove) return "Import the drum groove \"" + edit->text + "\" as a new rack pattern";
        const auto pattern = "rack pattern " + juce::String(edit->pattern + 1) + " \"" + juce::String::fromUTF8(d.channelRack.patternNames[static_cast<std::size_t>(edit->pattern)].c_str()) + "\"";
        const auto channel = edit->channel >= 0 ? "rack channel " + juce::String(edit->channel + 1) + " \"" + juce::String::fromUTF8(d.channelRack.info[static_cast<std::size_t>(edit->channel)].name.c_str()) + "\" in " + pattern : juce::String{};
        switch (edit->kind) {
        case Kind::setStep: return juce::String(edit->on ? "Turn on" : "Turn off") + " step " + juce::String(edit->step + 1) + " of " + channel;
        case Kind::setStepValue: return "Set the " + edit->text + " of step " + juce::String(edit->step + 1) + " of " + channel + " to " + juce::String(edit->value);
        case Kind::fill: return "Fill every " + juce::String(edit->value) + " steps of " + channel;
        case Kind::rotate: return "Rotate the steps of " + channel + " by " + juce::String(edit->value);
        case Kind::reverse: return "Reverse the steps of " + channel;
        case Kind::repeat: return "Repeat the first " + juce::String(edit->value) + " steps of " + channel;
        case Kind::clearSteps: return "Clear the steps of " + channel;
        case Kind::paste: return "Paste copied steps into " + channel;
        case Kind::notes: return "Edit the notes of " + channel;
        case Kind::length: return "Set the length of " + pattern + " to " + juce::String(edit->value) + " steps";
        case Kind::rowLength: return edit->value == 0 ? "Make " + channel + " follow the pattern's length"
                                                      : "Loop " + channel + " every " + juce::String(edit->value) + " steps";
        case Kind::rowRate: return "Play " + channel + " at "
                                   + juce::String(rack::rowRateNames[static_cast<std::size_t>(std::clamp(edit->value, 0, rack::rowRateCount - 1))]) + " speed";
        case Kind::clone: return "Clone " + pattern;
        case Kind::split: return "Split " + pattern + " into one pattern for each channel that plays";
        case Kind::clear: return "Clear " + pattern;
        case Kind::rename: return "Rename " + pattern + " to \"" + edit->text + "\"";
        case Kind::remove: return "Delete " + pattern;
        case Kind::swing: case Kind::groove: break;
        }
    }
    if (const auto edit = tempoEdit(command)) {
        const juce::String thawing = tempo_edit::changesTempo(*edit) && tempo_edit::anyFrozen(d) && !tempo_edit::changesNothing(d, *edit) ? " (frozen tracks are unfrozen first)" : "";
        if (const auto* c = std::get_if<SetTempo>(&command)) return "Set the project tempo to " + tempo_edit::bpmText(c->bpm) + " BPM" + thawing;
        if (const auto* c = std::get_if<SetTempoChange>(&command)) return "Set the tempo from tick " + juce::String(c->tick) + " to " + juce::String(c->bpm, 2) + " BPM" + thawing;
        if (const auto* c = std::get_if<MoveTempoChange>(&command)) return "Move the tempo change at tick " + juce::String(c->tick) + " to tick " + juce::String(c->to) + thawing;
        if (const auto* c = std::get_if<RemoveTempoChange>(&command)) return "Remove the tempo change at tick " + juce::String(c->tick) + thawing;
        if (std::holds_alternative<ClearTempoChanges>(command)) return "Remove every tempo change" + thawing;
        if (const auto* c = std::get_if<SetMeterChange>(&command)) return "Set the time signature from bar " + juce::String(c->bar + 1) + " to " + juce::String(c->numerator) + "/" + juce::String(c->denominator);
        if (const auto* c = std::get_if<RemoveMeterChange>(&command)) return "Remove the time signature change at bar " + juce::String(c->bar + 1);
        return "Remove every time signature change";
    }
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) {
        const auto destination = isHardwareTrackOutput(c->bus) ? hardwareOutputName(-c->bus)
            : c->bus < 0 ? juce::String("the master") : "bus " + busName(c->bus);
        return "Send " + detail::trackTitle(d, c->track) + " to " + destination;
    }
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) return c->device.isEmpty()
        ? "Clear MIDI output from " + detail::trackTitle(d, c->track)
        : "Send MIDI from " + detail::trackTitle(d, c->track) + " to " + c->deviceName + " on channel " + juce::String(c->channel);
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) return "Change MIDI output options for " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetTrackMidiInput>(&command))
        return "Route MIDI input to " + detail::trackTitle(d, c->track) + (c->source < 0 ? " from any enabled port" : " from enabled port " + juce::String(c->source + 1))
            + (c->channel == 0 ? " on any channel" : " on channel " + juce::String(c->channel));
    if (const auto* c = std::get_if<MapController>(&command)) {
        using controller_map::Kind;
        const auto what = c->target == Kind::scene ? "launch scene " + juce::String(c->slot + 1)
                        : c->target == Kind::stopAll ? juce::String("stop all clips") : c->target == Kind::play ? juce::String("start playback")
                        : c->target == Kind::stop ? juce::String("stop playback")
                        : c->target == Kind::crossfader ? juce::String("move the Session crossfader")
                        : c->target == Kind::clip ? "launch clip " + detail::trackTitle(d, c->track) + ", scene " + juce::String(c->slot + 1)
                        : c->target == Kind::send ? "set " + detail::trackTitle(d, c->track) + "'s send to " + returnName(c->slot)
                        : c->target == Kind::macro ? "turn " + detail::trackTitle(d, c->track) + "'s macro " + juce::String(c->slot + 1)
                        : c->target == Kind::pluginParameter ? "turn plugin parameter " + juce::String::fromUTF8(c->parameterId.c_str())
                        : c->target == Kind::synth ? "turn " + detail::trackTitle(d, c->track) + "'s synth " + (user_synth::controlFor(c->parameterId)
                            ? juce::String(user_synth::controlFor(c->parameterId)->label) : juce::String::fromUTF8(c->parameterId.c_str()))
                        : "set " + detail::trackTitle(d, c->track) + "'s " + juce::String(controller_map::kindName(c->target));
        return "Map MIDI " + controlName(c->channel, c->controller, c->source) + " to " + what;
    }
    if (const auto* c = std::get_if<ClearControllerMapping>(&command)) return "Unmap MIDI " + controlName(c->channel, c->controller, c->source);
    if (const auto* c = std::get_if<SetSidechain>(&command)) {
        const auto effect = "FX " + juce::String(c->effect + 1) + " on " + detail::rackTitle(d, *c);
        return c->source < 0 ? "Remove the sidechain key from " + effect : "Key " + effect + " from " + detail::keyTitle(d, *c);
    }
    if (const auto* c = std::get_if<InsertDevice>(&command)) {
        const auto rack = detail::rackTitle(d, c->stage, c->rack);
        return "Insert " + pluginDisplayName(c->device) + (c->slot == device_edit::midiEffectSlot ? juce::String(" as the MIDI effect on ") : c->slot == device_edit::instrumentSlot ? juce::String(" as the instrument on ") : " in FX slot " + juce::String(c->slot + 1) + " on ") + rack;
    }
    if (const auto* c = std::get_if<RemoveDevice>(&command)) return "Remove " + detail::deviceTitle(d, c->stage, c->rack, c->slot);
    if (const auto* c = std::get_if<AddInstrumentLayer>(&command))
        return "Layer " + pluginDisplayName(c->device) + " on " + detail::trackTitle(d, c->track) + ", keys " + juce::String(c->low) + " to " + juce::String(c->high);
    if (const auto* c = std::get_if<RemoveInstrumentLayer>(&command)) return "Remove layer " + juce::String(c->layer + 1) + " from " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<AddLayerEffect>(&command))
        return "Add " + pluginDisplayName(c->device) + " to layer " + juce::String(c->layer + 1) + " on " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<RemoveLayerEffect>(&command))
        return "Remove FX " + juce::String(c->effect + 1) + " from layer " + juce::String(c->layer + 1) + " on " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetInstrumentLayer>(&command))
        return "Set layer " + juce::String(c->layer + 1) + " on " + detail::trackTitle(d, c->track) + " to keys " + juce::String(c->low) + " to " + juce::String(c->high)
             + " at level " + juce::String(c->gain, 2);
    if (const auto* c = std::get_if<SetParallelRack>(&command))
        return c->chains == 0 ? "Turn off parallel chains on " + detail::rackTitle(d, c->stage, c->rack)
                              : c->freqSplit ? "Split " + detail::rackTitle(d, c->stage, c->rack) + " into " + juce::String(c->chains) + " frequency bands"
                              : c->midSide ? "Split " + detail::rackTitle(d, c->stage, c->rack) + " into mid and side chains"
                              : "Split " + detail::rackTitle(d, c->stage, c->rack) + " into " + juce::String(c->chains) + " parallel chains";
    if (const auto* c = std::get_if<SetPatcher>(&command)) {
        const auto node = [](int n) { return n == -1 ? juce::String("the input") : n == -2 ? juce::String("the output") : "FX " + juce::String(n + 1); };
        const auto rack = detail::rackTitle(d, c->stage, c->rack);
        return c->op == 0 ? "Turn off the Patcher on " + rack : c->op == 1 ? "Turn on the Patcher on " + rack
             : c->op == 2 ? "Patch " + node(c->from) + " to " + node(c->to) + " on " + rack + " at level " + juce::String(c->gain, 2)
                          : "Unpatch " + node(c->from) + " from " + node(c->to) + " on " + rack;
    }
    if (const auto* c = std::get_if<SetParallelChain>(&command))
        return "Set chain " + juce::String(c->chain + 1) + " of " + detail::rackTitle(d, c->stage, c->rack) + " to level " + juce::String(c->gain, 2)
             + ", pan " + juce::String(c->pan, 2) + (c->mute ? ", muted" : "") + (c->crossover > 0.0 ? ", crossover " + juce::String(c->crossover, 0) + " Hz" : juce::String());
    if (const auto* c = std::get_if<SetPostFaderInserts>(&command))
        return c->count == 0 ? "Put every FX before the fader on " + detail::rackTitle(d, c->stage, c->rack)
                             : "Run the last " + juce::String(c->count) + " FX after the fader on " + detail::rackTitle(d, c->stage, c->rack);
    if (const auto* c = std::get_if<SetEffectChain>(&command))
        return "Move FX " + juce::String(c->slot + 1) + " of " + detail::rackTitle(d, c->stage, c->rack) + " to chain " + juce::String(c->chain + 1);
    if (const auto* c = std::get_if<MoveDevice>(&command)) return "Move " + detail::deviceTitle(d, c->stage, c->rack, c->slot) + " to FX slot " + juce::String(c->to + 1);
    if (const auto* c = std::get_if<SetDeviceLabel>(&command))
        return c->label.trim().isEmpty() ? "Clear the name of " + detail::deviceTitle(d, c->stage, c->rack, c->slot)
                                         : "Rename " + detail::deviceTitle(d, c->stage, c->rack, c->slot) + " to \"" + c->label.trim() + "\"";
    if (const auto* c = std::get_if<SetDeviceBypass>(&command)) return juce::String(c->bypassed ? "Bypass " : "Enable ") + detail::deviceTitle(d, c->stage, c->rack, c->slot);
    if (const auto edit = macroEdit(command); edit && (edit->kind == macro_edit::Kind::storeVariation || edit->kind == macro_edit::Kind::removeVariation || edit->kind == macro_edit::Kind::renameVariation)) {
        const auto rackName = detail::rackTitle(d, edit->stage, edit->rack);
        if (edit->kind == macro_edit::Kind::storeVariation && edit->variation == -1) return "Keep " + rackName + "'s macro values as the variation \"" + edit->name.trim() + "\"";
        const auto* rack = sidechain_edit::macroRackOf(d, edit->stage, edit->rack);
        if (rack == nullptr || edit->variation < 0 || static_cast<std::size_t>(edit->variation) >= rack->macroVariations.size())
            return "Invalid macro variation slot.";
        const auto& variations = rack->macroVariations;
        if (edit->kind == macro_edit::Kind::renameVariation) return "Rename " + rackName + "'s macro variation \"" + variations[static_cast<std::size_t>(edit->variation)].name + "\" to \"" + edit->name.trim() + "\"";
        return juce::String(edit->kind == macro_edit::Kind::storeVariation ? "Update " : "Forget ") + rackName + "'s macro variation \"" + variations[static_cast<std::size_t>(edit->variation)].name + "\"";
    }
    if (const auto edit = macroEdit(command)) {
        const auto& macro = sidechain_edit::macroRackOf(d, edit->stage, edit->rack)->macros[static_cast<std::size_t>(edit->macro)];
        const auto title = macroDisplayName(macro, edit->macro) + " on " + detail::rackTitle(d, edit->stage, edit->rack);
        juce::String device = "a device";
        if (const auto* rack = sidechain_edit::macroRackOf(d, edit->stage, edit->rack)) {
            if (rack->instrument.instanceId == edit->target.instance) device = pluginDisplayName(rack->instrument);
            for (const auto& layer : rack->layers) {
                if (layer.instrument.instanceId == edit->target.instance) device = pluginDisplayName(layer.instrument);
                for (const auto& fx : layer.effects) if (fx.instanceId == edit->target.instance) device = pluginDisplayName(fx);
            }
            for (const auto& fx : rack->effects) if (fx.instanceId == edit->target.instance) device = pluginDisplayName(fx);
        }
        switch (edit->kind) {
        case macro_edit::Kind::value: return "Set " + title + " to " + juce::String(edit->value, 3);
        case macro_edit::Kind::rename: return "Rename " + title + (edit->name.trim().isEmpty() ? juce::String(" back to its number") : " to \"" + edit->name.trim() + "\"");
        case macro_edit::Kind::map: return "Let " + title + " move " + device + "'s \"" + edit->target.parameterId + "\" from " + juce::String(edit->target.from, 3) + " to " + juce::String(edit->target.to, 3);
        case macro_edit::Kind::shaper: return juce::String(edit->shaper.on ? "Turn on" : "Turn off") + " the Shaper of " + title + " (" + juce::String(edit->shaper.count) + " steps, depth " + juce::String(edit->shaper.depth, 2) + ")";
        case macro_edit::Kind::formula: return juce::String(edit->formula.on ? "Remap " : "Stop remapping ") + title + (edit->formula.on ? " with \"" + juce::String(edit->formula.text) + "\"" : juce::String());
        case macro_edit::Kind::envelope: return juce::String(edit->envelope.on ? "Give " : "Take the note envelope off ") + title + (edit->envelope.on ? juce::String(" a note envelope") : juce::String());
        case macro_edit::Kind::follower: return juce::String(edit->follower.on ? "Make " : "Stop ") + title + (edit->follower.on ? (edit->followerTrack == masterFollow ? juce::String(" follow the master") : edit->followerTrack >= returnFollowBase ? " follow return " + juce::String(edit->followerTrack - returnFollowBase + 1) : " follow track " + juce::String(edit->followerTrack + 1)) : juce::String(" following a track"));
        case macro_edit::Kind::lfo: return juce::String(edit->lfo.on ? "Turn on" : "Turn off") + " the LFO of " + title + " (" + juce::String(edit->lfo.sync ? "synced, " : "") + "depth " + juce::String(edit->lfo.depth, 2) + ")";
        case macro_edit::Kind::unmap: return "Stop " + title + " moving " + device + "'s \"" + edit->target.parameterId + "\"";
        }
    }
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) return "Set volume of return " + returnName(c->returnSlot) + " to linear gain " + juce::String(c->gain, 6);
    if (const auto* c = std::get_if<SetReturnPan>(&command)) return "Set pan of return " + returnName(c->returnSlot) + " to " + juce::String(c->pan, 6);
    if (const auto* c = std::get_if<SetReturnMute>(&command)) return juce::String(c->muted ? "Mute return " : "Unmute return ") + returnName(c->returnSlot);
    if (std::holds_alternative<CreateBus>(command)) return "Add \"" + bus_edit::nextName(d) + "\" in bus slot " + juce::String(bus_edit::firstFreeSlot(d));
    if (const auto* c = std::get_if<SetBusOutput>(&command)) return "Send bus " + busName(c->bus) + " to " + (c->output < 0 || c->output >= maxBuses ? juce::String("the master") : "bus " + busName(c->output));
    if (const auto* c = std::get_if<RenameBus>(&command)) return "Rename bus " + busName(c->bus) + " to \"" + bus_edit::storedName(c->name) + "\"";
    if (const auto* c = std::get_if<DeleteBus>(&command)) return "Delete bus " + busName(c->bus) + ", sending its tracks to the master and dropping its FX";
    if (const auto* c = std::get_if<SetBusVolume>(&command)) return "Set volume of bus " + busName(c->bus) + " to linear gain " + juce::String(c->gain, 6);
    if (const auto* c = std::get_if<SetBusPan>(&command)) return "Set pan of bus " + busName(c->bus) + " to " + juce::String(c->pan, 6);
    if (const auto* c = std::get_if<SetBusMute>(&command)) return juce::String(c->muted ? "Mute bus " : "Unmute bus ") + busName(c->bus);
    if (const auto* c = std::get_if<SetVca>(&command)) return "Set VCA " + juce::String(c->vca + 1) + " to linear gain " + juce::String(c->gain, 6) + (c->muted ? ", muted" : "");
    if (const auto* c = std::get_if<SetMemberVca>(&command))
        return juce::String(c->vca < 0 ? "Take " : "Put ") + (c->bus ? "bus " + busName(c->index) : detail::trackTitle(d, c->index)) + (c->vca < 0 ? " off its VCA" : " on VCA " + juce::String(c->vca + 1));
    if (const auto* c = std::get_if<SetBusSolo>(&command)) return juce::String(c->soloed ? "Solo bus " : "Unsolo bus ") + busName(c->bus);
    if (std::holds_alternative<CreateReturn>(command)) { const int r = return_edit::firstFreeSlot(d); return "Add \"" + defaultReturnName(r) + "\" in return slot " + juce::String(r); }
    if (const auto* c = std::get_if<RenameReturn>(&command)) return "Rename return \"" + d.returns[static_cast<std::size_t>(c->returnSlot)].name + "\" to \"" + return_edit::storedName(c->name) + "\"";
    if (const auto* c = std::get_if<DeleteReturn>(&command)) return "Remove return \"" + d.returns[static_cast<std::size_t>(c->returnSlot)].name + "\" with its sends, automation and FX";
    if (const auto* c = std::get_if<SetTrackSend>(&command)) return "Set " + detail::trackTitle(d, c->track) + " send to \"" + d.returns[static_cast<std::size_t>(c->returnSlot)].name + "\" to linear level " + juce::String(c->level, 6);
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) return "Make " + detail::trackTitle(d, c->track) + " send to \"" + d.returns[static_cast<std::size_t>(c->returnSlot)].name + "\" " + (c->preFader ? "pre-fader" : "post-fader");
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) return "Set master volume to linear gain " + juce::String(c->gain,6);
    if (const auto* c = std::get_if<SetStepOn>(&command)) return juce::String(c->on ? "Turn on" : "Turn off") + " sequencer step " + juce::String(c->step + 1);
    if (const auto* c = std::get_if<SetStepPitch>(&command))
        return "Set sequencer step " + juce::String(c->step + 1) + " to " + juce::MidiMessage::getMidiNoteName(juce::jlimit(0, 127, c->pitch), true, true, 4);
    if (const auto* c = std::get_if<SetStepVelocity>(&command)) return "Set sequencer step " + juce::String(c->step + 1) + " to velocity " + juce::String(c->velocity);
    if (const auto* c = std::get_if<SetPluginPreset>(&command))
        return c->factory ? "Load the factory preset \"" + c->factory->preset + "\" on "
                                + detail::deviceTitle(d, c->factory->stage, c->factory->rack, c->factory->slot)
                          : label(command);
    if (std::holds_alternative<RecordAudioTakes>(command)) return label(command);
    if (std::holds_alternative<FreezeTrack>(command)) return label(command);
    if (std::holds_alternative<SetConvolutionResponse>(command) || std::holds_alternative<PlaceHarmonicMidi>(command)) return label(command);
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) return "Unfreeze " + detail::trackTitle(d, c->track) + ", restoring its original Song clips";
    if (const auto* c = std::get_if<FlattenTrack>(&command)) return "Flatten " + detail::trackTitle(d, c->track) + " to editable Song audio";
    if (const auto* c = std::get_if<SetTrackMidiFx>(&command))
        return c->chain.empty() ? "Remove MIDI effects from " + detail::trackTitle(d, c->track) : "Edit MIDI effects on " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetTrackNotes>(&command)) return (c->text.isEmpty() ? "Clear the notes on " : "Write notes on ") + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetTrackArticulations>(&command)) return "Edit articulations on " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) return (c->armed ? "Arm " : "Disarm ") + detail::trackTitle(d, c->track) + (c->armed ? " for recording" : "");
    if (const auto* c = std::get_if<SetTrackInput>(&command); c != nullptr && c->record >= 0)
        return "Set " + detail::trackTitle(d, c->track) + " to record " + (c->record == 1 ? "notes" : c->record == 2 ? "audio" : "what its setup says") + " on the Song";
    if (const auto* c = std::get_if<SetTrackInput>(&command))
        return "Record " + detail::trackTitle(d, c->track) + (c->stereo ? " from inputs " + juce::String(c->input + 1) + " and " + juce::String(c->input + 2) : " from input " + juce::String(c->input + 1));
    if (const auto* c = std::get_if<SetTrackMonitor>(&command))
        return "Set input monitoring of " + detail::trackTitle(d, c->track) + " to " + (c->mode == 1 ? "always on" : c->mode == 2 ? "off" : "automatic");
    if (const auto* c = std::get_if<SetTrackDrum>(&command)) {
        const auto dr = drumOf(*c);
        if (dr.isDefault()) return "Play " + detail::trackTitle(d, c->track) + "'s drum as its preset sounds";
        return "Set " + detail::trackTitle(d, c->track) + "'s drum to tune " + juce::String(dr.tune, 1) + " semitones, decay x" + juce::String(dr.decay, 2)
            + ", punch x" + juce::String(dr.punch, 2) + ", noise x" + juce::String(dr.noise, 2) + ", tone " + juce::String(dr.tone, 1) + " octaves";
    }
    if (const auto* c = std::get_if<SetTrackStrings>(&command)) {
        const auto s = stringsOf(*c);
        if (s.isDefault()) return "Play " + detail::trackTitle(d, c->track) + "'s string as its preset sounds";
        return "Set " + detail::trackTitle(d, c->track) + "'s string to position x" + juce::String(s.position, 2) + ", brightness " + juce::String(s.brightness, 2)
            + ", ring x" + juce::String(s.ring, 2) + ", stiffness +" + juce::String(s.stiffness, 4) + ", bow pressure "
            + juce::String(s.pressure, 2) + " and bow speed " + juce::String(s.speed, 2);
    }
    if (const auto* c = std::get_if<SetLiveDrum>(&command)) {
        const auto dr = drumOf(*c);
        if (dr.isDefault()) return "Play the live synth's drum as its preset sounds";
        return "Set the live synth's drum to tune " + juce::String(dr.tune, 1) + " semitones, decay x" + juce::String(dr.decay, 2)
            + ", punch x" + juce::String(dr.punch, 2) + ", noise x" + juce::String(dr.noise, 2) + ", tone " + juce::String(dr.tone, 1) + " octaves";
    }
    if (const auto* c = std::get_if<SetLiveStrings>(&command)) {
        const auto s = stringsOf(*c);
        if (s.isDefault()) return "Play the live synth's string as its preset sounds";
        return "Set the live synth's string to position x" + juce::String(s.position, 2) + ", brightness " + juce::String(s.brightness, 2)
            + ", ring x" + juce::String(s.ring, 2) + ", stiffness +" + juce::String(s.stiffness, 4) + ", bow pressure "
            + juce::String(s.pressure, 2) + " and bow speed " + juce::String(s.speed, 2);
    }
    if (const auto* c = std::get_if<SetSyncSource>(&command)) return juce::String("Follow ") + c->settings.sourceName() + " for the project clock";
    if (const auto* c = std::get_if<EditSessionPlaylist>(&command)) {
        using K = session_playlist::Kind;
        const auto title = detail::trackTitle(d, c->track);
        return c->kind == K::create ? "Add a playlist to " + title : c->kind == K::switchTo ? "Switch " + title + " to playlist " + juce::String(c->playlist + 1)
             : c->kind == K::rename ? "Rename a playlist on " + title : "Delete a playlist from " + title;
    }
    if (const auto* c = std::get_if<SetTrackGroove>(&command); c != nullptr && c->followChords)
        return *c->followChords ? "Make " + detail::trackTitle(d, c->track) + " follow the chord track" : "Stop " + detail::trackTitle(d, c->track) + " following the chord track";
    if (const auto* c = std::get_if<SetTrackGroove>(&command))
        return c->groove.on() ? "Play every MIDI clip on " + detail::trackTitle(d, c->track) + " with a groove" : "Remove the groove from " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetTrackUserPatch>(&command))
        return "Play " + detail::trackTitle(d, c->track) + (c->base >= 0 && c->base < alien::presetCount
            ? " with a custom patch based on " + juce::String(alien::presetNames[static_cast<std::size_t>(c->base)])
            : juce::String(" with a custom patch"));
    if (const auto* c = std::get_if<SetTrackSound>(&command))
        return "Play " + detail::trackTitle(d, c->track) + (c->drumKit ? juce::String(" with the drum kit")
            : c->preset >= 0 && c->preset < alien::presetCount ? " with the sound " + juce::String(alien::presetNames[static_cast<std::size_t>(c->preset)])
                                                               : " with preset " + juce::String(c->preset));
    if (const auto edit = drumPadEdit(command)) {
        if (edit->kind == drum_pad::Kind::clip) return "Slice the audio in scene " + juce::String(edit->scene + 1) + " of " + detail::trackTitle(d, edit->track) + " to its eight drum pads";
        const auto where = "pad " + juce::String(edit->pad + 1) + " of " + detail::trackTitle(d, edit->track);
        if (edit->kind == drum_pad::Kind::clear) return "Clear " + where;
        if (edit->kind == drum_pad::Kind::sound) return "Change the sound of " + where;
        if (edit->kind == drum_pad::Kind::load) return "Load " + juce::File::createFileWithoutCheckingPath(edit->path).getFileName() + " on " + where;
        if (edit->kind == drum_pad::Kind::slice) return "Slice the sample on " + where + " to " + juce::String(juce::jmax(0, static_cast<int>(edit->bounds.size()) - 1)) + " pads";
        return edit->range.whole() ? "Play the whole sample on " + where : "Play frames " + juce::String(edit->range.start) + " to " + juce::String(edit->range.end) + " on " + where;
    }
    if (const auto* c = std::get_if<SetProjectTuning>(&command))
        return c->cents.empty() ? juce::String("Use the standard 12-tone equal tuning") : "Use the tuning \"" + c->name + "\""
            + (c->mapping.isDefault() ? juce::String() : " with the keyboard mapping \"" + juce::String(c->mapping.name) + "\"");
    if (const auto* c = std::get_if<SetProjectScale>(&command)) {
        static constexpr std::array<const char*, 12> roots{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        static constexpr std::array<const char*, 10> scales{"major", "natural minor", "harmonic minor", "melodic minor", "Dorian", "Mixolydian", "major pentatonic", "minor pentatonic", "blues", "chromatic"};
        return c->root >= 0 && c->root < 12 && c->type >= 0 && c->type < 10
            ? "Set the project key to " + juce::String(roots[static_cast<std::size_t>(c->root)]) + " " + scales[static_cast<std::size_t>(c->type)]
            : juce::String("Set the project key and scale");
    }
    if (const auto* c = std::get_if<SetExportSettings>(&command)) return "Export the song as " + c->settings.describe();
    if (std::holds_alternative<SetMasteringSettings>(command)) return "Set the mastering assistant's settings";
    if (std::holds_alternative<SetScoringSettings>(command)) return "Set the timecode and video settings";
    if (std::holds_alternative<SetFileNaming>(command)) return "Set how files are named";
    if (std::holds_alternative<SetTrackFolders>(command)) return "Change track folders";
    if (const auto* c = std::get_if<SetRecordSettings>(&command))
        return juce::String("Record with the metronome ") + (c->settings.metronome ? "on" : "off") + ", a count-in of " + juce::String(c->settings.countInBars)
            + (c->settings.countInBars == 1 ? " bar, " : " bars, ") + (c->settings.replace ? "replacing notes" : "overdubbing") + (c->settings.punch ? ", punched to the loop" : "");
    if (const auto* c = std::get_if<NewSongClip>(&command)) return "Add a new, empty clip to the Song on " + detail::trackTitle(d, c->row);
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) return "Give Song clip " + juce::String(c->clip) + " its own copy of what it plays";
    if (const auto* c = std::get_if<ImportSongAudio>(&command))
        return "Import " + c->request.file.getFileName() + " to the Song on " + detail::trackTitle(d, c->request.track);
    if (const auto* c = std::get_if<SetLivePreset>(&command))
        return c->preset >= 0 && c->preset < alien::presetCount ? "Play the live synth with the sound " + juce::String(alien::presetNames[static_cast<std::size_t>(c->preset)])
                                                               : "Play the live synth with preset " + juce::String(c->preset);
    if (const auto* c = std::get_if<SetLiveUserPatch>(&command))
        return c->base >= 0 && c->base < alien::presetCount
            ? "Play the live synth with a custom patch based on " + juce::String(alien::presetNames[static_cast<std::size_t>(c->base)])
            : "Play the live synth with a custom patch";
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command))
        return c->steps == 4 ? juce::String("Launch Session clips on the next beat") : c->steps == 16 ? juce::String("Launch Session clips on the next bar")
                                                                                                    : "Launch Session clips every " + juce::String(c->steps) + " steps";
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) {
        const auto [track, scene] = session_audio_import::resolve(d, c->prepared->plan);
        return "Import " + c->prepared->plan.file.getFileName() + " into Session track " + juce::String(track + 1) + ", scene " + juce::String(scene + 1);
    }
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) return "Remove audio from Session track " + juce::String(c->track + 1) + ", scene " + juce::String(c->scene + 1);
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) {
        const auto cell = "Session track " + juce::String(c->track + 1) + ", scene " + juce::String(c->scene + 1);
        if (c->action == FollowAction::none && c->actionB == FollowAction::none) return "Play the clip at " + cell + " until something else is launched";
        const auto say = [](FollowAction a) -> juce::String {
            return a == FollowAction::stop ? "stop the track" : a == FollowAction::again ? "play it again"
                : a == FollowAction::none ? "play on" : juce::String(followActionTitle(a)).replace("scene", "clip").toLowerCase();
        };
        const juce::String bars = juce::String(c->bars) + (c->bars == 1 ? " bar" : " bars");
        if (c->chanceA >= 100 || c->actionB == c->action) return "After " + bars + " of the clip at " + cell + ", " + say(c->action);
        return "After " + bars + " of the clip at " + cell + ", " + juce::String(c->chanceA) + "% " + say(c->action) + ", otherwise " + say(c->actionB);
    }
    if (const auto* c = std::get_if<SetClipLaunch>(&command))
        return "Launch the clip at Session track " + juce::String(c->track + 1) + ", scene " + juce::String(c->scene + 1) + " on "
            + juce::String(launchQuantizationTitle(c->quantization)).toLowerCase() + " as " + launchModeName(c->mode) + (c->legato ? ", legato" : "");
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command))
        return juce::String(c->loop ? "Loop" : "Play once") + " the audio of Session track " + juce::String(c->track + 1) + ", scene " + juce::String(c->scene + 1);
    if (const auto edit = rackEdit(command)) {
        if (edit->kind == rack_command::Kind::create) return "Create empty rack pattern " + juce::String(d.channelRack.patternCount + 1);
        return "Assign rack source " + juce::String(static_cast<juce::uint64>(edit->clip)) + " to track " + juce::String(edit->track + 1) + ", scene " + juce::String(edit->scene + 1);
    }
    if (const auto edit = duplicateEdit(command)) return "Duplicate Session clip from track " + juce::String(edit->track + 1) + ", scene " + juce::String(edit->scene + 1) + " to track " + juce::String(edit->toTrack + 1) + ", scene " + juce::String(edit->toScene + 1);
    if (const auto edit = moveEdit(command)) return "Move Session clip from track " + juce::String(edit->track + 1) + ", scene " + juce::String(edit->scene + 1) + " to track " + juce::String(edit->toTrack + 1) + ", scene " + juce::String(edit->toScene + 1);
    if (const auto edit = clipboardEdit(command)) return label(command) + " at track " + juce::String(edit->track + 1) + ", scene " + juce::String(edit->scene + 1);
    if (const auto* c = std::get_if<DeleteClip>(&command)) return "Clear Session clip at track " + juce::String(c->track + 1) + ", scene " + juce::String(c->scene + 1);
    if (const auto edit = sceneEdit(command)) {
        if (edit->kind == scene_edit::Kind::create) return "Add scene " + juce::String(d.sceneCount() + 1);
        if (edit->kind == scene_edit::Kind::follow) {
            const auto scene = "scene " + juce::String(edit->scene + 1) + " (" + d.scenes[static_cast<std::size_t>(edit->scene)].name + ")";
            const auto& f = edit->follow;
            if (!f.follows()) return "Play " + scene + " until something else is launched";
            const auto say = [](FollowAction a) -> juce::String {
                return a == FollowAction::none ? juce::String("play on") : juce::String(followActionTitle(a)).toLowerCase();
            };
            const juce::String bars = juce::String(f.bars) + (f.bars == 1 ? " bar" : " bars");
            if (f.chanceA >= 100 || f.actionB == f.action) return "After " + bars + " of " + scene + ", " + say(f.action);
            return "After " + bars + " of " + scene + ", " + juce::String(f.chanceA) + "% " + say(f.action) + ", otherwise " + say(f.actionB);
        }
        if (edit->kind == scene_edit::Kind::trigger) {
            const auto scene = "scene " + juce::String(edit->scene + 1) + " (" + d.scenes[static_cast<std::size_t>(edit->scene)].name + ")";
            if (!edit->trigger.hasTempo() && !edit->trigger.hasMeter()) return "Launch " + scene + " without changing the tempo or time signature";
            juce::String what;
            if (edit->trigger.hasTempo()) what = tempo_edit::bpmText(edit->trigger.tempo) + " BPM";
            if (edit->trigger.hasMeter()) what += (what.isEmpty() ? "" : " in ") + juce::String(sceneMeterText(edit->trigger));
            return "Launch " + scene + " at " + what;
        }
        return label(command) + " " + juce::String(edit->scene + 1) + " (" + d.scenes[static_cast<std::size_t>(edit->scene)].name + ")";
    }
    if(const auto edit=midiEdit(command)) {
        const auto cell="track "+juce::String(edit->track+1)+", scene "+juce::String(edit->scene+1);
        if(edit->kind==midi_clip::Kind::create)return "Create an empty MIDI clip at "+cell;
        if(edit->kind==midi_clip::Kind::duplicate)return "Duplicate MIDI clip from track "+juce::String(edit->fromTrack+1)+", scene "+juce::String(edit->fromScene+1)+" to "+cell;
        return "Make the MIDI clip at "+cell+" independent";
    }
    if (std::holds_alternative<CreateTrack>(command)) return "Add \"" + d.nextTrackName() + "\" as track " + juce::String(d.trackCount() + 1);
    if (const auto* c = std::get_if<DeleteTrack>(&command)) return "Delete " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<MoveTrack>(&command)) return "Move " + detail::trackTitle(d, c->track) + " to position " + juce::String(c->to + 1);
    if (const auto* c = std::get_if<RenameTrack>(&command)) return "Rename " + detail::trackTitle(d, c->track) + " to \"" + detail::trackName(c->name) + "\"";
    if (const auto* c = std::get_if<SetTrackVolume>(&command)) return "Set volume of " + detail::trackTitle(d, c->track) + " to linear gain " + juce::String(c->gain, 6);
    if (const auto* c = std::get_if<SetTrackPan>(&command)) return "Set pan of " + detail::trackTitle(d, c->track) + " to " + juce::String(c->pan, 6);
    if (const auto* c = std::get_if<SetTrackMute>(&command)) return juce::String(c->muted ? "Mute " : "Unmute ") + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetTrackSolo>(&command)) return juce::String(c->soloed ? "Solo " : "Unsolo ") + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<ImportProjectTracks>(&command)) {
        const auto count = c->request ? static_cast<int>(c->request->tracks.size()) : 0;
        return "Import " + juce::String(count) + (count == 1 ? " track" : " tracks") + " from another project";
    }
    const auto& c = std::get<ColorTrack>(command);
    return "Colour " + detail::trackTitle(d, c.track) + " with colour " + juce::String(c.colour);
}

juce::String applyTo(ProjectDocument& d, const Command& command, const clipboard_clip::Clipboard* clipboard) {
    if (const auto why = refusal(d, command, clipboard); why.isNotEmpty()) return why;
    if (const auto edit = returnEdit(command)) {
        if (const auto why = return_edit::apply(d, *edit); why.isNotEmpty()) return why;
        return d.synchronizeTrackRegistry() ? juce::String{} : juce::String("The project cannot resolve its track identities.");
    }
    if (const auto edit = busEdit(command)) {
        if (const auto why = bus_edit::apply(d, *edit); why.isNotEmpty()) return why;
        return d.synchronizeTrackRegistry() ? juce::String{} : juce::String("The project cannot resolve its track identities.");
    }
    if (const auto edit = sidechainEdit(command)) return sidechain_edit::apply(d, *edit);
    if (const auto* edit = std::get_if<SetPluginPreset>(&command)) {
        if (!edit->factory) return preset_edit::apply(d, *edit);
        preset_edit::Prepared prepared;
        if (const auto why = factory_preset::prepare(d, *edit->factory, prepared); why.isNotEmpty()) return why;
        return preset_edit::apply(d, prepared);
    }
    if (const auto* edit = std::get_if<ImportProjectTracks>(&command)) return edit->request ? project_import::apply(d, *edit->request) : juce::String("Choose at least one track to import.");
    if (const auto* edit = std::get_if<RecordAudioTakes>(&command)) return edit->prepared ? recorded_take::apply(d, *edit->prepared) : juce::String("There are no prepared recorded takes.");
    if (const auto* edit = std::get_if<FreezeTrack>(&command)) return freeze_edit::install(d, *edit, ToneEngine::audioClipLevel);
    if (const auto* edit = std::get_if<PlaceHarmonicMidi>(&command)) return song_placement::applyHarmonicMidi(d, *edit);
    if (const auto* edit = std::get_if<SetConvolutionResponse>(&command)) return device_edit::applyConvolutionResponse(d, *edit);
    if (const auto edit = deviceEdit(command)) return device_edit::apply(d, *edit);
    if (const auto edit = macroEdit(command)) return macro_edit::apply(d, *edit);
    if (const auto edit = tempoEdit(command)) return tempo_edit::apply(d, *edit);
    if (const auto edit = rackChannelEdit(command)) return rack_channel::apply(d, *edit);
    if (const auto edit = rackPatternEdit(command)) return rack_pattern::apply(d, *edit);
    if (const auto edit = clipNotesEdit(command)) return clip_notes::apply(d, *edit);
    if (const auto edit = songEdit(command)) return song_edit::apply(d, *edit);
    if (const auto edit = songClipEdit(command)) return song_clip::apply(d, *edit);
    if (const auto edit = automationEdit(command)) return automation_edit::apply(d, *edit);
    if (const auto edit = linkedAutomationEdit(command)) return automation_link::apply(d, *edit);
    if (std::holds_alternative<MapController>(command) || std::holds_alternative<ClearControllerMapping>(command)) {   // P0 WS-3
        d.controllerMappings = mappingsAfter(d, command); return {};
    }
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.output = c->bus; return {}; }
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) {
        auto& target = d.tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        target = retargetedMidiOutput(target, *c);
        return {};
    }
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) {
        auto& target = d.tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        target.sendClock = c->clock; target.sendProgramChange = c->programChange; target.offsetMs = c->offsetMs; target.sendTimecode = c->timecode;
        return {};
    }
    if (const auto* c = std::get_if<SetTrackNotes>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].notes = c->text;
        return {};
    }
    if (const auto* c = std::get_if<SetTrackArticulations>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].articulations = c->list;
        return {};
    }
    if (const auto* c = std::get_if<SetTrackMidiFx>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].settings.midiFx = c->chain;
        automation_edit::pruneMidiFxLanes(d, c->track);
        return {};
    }
    if (const auto* c = std::get_if<SetTrackMidiInput>(&command)) {
        auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        settings.midiInputSource = c->source; settings.midiInputChannel = c->channel; return {};
    }
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) { d.returns[static_cast<std::size_t>(c->returnSlot)].settings.gain = static_cast<float>(c->gain); return {}; }
    if (const auto* c = std::get_if<SetReturnPan>(&command)) { d.returns[static_cast<std::size_t>(c->returnSlot)].settings.pan = static_cast<float>(c->pan); return {}; }
    if (const auto* c = std::get_if<SetReturnMute>(&command)) { d.returns[static_cast<std::size_t>(c->returnSlot)].settings.mute = c->muted; return {}; }
    if (const auto* c = std::get_if<SetBusVolume>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.gain = static_cast<float>(c->gain); return {}; }
    if (const auto* c = std::get_if<SetBusPan>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.pan = static_cast<float>(c->pan); return {}; }
    if (const auto* c = std::get_if<SetBusMute>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.mute = c->muted; return {}; }
    if (const auto* c = std::get_if<SetVca>(&command)) { d.vcas[static_cast<std::size_t>(c->vca)] = {static_cast<float>(c->gain), c->muted}; return {}; }
    if (const auto* c = std::get_if<SetMemberVca>(&command)) {
        if (c->bus) d.buses[static_cast<std::size_t>(c->index)].settings.vca = c->vca;
        else d.tracks[static_cast<std::size_t>(c->index)].settings.vca = c->vca;
        return {};
    }
    if (const auto* c = std::get_if<SetBusSolo>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.solo = c->soloed; return {}; }
    if (const auto* c = std::get_if<SetTrackSend>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.send[static_cast<std::size_t>(c->returnSlot)] = static_cast<float>(c->level); return {}; }
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.sendPre[static_cast<std::size_t>(c->returnSlot)] = c->preFader; return {}; }
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) { d.masterGain=static_cast<float>(c->gain); return {}; }
    if (const auto* c = std::get_if<SetLivePreset>(&command)) {
        d.livePreset = c->preset;
        d.liveUsesCustom = false;
        if (c->preset >= 0 && c->preset < alien::presetCount)
            d.liveCustomPatch = alien::presets[static_cast<std::size_t>(c->preset)];
        return {};
    }
    if (const auto* c = std::get_if<SetLiveUserPatch>(&command)) {
        d.livePreset = c->base;
        d.liveUsesCustom = true;
        d.liveCustomPatch = c->patch;
        return {};
    }
    if (const auto* c = std::get_if<SetStepOn>(&command)) { d.steps.on[static_cast<std::size_t>(c->step)] = c->on; return {}; }
    if (const auto* c = std::get_if<SetStepPitch>(&command)) { d.steps.pitch[static_cast<std::size_t>(c->step)] = c->pitch; return {}; }
    if (const auto* c = std::get_if<SetStepVelocity>(&command)) { d.steps.velocity[static_cast<std::size_t>(c->step)] = c->velocity; return {}; }
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.armed = c->armed; return {}; }
    if (const auto* c = std::get_if<SetTrackInput>(&command)) { auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings; settings.input = c->input; settings.stereoInput = c->stereo; if (c->record >= 0) settings.recordMode = static_cast<TrackRecordMode>(c->record); return {}; }
    if (const auto* c = std::get_if<SetTrackMonitor>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.monitor = c->mode; return {}; }
    if (const auto* c = std::get_if<SetTrackDrum>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.drum = drumOf(*c); return {}; }
    if (const auto* c = std::get_if<SetLiveDrum>(&command)) { d.liveDrum = drumOf(*c); return {}; }
    if (const auto* c = std::get_if<SetLiveStrings>(&command)) { d.liveStrings = stringsOf(*c); return {}; }
    if (const auto* c = std::get_if<SetTrackStrings>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.strings = stringsOf(*c); return {}; }
    if (const auto* c = std::get_if<SetTrackSound>(&command)) {
        auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        settings.instrument = c->drumKit ? 1 : 0;
        if (!c->drumKit) { settings.preset = c->preset; settings.usesCustomPatch = false; }
        return {};
    }
    if (const auto* c = std::get_if<SetSyncSource>(&command)) { d.sync = c->settings; return {}; }
    if (const auto* c = std::get_if<SetTrackGroove>(&command); c != nullptr && c->followChords) {
        auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        if (!*c->followChords) settings.follow.reset();
        else if (!settings.followsChords()) settings.follow = std::make_shared<const std::vector<timeline::SongChord>>(d.timeline.chords);
        return {};
    }
    if (const auto* c = std::get_if<SetTrackGroove>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].settings.assignGroove(c->groove);
        return {};
    }
    if (const auto* c = std::get_if<SetTrackUserPatch>(&command)) {
        auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        settings.instrument = 0;
        settings.preset = c->base;
        settings.usesCustomPatch = true;
        settings.customPatch = c->patch;
        return {};
    }
    if (const auto edit = drumPadEdit(command)) return drum_pad::apply(d, *edit);
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) return freeze_edit::unfreeze(d, c->track);
    if (const auto* c = std::get_if<FlattenTrack>(&command)) return freeze_edit::flatten(d, c->track);
    if (const auto* c = std::get_if<SetProjectScale>(&command)) { d.musicalScale = {true, c->root, static_cast<ScaleType>(c->type)}; return {}; }
    if (const auto* c = std::get_if<SetProjectTuning>(&command)) { d.tuning = detail::projectTuning(*c); return {}; }
    if (const auto* c = std::get_if<SetRecordSettings>(&command)) { d.recording = c->settings; return {}; }
    if (const auto* c = std::get_if<SetExportSettings>(&command)) { d.exportSettings = c->settings; return {}; }
    if (const auto* c = std::get_if<SetMasteringSettings>(&command)) { d.mastering = c->settings; return {}; }
    if (const auto* c = std::get_if<SetScoringSettings>(&command)) { d.scoring = c->settings; return {}; }
    if (const auto* c = std::get_if<SetFileNaming>(&command)) { d.fileNaming = c->naming; return {}; }
    if (const auto* c = std::get_if<SetTrackFolders>(&command)) {
        if (const auto why = trackFoldersRefusal(d, c->folders); why.isNotEmpty()) return why;
        d.trackFolders = c->folders; return {};
    }
    if (const auto* c = std::get_if<NewSongClip>(&command)) return song_placement::newClip(d, c->row, c->start);
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) return song_placement::makeUnique(d, c->clip);
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) return song_audio_import::apply(d, c->request);
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command)) { d.launchQuantizationSteps = c->steps; return {}; }
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) return session_audio_import::apply(d, *c->prepared);
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) return session_clip::removeAudio(d, c->track, c->scene) ? juce::String{} : "Clip audio could not be removed.";
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command)) return session_clip::setAudioLoop(d, c->track, c->scene, c->loop) ? juce::String{} : "The clip's looping could not be changed.";
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) return d.setClipFollow(c->track, c->scene, {c->action, c->bars, c->actionB, c->chanceA}) ? juce::String{} : "The clip's follow action could not be set.";
    if (const auto* c = std::get_if<SetClipLaunch>(&command)) return d.setClipLaunch(c->track, c->scene, {c->quantization, c->mode, c->legato}) ? juce::String{} : "The clip's launch settings could not be set.";
    if (const auto edit = rackEdit(command)) return rack_command::apply(d, *edit);
    if (const auto edit = duplicateEdit(command)) return session_clip::duplicate(d, *edit);
    if (const auto edit = moveEdit(command)) return session_clip::move(d, *edit) ? juce::String{} : "The Session clip could not be moved.";
    if (const auto edit = clipboardEdit(command)) return clipboard_clip::apply(d, *edit, clipboard);
    if (const auto* c = std::get_if<DeleteClip>(&command)) return session_clip::remove(d, c->track, c->scene) ? juce::String{} : "The Session clip could not be deleted.";
    if (const auto edit = sceneEdit(command)) return scene_edit::apply(d, *edit);
    if(const auto edit=midiEdit(command)) return midi_clip::apply(d,*edit)?juce::String{}:"The MIDI clip edit could not be applied.";
    if (const auto edit = trackStructureEdit(command)) return track_structure::apply(d,*edit);
    if (const auto edit = sessionPlaylistEdit(command)) return session_playlist::apply(d,*edit);
    if (const auto* c = std::get_if<SetTrackVolume>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].settings.gain = static_cast<float>(c->gain);
    } else if (const auto* c = std::get_if<SetTrackPan>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].settings.pan = static_cast<float>(c->pan);
    } else if (const auto* c = std::get_if<SetTrackMute>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].settings.mute = c->muted;
    } else if (const auto* c = std::get_if<SetTrackSolo>(&command)) {
        d.tracks[static_cast<std::size_t>(c->track)].settings.solo = c->soloed;
    } else return "That command has no document adapter.";
    if (!d.synchronizeTrackRegistry()) return "The project cannot resolve its track identities.";
    return {};
}

juce::String refusal(const ProjectDocument& d, const Command& command, const clipboard_clip::Clipboard* clipboard) {
    if (const auto* c = std::get_if<SetTrackNotes>(&command)) {
        if (c->track < 0 || c->track >= d.trackCount()) return "There is no track " + juce::String(c->track + 1) + ".";
        return c->text.length() <= timeline::maxNoteCharacters ? juce::String{}
            : "A note holds at most " + juce::String(timeline::maxNoteCharacters) + " characters.";
    }
    if (const auto* c = std::get_if<SetTrackArticulations>(&command)) {
        if (c->track < 0 || c->track >= d.trackCount()) return "There is no track " + juce::String(c->track + 1) + ".";
        return articulations::valid(c->list) ? juce::String{} : juce::String("An articulation list holds at most 32 names, each with a key from 0 to 127.");
    }
    if (const auto* c = std::get_if<SetTrackMidiFx>(&command)) {
        if (c->track < 0 || c->track >= d.trackCount()) return "There is no track " + juce::String(c->track + 1) + ".";
        return c->chain.valid() ? juce::String{} : juce::String("A MIDI effect chain holds at most " + juce::String(midifx::maxDevices) + " known devices with every number in its range.");
    }
    if (const auto* c = std::get_if<SetTrackMidiInput>(&command)) {
        if (c->track < 0 || c->track >= d.trackCount()) return "There is no track " + juce::String(c->track + 1) + ".";
        if (d.tracks[static_cast<std::size_t>(c->track)].settings.frozen()) return "Unfreeze the track before changing its recording setup.";
        return c->source >= -1 && c->source < static_cast<int>(MidiInputPipe::maxSources)
            && c->channel >= 0 && c->channel <= 16 ? juce::String{}
            : juce::String("MIDI input source must be any port or a valid port slot; channel must be any or 1 to 16.");
    }
    if (const auto* c = std::get_if<LoadRackSample>(&command); c != nullptr && c->clip == nullptr) return "There is no decoded audio to load.";
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) {
        if (c->clips.size() != c->paths.size() || std::any_of(c->clips.begin(), c->clips.end(), [](const auto& clip) { return clip == nullptr || !clip->valid(); }))
            return "There is no decoded audio to load for every file.";
        if (std::any_of(c->clips.begin(), c->clips.end(), [](const auto& clip) { return clip->streamed(); }))
            return "A multisample's files must be short enough to keep in memory.";
    }
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) return c->prepared ? session_audio_import::refusal(d, *c->prepared) : juce::String("There is no decoded audio to import.");
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) return session_clip::removeAudioRefusal(d, c->track, c->scene);
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command)) return session_clip::audioLoopRefusal(d, c->track, c->scene);
    if (const auto* c = std::get_if<SetClipLaunch>(&command)) {
        if (!d.isValidCell(c->track, c->scene)) return "The Session cell does not exist.";
        if (!d.library.clip(d.cellClip(c->track, c->scene))) return "Only a clip has launch settings; this cell is empty.";
        if (!ClipLaunch{c->quantization, c->mode, c->legato}.valid())
            return "A launch waits for the project setting, none, a 1/16, 1/8, 1/4 or 1/2 note, or 1 to 8 bars; the mode is trigger, gate, toggle or repeat.";
        return {};
    }
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) {
        if (!d.isValidCell(c->track, c->scene)) return "The Session cell does not exist.";
        if (!d.library.clip(d.cellClip(c->track, c->scene))) return "Only a clip has a follow action; this cell is empty.";
        if (!SceneFollow{c->action, c->bars, c->actionB, c->chanceA}.valid()) return "A follow action waits 1 to 64 bars and takes its first action 0 to 100 percent of the time.";
        return {};
    }
    if (const auto edit = rackEdit(command)) return rack_command::refusal(d, *edit);
    if (const auto edit = duplicateEdit(command)) return session_clip::duplicateRefusal(d, *edit);
    if (const auto edit = moveEdit(command)) return session_clip::moveRefusal(d, *edit);
    if (const auto edit = clipboardEdit(command)) return clipboard_clip::refusal(d, *edit, clipboard);
    if (const auto* c = std::get_if<DeleteClip>(&command)) return session_clip::deleteRefusal(d, c->track, c->scene);
    if (const auto edit = sceneEdit(command)) return scene_edit::refusal(d, *edit);
    if(const auto edit=midiEdit(command)) return midi_clip::refusal(d,*edit);
    auto track = [&](int t) -> juce::String {
        return t >= 0 && t < d.trackCount() ? juce::String{}
            : "There is no track " + juce::String(t + 1) + " (the project has " + juce::String(d.trackCount()) + ").";
    };
    if (const auto edit = trackStructureEdit(command)) return track_structure::refusal(d,*edit);
    if (const auto edit = sessionPlaylistEdit(command)) return session_playlist::refusal(d,*edit);
    if (const auto edit = returnEdit(command)) return return_edit::refusal(d, *edit);
    auto send = [&](int t, int slot) -> juce::String {
        if (const auto why = track(t); why.isNotEmpty()) return why;
        return return_edit::slotInUse(d, slot) ? juce::String{} : "Return slot " + juce::String(slot) + " is not in use.";
    };
    if (const auto* c = std::get_if<SetTrackSend>(&command)) {
        if (const auto why = send(c->track, c->returnSlot); why.isNotEmpty()) return why;
        return std::isfinite(c->level) && c->level >= 0 && c->level <= 1 ? juce::String{} : "A send level must be a finite linear level from 0 to 1.";
    }
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) return send(c->track, c->returnSlot);
    if (const auto edit = busEdit(command)) return bus_edit::refusal(d, *edit);
    if (const auto edit = sidechainEdit(command)) return sidechain_edit::refusal(d, *edit);
    if (const auto* edit = std::get_if<SetPluginPreset>(&command)) {
        if (!edit->factory) return preset_edit::refusal(d, *edit);
        preset_edit::Prepared prepared;
        return factory_preset::prepare(d, *edit->factory, prepared);
    }
    if (const auto* edit = std::get_if<ImportProjectTracks>(&command)) return edit->request ? project_import::refusal(d, *edit->request) : juce::String("Choose at least one track to import.");
    if (const auto* edit = std::get_if<RecordAudioTakes>(&command)) return edit->prepared ? juce::String{} : juce::String("There are no prepared recorded takes.");
    if (std::holds_alternative<FreezeTrack>(command)) return {}; // validated by the prepared render reducer
    if (std::holds_alternative<PlaceHarmonicMidi>(command)) return {}; // the reducer validates the entire placement
    if (const auto* edit = std::get_if<SetConvolutionResponse>(&command)) return device_edit::convolutionRefusal(d, *edit);
    if (const auto edit = deviceEdit(command)) return device_edit::refusal(d, *edit);
    if (const auto edit = macroEdit(command)) return macro_edit::refusal(d, *edit);
    if (const auto edit = tempoEdit(command)) return tempo_edit::refusal(d, *edit);
    if (const auto edit = rackChannelEdit(command)) return rack_channel::refusal(d, *edit);
    if (const auto edit = rackPatternEdit(command)) return rack_pattern::refusal(d, *edit);
    if (const auto edit = clipNotesEdit(command)) return clip_notes::refusal(d, *edit);
    if (const auto edit = songEdit(command)) return song_edit::refusal(d, *edit);
    if (const auto edit = songClipEdit(command)) return song_clip::refusal(d, *edit);
    if (const auto edit = automationEdit(command)) return automation_edit::refusal(d, *edit);
    if (const auto edit = linkedAutomationEdit(command)) return automation_link::refusal(d, *edit);
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        if (c->bus < -1)
            return isHardwareTrackOutput(c->bus) ? juce::String{} : juce::String("Invalid physical stereo output pair.");
        return c->bus == -1 || bus_edit::slotInUse(d, c->bus) ? juce::String{} : "Bus slot " + juce::String(c->bus) + " is not in use.";
    }
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        if (c->channel < 1 || c->channel > 16)
            return "MIDI output channel must be from 1 to 16.";
        if (c->device.isEmpty()) return {};
        const MidiOutputTarget target{c->device, c->deviceName, c->channel};
        return target.valid() ? juce::String{} : juce::String("MIDI output needs a device identifier/name up to 255 characters and channel 1 to 16.");
    }
    if (const auto* c = std::get_if<MapController>(&command)) return controllerRefusal(d, *c);
    if (const auto* c = std::get_if<ClearControllerMapping>(&command))
        return controller_map::validControl(c->channel, c->controller)
                   && controller_map::mappingFor(d.controllerMappings, controller_map::Mapping{c->channel, c->controller, {}, c->source}.code()) != nullptr
            ? juce::String{} : "No MIDI control is mapped at " + controlName(c->channel, c->controller, c->source) + ".";
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        return std::isfinite(c->offsetMs) && c->offsetMs >= -5000.0 && c->offsetMs <= 5000.0
            ? juce::String{} : juce::String("MIDI output offset must be between -5000 and 5000 ms.");
    }
    auto stripGain = [](double gain, const char* strip) -> juce::String {
        return std::isfinite(gain) && gain >= 0 && gain <= 2 ? juce::String{} : juce::String(strip) + " volume must be a finite linear gain from 0 to 2 (1 is unity).";
    };
    auto stripPan = [](double pan, const char* strip) -> juce::String {
        return std::isfinite(pan) && pan >= -1 && pan <= 1 ? juce::String{} : juce::String(strip) + " pan must be a finite number from -1 (left) to 1 (right).";
    };
    auto returnSlot = [&](int slot) -> juce::String { return return_edit::slotInUse(d, slot) ? juce::String{} : "Return slot " + juce::String(slot) + " is not in use."; };
    auto busSlot = [&](int slot) -> juce::String { return bus_edit::slotInUse(d, slot) ? juce::String{} : "Bus slot " + juce::String(slot) + " is not in use."; };
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) { if (const auto why = returnSlot(c->returnSlot); why.isNotEmpty()) return why; return stripGain(c->gain, "Return"); }
    if (const auto* c = std::get_if<SetReturnPan>(&command)) { if (const auto why = returnSlot(c->returnSlot); why.isNotEmpty()) return why; return stripPan(c->pan, "Return"); }
    if (const auto* c = std::get_if<SetReturnMute>(&command)) return returnSlot(c->returnSlot);
    if (const auto* c = std::get_if<SetBusVolume>(&command)) { if (const auto why = busSlot(c->bus); why.isNotEmpty()) return why; return stripGain(c->gain, "Bus"); }
    if (const auto* c = std::get_if<SetBusPan>(&command)) { if (const auto why = busSlot(c->bus); why.isNotEmpty()) return why; return stripPan(c->pan, "Bus"); }
    if (const auto* c = std::get_if<SetBusMute>(&command)) return busSlot(c->bus);
    if (const auto* c = std::get_if<SetVca>(&command))
        return c->vca >= 0 && c->vca < maxVcas && std::isfinite(c->gain) && c->gain >= 0 && c->gain <= 2 ? juce::String{}
            : "A VCA fader is number 1 to " + juce::String(maxVcas) + ", with a finite linear gain from 0 to 2 (1 is unity).";
    if (const auto* c = std::get_if<SetMemberVca>(&command)) {
        if (c->vca < -1 || c->vca >= maxVcas) return "A VCA fader is number 1 to " + juce::String(maxVcas) + ", or none.";
        return c->bus ? busSlot(c->index) : track(c->index);
    }
    if (const auto* c = std::get_if<SetBusSolo>(&command)) return busSlot(c->bus);
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) return std::isfinite(c->gain) && c->gain >= 0 && c->gain <= maxMasterGain ? juce::String{} : "Master volume must be a finite linear gain from 0 to 4 (1 is unity).";
    {
        const auto step = [](int index) { return index >= 0 && index < 16 ? juce::String{} : juce::String("Sequencer steps are numbered 0 to 15."); };
        if (const auto* c = std::get_if<SetStepOn>(&command)) return step(c->step);
        if (const auto* c = std::get_if<SetStepPitch>(&command)) {
            if (const auto why = step(c->step); why.isNotEmpty()) return why;
            return c->pitch >= 0 && c->pitch <= 127 ? juce::String{} : juce::String("A step's pitch is a MIDI note from 0 to 127.");
        }
        if (const auto* c = std::get_if<SetStepVelocity>(&command)) {
            if (const auto why = step(c->step); why.isNotEmpty()) return why;
            return c->velocity >= 1 && c->velocity <= 127 ? juce::String{} : juce::String("A step's velocity is from 1 to 127.");
        }
    }
    {
        const auto recordingTrack = [&](int index) {
            if (const auto why = track(index); why.isNotEmpty()) return why;
            return d.tracks[static_cast<std::size_t>(index)].settings.frozen() ? juce::String("Unfreeze the track before changing its recording setup.") : juce::String{};
        };
        if (const auto* c = std::get_if<SetTrackArmed>(&command)) return recordingTrack(c->track);
        if (const auto* c = std::get_if<SetTrackInput>(&command)) {
            if (const auto why = recordingTrack(c->track); why.isNotEmpty()) return why;
            if (c->record < -1 || c->record > static_cast<int>(TrackRecordMode::audio)) return "A track records 0 (automatic), 1 (notes) or 2 (audio).";
            if (isInternalInput(c->input))
                return validTrackInput(c->input, c->stereo, maxTrackInputs) ? juce::String{}
                    : juce::String(c->stereo ? "That is not an internal audio source." : "An internal audio source (Resampling, a track or a bus) is always stereo.");
            return validTrackInput(c->input, c->stereo, maxTrackInputs) ? juce::String{}
                : "Track inputs are numbered 0 to " + juce::String(maxTrackInputs - 1) + ", and a stereo input also takes the next one.";
        }
        if (const auto* c = std::get_if<SetTrackMonitor>(&command)) {
            if (const auto why = recordingTrack(c->track); why.isNotEmpty()) return why;
            return c->mode >= 0 && c->mode <= 2 ? juce::String{} : juce::String("Input monitoring is 0 (automatic), 1 (always) or 2 (off).");
        }
    }
    if (const auto* c = std::get_if<SetTrackDrum>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        const auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        if (settings.frozen()) return "Unfreeze the track before changing its sound.";
        const auto dr = drumOf(*c);
        if (const auto why = drumRangeRefusal(dr); why.isNotEmpty()) return why;
        if (!dr.isDefault() && !tracksPlay(settings, Waveform::drum)) return "Drum settings change a drum synth: this track does not play one.";
        return {};
    }
    if (const auto* c = std::get_if<SetTrackStrings>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        const auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        if (settings.frozen()) return "Unfreeze the track before changing its sound.";
        const auto s = stringsOf(*c);
        if (const auto why = stringRangeRefusal(s); why.isNotEmpty()) return why;
        if (!s.isDefault() && !tracksPlay(settings, Waveform::string)) return "String settings change a string synth: this track does not play one.";
        return {};
    }
    if (const auto* c = std::get_if<SetLiveDrum>(&command)) {
        const auto dr = drumOf(*c);
        if (const auto why = drumRangeRefusal(dr); why.isNotEmpty()) return why;
        return dr.isDefault() || presetIs(d.livePreset, Waveform::drum) ? juce::String{} : "Drum settings change a drum synth: the live synth does not play one.";
    }
    if (const auto* c = std::get_if<SetLiveStrings>(&command)) {
        const auto s = stringsOf(*c);
        if (const auto why = stringRangeRefusal(s); why.isNotEmpty()) return why;
        return s.isDefault() || presetIs(d.livePreset, Waveform::string) ? juce::String{} : "String settings change a string synth: the live synth does not play one.";
    }
    if (const auto* c = std::get_if<SetTrackSound>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        if (d.tracks[static_cast<std::size_t>(c->track)].settings.frozen()) return "Unfreeze the track before changing its sound.";
        return c->drumKit || (c->preset >= 0 && c->preset < alien::presetCount) ? juce::String{} : "Synth presets are numbered 0 to " + juce::String(alien::presetCount - 1) + ".";
    }
    if (const auto* c = std::get_if<SetSyncSource>(&command)) return c->settings.valid() ? juce::String{} : juce::String("The sync source is internal, MIDI Clock, Ableton Link, MTC or OSC.");
    if (const auto* c = std::get_if<SetTrackGroove>(&command); c != nullptr && c->followChords) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        const auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        if (settings.frozen()) return "Unfreeze the track before changing what it follows.";
        return !*c->followChords || settings.followsChords() || !d.timeline.chords.empty() ? juce::String{}
            : juce::String("Add chords to the chord track first: the part follows the changes made to them.");
    }
    if (const auto* c = std::get_if<SetTrackGroove>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        return c->groove.valid() ? juce::String{} : juce::String("A track groove needs 16 cells in range and percentages from 0 to 100.");
    }
    if (const auto* c = std::get_if<SetTrackUserPatch>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        if (d.tracks[static_cast<std::size_t>(c->track)].settings.frozen()) return "Unfreeze the track before changing its sound.";
        return user_synth::validLive(c->base, c->patch) ? juce::String{}
            : "A track user patch needs a factory base from 0 to " + juce::String(alien::presetCount - 1) + " and editable values in range.";
    }
    if (const auto* c = std::get_if<SetProjectTuning>(&command))
        return detail::projectTuning(*c).valid() ? juce::String{}
            : juce::String("A tuning lists 1 to 128 rising cents values with a name, up to eight octaves; none (and no name) is the standard tuning. ")
              + detail::projectTuning(*c).problem();
    if (const auto* c = std::get_if<SetProjectScale>(&command))
        return c->root >= 0 && c->root < 12 && c->type >= 0 && c->type < 10 ? juce::String{} : juce::String("A key is a root from 0 (C) to 11 (B) and a scale from 0 to 9.");
    if (const auto* c = std::get_if<SetTrackFolders>(&command)) return trackFoldersRefusal(d, c->folders);
    if (const auto* c = std::get_if<SetExportSettings>(&command))
        return c->settings.valid() ? juce::String{}
            : juce::String("Export settings take WAV, FLAC or AIFF at 16 or 24 bits (or a 32-bit float WAV) and 44.1, 48, 88.2 or 96 kHz.");
    if (const auto* c = std::get_if<SetMasteringSettings>(&command))
        return c->settings.valid() ? juce::String{}
            : juce::String("Mastering settings take a known target, a custom loudness from -30 to -6 LUFS, a known strength and compressor, and a reference path.");
    if (const auto* c = std::get_if<SetScoringSettings>(&command))
        return c->settings.valid() ? juce::String{}
            : juce::String("Timecode settings take a known frame rate, a start within a day, and a video start within a million seconds.");
    if (const auto* c = std::get_if<SetFileNaming>(&command))
        return c->naming.valid() ? juce::String{} : juce::String("A naming pattern holds up to 128 characters.");
    if (const auto* c = std::get_if<SetRecordSettings>(&command))
        return c->settings.valid() ? juce::String{}
            : "Recording settings take a metronome volume from 0 to 1, a count-in of 0 to " + juce::String(RecordSettings::maxCountInBars)
              + " bars and latency offsets within " + juce::String(RecordSettings::maxLatencyOffsetMs) + " ms.";
    if (const auto edit = drumPadEdit(command)) { auto candidate = d; return drum_pad::apply(candidate, *edit); }
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) { auto candidate = d; return freeze_edit::unfreeze(candidate, c->track); }
    if (const auto* c = std::get_if<FlattenTrack>(&command)) return freeze_edit::refusal(d, c->track);
    // Trial runs, which take no identities.
    if (const auto* c = std::get_if<NewSongClip>(&command)) { object_ids::PreviewScope trial; auto candidate = d; return song_placement::newClip(candidate, c->row, c->start); }
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) { object_ids::PreviewScope trial; auto candidate = d; return song_placement::makeUnique(candidate, c->clip); }
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) { object_ids::PreviewScope trial; auto candidate = d; return song_audio_import::apply(candidate, c->request); }   // a trial run takes no identities
    if (const auto* c = std::get_if<SetLivePreset>(&command))
        return c->preset >= 0 && c->preset < alien::presetCount ? juce::String{} : "Synth presets are numbered 0 to " + juce::String(alien::presetCount - 1) + ".";
    if (const auto* c = std::get_if<SetLiveUserPatch>(&command))
        return user_synth::validLive(c->base, c->patch) ? juce::String{}
            : "A live user patch needs a factory base from 0 to " + juce::String(alien::presetCount - 1)
              + " and editable values in range.";
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command))
        return c->steps == 4 || c->steps == 16 ? juce::String{} : juce::String("Session clips launch on the next beat (4 steps) or the next bar (16 steps).");
    if (const auto* c = std::get_if<SetTrackVolume>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        return std::isfinite(c->gain) && c->gain >= 0 && c->gain <= 2 ? juce::String{}
            : "Track volume must be a finite linear gain from 0 to 2 (1 is unity).";
    }
    if (const auto* c = std::get_if<SetTrackPan>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
        return std::isfinite(c->pan) && c->pan >= -1 && c->pan <= 1 ? juce::String{}
            : "Track pan must be a finite number from -1 (left) to 1 (right).";
    }
    if (const auto* c = std::get_if<SetTrackMute>(&command)) return track(c->track);
    if (const auto* c = std::get_if<SetTrackSolo>(&command)) return track(c->track);
    return "That command has no validation adapter.";
}

Preview CommandEngine::preview(const std::vector<Command>& commands, const clipboard_clip::Clipboard* supplied) const {
    const auto clipboard = supplied ? *supplied : controller.clipClipboard();
    object_ids::PreviewScope identities;
    Preview p(controller.document());
    if (commands.empty()) { p.error = "There is nothing to do."; return p; }
    for (std::size_t i = 0; i < commands.size(); ++i) {
        if (commands.size() != 1 && std::holds_alternative<FreezeTrack>(commands[i])) {
            p.error = "Freeze track runs as its own transaction.";
            p.failedCommand = static_cast<int>(i);
            p.changes.clear();
            p.after = controller.document();
            return p;
        }
        if (const auto* relink = std::get_if<RelinkAudio>(&commands[i])) {
            p.failedCommand = static_cast<int>(i);
            if (!relink->prepared || commands.size() != 1) {
                p.error = !relink->prepared ? "There is no prepared audio to relink."
                                            : "Relink audio runs as its own transaction.";
                p.changes.clear();
                p.after = controller.document();
                return p;
            }
            auto plan = controller.planRelink(*relink->prepared);
            p.error = plan.error;
            if (p.error.isNotEmpty()) return p;
            p.failedCommand = -1;
            p.ok = true;
            p.changed = !sameContent(plan.after, controller.document());
            p.after = std::move(plan.after);
            p.changes.add("Relink audio");
            return p;
        }
        if (const auto why = refusal(p.after, commands[i], &clipboard); why.isNotEmpty()) {
            p.error = why; p.failedCommand = static_cast<int>(i); p.changes.clear();
            p.after = controller.document();
            return p;
        }
        p.changes.add(describe(p.after, commands[i]));
        if (const auto why = applyTo(p.after, commands[i], &clipboard); why.isNotEmpty()) {
            p.error = why; p.failedCommand = static_cast<int>(i); p.changes.clear();
            p.after = controller.document(); return p;
        }
    }
    p.ok = true;
    p.changed = !sameContent(p.after, controller.document());
    return p;
}

Preview CommandEngine::preview(const Command& command) const { return preview(std::vector<Command>{command}); }

Result CommandEngine::execute(const Command& command, const juce::String& coalesceKey, bool continuous) {
    return batch({command}, label(command), coalesceKey, continuous);
}

Result CommandEngine::batch(const std::vector<Command>& commands, const juce::String& undoLabel,
                            const juce::String& coalesceKey, bool continuous) {
    if (controller.isBusy()) return refused("The project is busy; try again when it has finished.");
    if (const auto* relink = commands.size() == 1 ? std::get_if<RelinkAudio>(&commands.front()) : nullptr) {
        if (!relink->prepared) return refused("There is no prepared audio to relink.");
        auto plan = controller.planRelink(*relink->prepared);
        if (plan.error.isNotEmpty()) {
            controller.reportRelink(*relink->prepared, plan);
            return refused(plan.error);
        }
        const bool changed = !sameContent(plan.after, controller.document());
        if (plan.relinked > 0) {
            controller.installRelink(plan);
            if (changed) controller.commit(undoLabel.isNotEmpty() ? undoLabel : label(commands.front()));
            controller.notifyDocumentRestored();
        }
        controller.reportRelink(*relink->prepared, plan);
        return {true, {}, -1, changed};
    }
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return sceneEdit(c).has_value(); })) return refused("Stop recording before editing scenes.");
    if(!controller.canEditMidiClips() && std::any_of(commands.begin(),commands.end(),[](const auto& c){return midiEdit(c).has_value();})) return refused("Stop recording before editing MIDI clips.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<DeleteClip>(c); })) return refused("Stop recording before deleting Session clips.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return clipboardEdit(c).has_value(); })) return refused("Stop recording before pasting or making clips independent.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return moveEdit(c).has_value(); })) return refused("Stop recording before moving Session clips.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return duplicateEdit(c).has_value(); })) return refused("Stop recording before duplicating Session clips.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return rackEdit(c).has_value(); })) return refused("Stop recording before creating or assigning rack patterns.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<RemoveClipAudio>(c); })) return refused("Stop recording before removing Session clip audio.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<ImportClipAudio>(c); })) return refused("Stop recording before importing Session clip audio.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<ImportSongAudio>(c); })) return refused("Stop recording before importing a sample to the Song.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<MakeSongClipUnique>(c); })) return refused("Stop recording before making a placement unique.");
    if (!controller.projectScaleOpen() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<SetProjectScale>(c) || std::holds_alternative<SetProjectTuning>(c); })) return refused("Stop recording before changing the project key and scale.");
    if (!controller.drumSliceOpen() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<SetDrumPadSlice>(c) || std::holds_alternative<SliceDrumPad>(c); })) return refused("Stop recording before slicing a drum sample.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<SliceClipToDrumPads>(c); })) return refused("Stop recording before slicing a clip to drum pads.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<PlaceHarmonicMidi>(c); })) return refused("Stop recording before creating Song MIDI.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<RecordAudioTakes>(c); })) return refused("Stop recording before installing recorded takes.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<FreezeTrack>(c); })) return refused("Stop recording before freezing a track.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<UnfreezeTrack>(c); })) return refused("Stop recording before unfreezing a track.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return std::holds_alternative<FlattenTrack>(c); })) return refused("Stop recording before flattening a track.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return returnEdit(c).has_value(); })) return refused("Stop recording before adding, renaming or removing returns.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return busEdit(c).has_value(); })) return refused("Stop recording before adding, renaming or deleting buses.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return sidechainEdit(c).has_value(); })) return refused("Stop recording before changing a sidechain key.");
    if (!controller.canEditMidiClips() && std::any_of(commands.begin(), commands.end(), [](const auto& c) { return deviceEdit(c).has_value() || std::holds_alternative<SetConvolutionResponse>(c) || std::holds_alternative<SetPluginPreset>(c); })) return refused("Stop recording before changing plugins.");
    for (const auto& command : commands)
        if (const auto edit = tempoEdit(command))
            if (const auto why = controller.tempoEditRefusal(*edit); why.isNotEmpty()) return refused(why);
    for (const auto& command : commands)
        if (const auto edit = songEdit(command))
            if (const auto why = controller.songEditRefusal(*edit); why.isNotEmpty()) return refused(why);
    for (const auto& command : commands)
        if (const auto edit = songClipEdit(command))
            if (const auto why = controller.songClipRefusal(*edit); why.isNotEmpty()) return refused(why);
    for (const auto& command : commands)
        if (const auto edit = automationEdit(command))
            if (const auto why = controller.automationRefusal(*edit); why.isNotEmpty()) return refused(why);
    for (const auto& command : commands)
        if (const auto edit = linkedAutomationEdit(command))
            if (const auto why = controller.linkedAutomationRefusal(*edit); why.isNotEmpty()) return refused(why);
    for (const auto& command : commands)
        if (const auto edit = clipNotesEdit(command))
            if (const auto why = controller.clipNotesRefusal(*edit); why.isNotEmpty()) return refused(why);
    for (const auto& command : commands)
        if (const auto edit = rackChannelEdit(command))
            if (const auto why = controller.rackSliceRefusal(*edit); why.isNotEmpty()) return refused(why);
    const auto clipboard = controller.clipClipboard();
    Result result = preview(commands, &clipboard);
    if (!result.ok || !result.changed) return result;
    std::size_t audioBytes = 0;
    for (const auto& command : commands)
        if (const auto* c = std::get_if<ImportClipAudio>(&command)) audioBytes += c->prepared->decoded.clip->decodedBytes();
        else if (const auto* s = std::get_if<LoadRackSample>(&command)) {
            if (s->share) {
                if (const auto why = controller.sharedRackSampleRefusal(s->path, s->clip); why.isNotEmpty()) return refused(why);
            } else audioBytes += s->clip->decodedBytes();
        }
        else if (const auto* m = std::get_if<LoadRackMultisample>(&command)) {
            for (std::size_t k = 0; k < m->clips.size(); ++k) {
                if (!m->share) audioBytes += m->clips[k]->decodedBytes();
                else if (k < m->paths.size())
                    if (const auto why = controller.sharedRackSampleRefusal(m->paths[k], m->clips[k]); why.isNotEmpty()) return refused(why);
            }
        }
        else if (const auto* k = std::get_if<LoadDrumSample>(&command)) audioBytes += k->clip->decodedBytes();
        else if (const auto* a = std::get_if<ImportSongAudio>(&command)) audioBytes += a->request.clip->decodedBytes();
        else if (const auto* t = std::get_if<RecordAudioTakes>(&command)) {
            const auto bytes = recorded_take::audioBytes(*t->prepared);
            if (bytes > controller.availableAudioBytes() || audioBytes > controller.availableAudioBytes() - bytes) return refused("Session audio storage is full (512 MiB limit)");
            audioBytes += bytes;
        }
        else if (const auto* f = std::get_if<FreezeTrack>(&command)) audioBytes += f->audio->decodedBytes();
        else if (const auto* i = std::get_if<ImportProjectTracks>(&command)) {
            if (i->request) for (const auto& clip : project_import::audio(*i->request)) audioBytes += clip->decodedBytes();
        }
    if (audioBytes > controller.availableAudioBytes()) return refused("Session audio storage is full (512 MiB limit)");
    const ProjectDocument before = controller.document();
    for (std::size_t i = 0; i < commands.size(); ++i)
        if (!run(commands[i], clipboard)) {
            // The preview accepted it, so the controller should have too. Put everything back.
            controller.revertTo(before);
            Result failed = refused("The project could not " + label(commands[i]).toLowerCase() + ".");
            failed.failedCommand = static_cast<int>(i);
            return failed;
        }
    const bool selects=std::any_of(commands.begin(),commands.end(),[](const auto& c){const auto edit=midiEdit(c);return std::holds_alternative<RecordAudioTakes>(c) || duplicateEdit(c).has_value() || moveEdit(c).has_value() || (edit && edit->kind!=midi_clip::Kind::makeUnique);});
    // An import leaves the selection alone, but Undo still shows the clip it changed.
    int focusTrack = selects ? controller.document().selectedTrack : -1, focusScene = selects ? controller.document().selectedScene : -1;
    if (const auto* c = commands.size() == 1 ? std::get_if<ImportClipAudio>(&commands[0]) : nullptr)
        std::tie(focusTrack, focusScene) = session_audio_import::resolve(controller.document(), c->prepared->plan);
    // A Song import shows the cell that took the audio.
    if (commands.size() == 1 && std::holds_alternative<ImportSongAudio>(commands[0])) { focusTrack = controller.document().selectedTrack; focusScene = controller.document().selectedScene; }
    // So does a new Song clip, and an audio placement that got a cell of its own.
    if (commands.size() == 1 && std::holds_alternative<NewSongClip>(commands[0])) { focusTrack = controller.document().selectedTrack; focusScene = controller.document().selectedScene; }
    if (const auto* u = commands.size() == 1 ? std::get_if<MakeSongClipUnique>(&commands[0]) : nullptr)
        std::tie(focusTrack, focusScene) = song_placement::audioCell(controller.document(), u->clip);
    // A note edit shows the clip it edited, as the piano roll's own Undo step always has.
    for (const auto& command : commands)
        if (const auto* n = std::get_if<SetClipNotes>(&command)) { focusTrack = n->track; focusScene = n->scene; break; }
    controller.commit(undoLabel.isNotEmpty() ? undoLabel : juce::String("Edit tracks"),
        focusTrack,focusScene,coalesceKey,continuous,
        selects?before.selectedTrack:-1,selects?before.selectedScene:-1);
    controller.rackChannelsCommitted();
    if (std::any_of(commands.begin(), commands.end(), [](const auto& c) {
        return std::holds_alternative<FreezeTrack>(c);
    })) controller.notifyDocumentRestored();
    return result;
}

bool CommandEngine::run(const Command& command, const clipboard_clip::Clipboard& clipboard) {
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) {
        // An unchanged output is a no-op, not a failure: the rest of a batch still runs.
        return controller.document().tracks[static_cast<std::size_t>(c->track)].settings.output == c->bus || controller.setTrackOutput(c->track, c->bus);
    }
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) {
        const auto& current = controller.document().tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        const auto target = retargetedMidiOutput(current, *c);
        return current == target || controller.setTrackMidiOutput(c->track, target);
    }
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) {
        const auto& current = controller.document().tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        return (current.sendClock == c->clock && current.sendProgramChange == c->programChange && current.offsetMs == c->offsetMs && current.sendTimecode == c->timecode)
            || controller.setTrackMidiOutputOptions(c->track, c->clock, c->programChange, c->offsetMs, c->timecode);
    }
    if (const auto* c = std::get_if<SetTrackNotes>(&command))
        return controller.document().tracks[static_cast<std::size_t>(c->track)].notes == c->text || controller.setTrackNotes(c->track, c->text);
    if (const auto* c = std::get_if<SetTrackArticulations>(&command))
        return controller.document().tracks[static_cast<std::size_t>(c->track)].articulations == c->list || controller.setTrackArticulations(c->track, c->list);
    if (const auto* c = std::get_if<SetTrackMidiFx>(&command))
        return controller.document().tracks[static_cast<std::size_t>(c->track)].settings.midiFx == c->chain || controller.setTrackMidiFx(c->track, c->chain);
    if (const auto* c = std::get_if<SetTrackMidiInput>(&command)) {
        const auto& current = controller.document().tracks[static_cast<std::size_t>(c->track)].settings;
        return (current.midiInputSource == c->source && current.midiInputChannel == c->channel)
            || controller.setTrackMidiInput(c->track, c->source, c->channel);
    }
    if (std::holds_alternative<MapController>(command) || std::holds_alternative<ClearControllerMapping>(command)) {   // P0 WS-3
        auto table = mappingsAfter(controller.document(), command);
        return table == controller.document().controllerMappings || controller.applyControllerMappings(std::move(table));
    }
    if (const auto edit = sidechainEdit(command)) return controller.applySidechainCommand(*edit);
    if (const auto* edit = std::get_if<SetPluginPreset>(&command)) {
        if (!edit->factory) return controller.applyPluginPresetCommand(*edit);
        preset_edit::Prepared prepared;
        return factory_preset::prepare(controller.document(), *edit->factory, prepared).isEmpty()
            && controller.applyPluginPresetCommand(prepared);
    }
    if (const auto* edit = std::get_if<ImportProjectTracks>(&command)) return controller.applyImportTracksCommand(*edit->request);
    if (const auto* edit = std::get_if<RecordAudioTakes>(&command)) return controller.applyRecordedTakesCommand(*edit->prepared);
    if (const auto* edit = std::get_if<FreezeTrack>(&command)) return controller.applyFreezeTrackCommand(*edit);
    if (const auto* edit = std::get_if<PlaceHarmonicMidi>(&command)) return controller.applyHarmonicMidiCommand(*edit);
    if (const auto* edit = std::get_if<SetConvolutionResponse>(&command)) return controller.applyConvolutionResponseCommand(*edit);
    if (const auto edit = deviceEdit(command)) return controller.applyDeviceCommand(*edit);
    if (const auto edit = macroEdit(command)) return controller.applyMacroCommand(*edit);
    if (const auto edit = tempoEdit(command)) return controller.applyTempoCommand(*edit);
    if (const auto edit = songEdit(command)) return controller.applySongCommand(*edit);
    if (const auto edit = songClipEdit(command)) return controller.applySongClipCommand(*edit);
    if (const auto edit = automationEdit(command)) return controller.applyAutomationCommand(*edit);
    if (const auto edit = linkedAutomationEdit(command)) return controller.applyLinkedAutomation(*edit);
    if (const auto* c = std::get_if<LoadRackSample>(&command)) return controller.applyRackSampleCommand(*rackChannelEdit(command), c->clip, c->share);
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) return controller.applyRackMultisampleCommand(*rackChannelEdit(command), c->clips, c->share);
    if (const auto edit = rackChannelEdit(command)) return controller.applyRackChannelCommand(*edit);
    if (const auto edit = rackPatternEdit(command)) return controller.applyRackPatternCommand(*edit);
    if (const auto edit = clipNotesEdit(command)) return controller.applyClipNotesCommand(*edit);
    if (std::holds_alternative<CreateReturn>(command)) return controller.addReturn() >= 0;
    if (const auto* c = std::get_if<RenameReturn>(&command)) {
        // An unchanged name is a no-op, not a failure: the rest of a batch still runs.
        return controller.document().returns[static_cast<std::size_t>(c->returnSlot)].name == return_edit::storedName(c->name) || controller.renameReturn(c->returnSlot, c->name);
    }
    if (const auto* c = std::get_if<DeleteReturn>(&command)) return controller.deleteReturn(c->returnSlot);
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) return controller.setReturnVolume(c->returnSlot, c->gain);
    if (const auto* c = std::get_if<SetReturnPan>(&command)) return controller.setReturnPan(c->returnSlot, c->pan);
    if (const auto* c = std::get_if<SetReturnMute>(&command)) return controller.setReturnMute(c->returnSlot, c->muted);
    if (std::holds_alternative<CreateBus>(command)) return controller.addBus() >= 0;
    if (const auto* c = std::get_if<RenameBus>(&command)) return controller.renameBus(c->bus, c->name);
    if (const auto* c = std::get_if<DeleteBus>(&command)) return controller.deleteBus(c->bus);
    if (const auto* c = std::get_if<SetBusOutput>(&command)) // An unchanged output is a no-op, not a failure: the rest of a batch still runs.
        return controller.document().buses[static_cast<std::size_t>(c->bus)].settings.output == c->output || controller.setBusOutput(c->bus, c->output);
    if (const auto* c = std::get_if<SetBusVolume>(&command)) return controller.setBusVolume(c->bus, c->gain);
    if (const auto* c = std::get_if<SetBusPan>(&command)) return controller.setBusPan(c->bus, c->pan);
    if (const auto* c = std::get_if<SetBusMute>(&command)) return controller.setBusMute(c->bus, c->muted);
    if (const auto* c = std::get_if<SetVca>(&command))   // unchanged is a no-op, not a failure
        return controller.document().vcas[static_cast<std::size_t>(c->vca)] == VcaSettings{static_cast<float>(c->gain), c->muted} || controller.setVca(c->vca, c->gain, c->muted);
    if (const auto* c = std::get_if<SetMemberVca>(&command)) {
        const int now = c->bus ? controller.document().buses[static_cast<std::size_t>(c->index)].settings.vca
                               : controller.document().tracks[static_cast<std::size_t>(c->index)].settings.vca;
        return now == c->vca || controller.setMemberVca(c->bus, c->index, c->vca);
    }
    if (const auto* c = std::get_if<SetBusSolo>(&command)) return controller.setBusSolo(c->bus, c->soloed);
    if (const auto* c = std::get_if<SetTrackSend>(&command)) return controller.setTrackSend(c->track, c->returnSlot, c->level);
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) return controller.setTrackSendMode(c->track, c->returnSlot, c->preFader);
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) return controller.setMasterVolume(c->gain);
    if (const auto* c = std::get_if<SetLivePreset>(&command)) return controller.setLivePreset(c->preset);
    if (const auto* c = std::get_if<SetLiveUserPatch>(&command)) return controller.setLiveUserPatch(c->base, c->patch);
    if (const auto* c = std::get_if<SetStepOn>(&command)) return controller.setStepOn(c->step, c->on);
    if (const auto* c = std::get_if<SetStepPitch>(&command)) return controller.setStepPitch(c->step, c->pitch);
    if (const auto* c = std::get_if<SetStepVelocity>(&command)) return controller.setStepVelocity(c->step, c->velocity);
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) return controller.setTrackArmed(c->track, c->armed);
    if (const auto* c = std::get_if<SetTrackInput>(&command)) return controller.setTrackInput(c->track, c->input, c->stereo, c->record);
    if (const auto* c = std::get_if<SetTrackMonitor>(&command)) return controller.setTrackMonitor(c->track, c->mode);
    if (const auto* c = std::get_if<SetTrackSound>(&command)) return controller.setTrackSound(c->track, c->preset, c->drumKit);
    if (const auto* c = std::get_if<SetSyncSource>(&command)) return controller.document().sync == c->settings || controller.applySyncSettings(c->settings);
    if (const auto* c = std::get_if<SetTrackGroove>(&command); c != nullptr && c->followChords)
        return controller.document().tracks[static_cast<std::size_t>(c->track)].settings.followsChords() == *c->followChords || controller.setTrackChordFollow(c->track, *c->followChords);
    if (const auto* c = std::get_if<SetTrackGroove>(&command))
        return controller.document().tracks[static_cast<std::size_t>(c->track)].settings.sameGroove(c->groove) || controller.setTrackGroove(c->track, c->groove);
    if (const auto* c = std::get_if<SetTrackUserPatch>(&command)) return controller.setTrackUserPatch(c->track, c->base, c->patch);
    if (const auto* c = std::get_if<SetLiveDrum>(&command)) return controller.setLiveSoundSettings(drumOf(*c), controller.document().liveStrings);
    if (const auto* c = std::get_if<SetLiveStrings>(&command)) return controller.setLiveSoundSettings(controller.document().liveDrum, stringsOf(*c));
    if (const auto* c = std::get_if<SetTrackDrum>(&command)) {
        const int t = c->track;
        return t >= 0 && t < controller.document().trackCount() && controller.setTrackSoundSettings(t, drumOf(*c), controller.document().tracks[static_cast<std::size_t>(t)].settings.strings);
    }
    if (const auto* c = std::get_if<SetTrackStrings>(&command)) {
        const int t = c->track;
        return t >= 0 && t < controller.document().trackCount() && controller.setTrackSoundSettings(t, controller.document().tracks[static_cast<std::size_t>(t)].settings.drum, stringsOf(*c));
    }
    if (const auto edit = drumPadEdit(command)) return controller.applyDrumPadCommand(*edit);
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) return controller.applyUnfreezeCommand(c->track);
    if (const auto* c = std::get_if<FlattenTrack>(&command)) return controller.applyFlattenCommand(c->track);
    if (const auto* c = std::get_if<SetProjectScale>(&command)) return controller.applyProjectScale(c->root, static_cast<ScaleType>(c->type));
    if (const auto* c = std::get_if<SetProjectTuning>(&command)) return controller.applyProjectTuning(detail::projectTuning(*c));
    if (const auto* c = std::get_if<SetRecordSettings>(&command)) return controller.applyRecordSettings(c->settings);
    if (const auto* c = std::get_if<SetExportSettings>(&command)) return controller.applyExportSettings(c->settings);
    if (const auto* c = std::get_if<SetMasteringSettings>(&command)) return controller.applyMasteringSettings(c->settings);
    if (const auto* c = std::get_if<SetScoringSettings>(&command)) return controller.applyScoringSettings(c->settings);
    if (const auto* c = std::get_if<SetFileNaming>(&command)) return controller.applyFileNaming(c->naming);
    if (const auto* c = std::get_if<SetTrackFolders>(&command)) return controller.applyTrackFolders(c->folders);
    if (const auto* c = std::get_if<NewSongClip>(&command)) return controller.applyNewSongClip(c->row, c->start);
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) return controller.applyMakePlacementUnique(c->clip);
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) return controller.applySongAudioImport(c->request);
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command)) return controller.setLaunchQuantization(c->steps);
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) return controller.applyImportAudioCommand(*c->prepared);
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) return controller.applyRemoveClipAudioCommand(c->track,c->scene);
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command)) return controller.applyClipAudioLoopCommand(c->track, c->scene, c->loop);
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) return controller.applyClipFollowCommand(c->track, c->scene, {c->action, c->bars, c->actionB, c->chanceA});
    if (const auto* c = std::get_if<SetClipLaunch>(&command)) return controller.applyClipLaunchCommand(c->track, c->scene, {c->quantization, c->mode, c->legato});
    if (const auto edit = rackEdit(command)) return controller.applyRackCommand(*edit);
    if (const auto edit = duplicateEdit(command)) return controller.applyDuplicateClipCommand(*edit);
    if (const auto edit = moveEdit(command)) return controller.applyMoveClipCommand(*edit);
    if (const auto edit = clipboardEdit(command)) return controller.applyClipboardClipCommand(*edit, clipboard);
    if (const auto edit = sceneEdit(command)) return controller.applySceneCommand(*edit);
    if (const auto* c = std::get_if<DeleteClip>(&command)) return controller.applyDeleteClipCommand(c->track, c->scene);
    if(const auto edit=midiEdit(command)) return controller.applyMidiClipCommand(*edit);
    if (const auto edit = trackStructureEdit(command)) return controller.applyTrackStructureCommand(*edit);
    if (const auto edit = sessionPlaylistEdit(command)) return controller.applySessionPlaylistCommand(*edit);
    if (const auto* c = std::get_if<SetTrackVolume>(&command)) return controller.setTrackVolume(c->track, c->gain);
    if (const auto* c = std::get_if<SetTrackPan>(&command)) return controller.setTrackPan(c->track, c->pan);
    if (const auto* c = std::get_if<SetTrackMute>(&command)) return controller.setTrackMute(c->track, c->muted);
    if (const auto* c = std::get_if<SetTrackSolo>(&command)) return controller.setTrackSolo(c->track, c->soloed);
    return false;
}

// The larger helpers declared in CommandEngine.h, moved here unchanged so that each file including the header
// no longer compiles them.

juce::String label(const Command& command) {
    if (loadsFactoryPreset(command)) return "Load factory preset";
    if (const auto* edit = std::get_if<PlaceHarmonicMidi>(&command))
        return std::holds_alternative<timeline::SongChord>(edit->source)
            ? "Create chord MIDI clip" : "Create section progression MIDI";
    if (const auto* groove = std::get_if<SetTrackGroove>(&command); groove != nullptr && groove->followChords) return "Follow the chord track";
    return detail::stableLabel(command.index());
}

std::optional<midi_clip::Edit> midiEdit(const Command& command) {
    if(const auto* c=std::get_if<CreateClip>(&command)) return midi_clip::Edit{midi_clip::Kind::create,c->track,c->scene};
    return {};
}

std::optional<rack_command::Edit> rackEdit(const Command& command) {
    if (std::holds_alternative<CreateRackPattern>(command)) return rack_command::Edit{rack_command::Kind::create};
    if (const auto* c = std::get_if<AssignRackClip>(&command)) return rack_command::Edit{rack_command::Kind::assign, c->track, c->scene, c->clip};
    return {};
}

std::optional<session_clip::Duplicate> duplicateEdit(const Command& command) {
    if (const auto* c = std::get_if<DuplicateClip>(&command)) return session_clip::Duplicate{c->track, c->scene, c->toTrack, c->toScene, c->linked};
    return {};
}

std::optional<session_clip::Move> moveEdit(const Command& command) {
    if (const auto* c = std::get_if<MoveClip>(&command)) return session_clip::Move{c->track, c->scene, c->toTrack, c->toScene};
    return {};
}

std::optional<clipboard_clip::Edit> clipboardEdit(const Command& command) {
    using Kind = clipboard_clip::Kind;
    if (const auto* c = std::get_if<PasteClip>(&command)) return clipboard_clip::Edit{Kind::paste, c->track, c->scene};
    if (const auto* c = std::get_if<PasteLinkedClip>(&command)) return clipboard_clip::Edit{Kind::link, c->track, c->scene};
    if (const auto* c = std::get_if<MakeClipUnique>(&command)) return clipboard_clip::Edit{Kind::unique, c->track, c->scene};
    return {};
}

std::optional<return_edit::Edit> returnEdit(const Command& command) {
    using Kind = return_edit::Kind;
    if (std::holds_alternative<CreateReturn>(command)) return return_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameReturn>(&command)) return return_edit::Edit{Kind::rename, c->returnSlot, c->name};
    if (const auto* c = std::get_if<DeleteReturn>(&command)) return return_edit::Edit{Kind::remove, c->returnSlot};
    return {};
}

std::optional<bus_edit::Edit> busEdit(const Command& command) {
    using Kind = bus_edit::Kind;
    if (std::holds_alternative<CreateBus>(command)) return bus_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameBus>(&command)) return bus_edit::Edit{Kind::rename, c->bus, c->name};
    if (const auto* c = std::get_if<DeleteBus>(&command)) return bus_edit::Edit{Kind::remove, c->bus};
    if (const auto* c = std::get_if<SetBusOutput>(&command)) return bus_edit::Edit{Kind::output, c->bus, {}, c->output};
    return {};
}

std::optional<device_edit::Edit> deviceEdit(const Command& command) {
    using Kind = device_edit::Kind;
    if (const auto* c = std::get_if<InsertDevice>(&command)) return device_edit::Edit{Kind::insert, c->stage, c->rack, c->slot, -1, false, c->device};
    if (const auto* c = std::get_if<RemoveDevice>(&command)) return device_edit::Edit{Kind::remove, c->stage, c->rack, c->slot};
    if (const auto* c = std::get_if<MoveDevice>(&command)) return device_edit::Edit{Kind::move, c->stage, c->rack, c->slot, c->to};
    if (const auto* c = std::get_if<SetDeviceBypass>(&command)) return device_edit::Edit{Kind::bypass, c->stage, c->rack, c->slot, -1, c->bypassed};
    if (const auto* c = std::get_if<SetDeviceLabel>(&command)) { device_edit::Edit e{Kind::label, c->stage, c->rack, c->slot}; e.label = c->label; return e; }
    if (const auto* c = std::get_if<SetParallelRack>(&command)) {
        device_edit::Edit e{Kind::setChains, c->stage, c->rack}; e.chains = c->chains; e.selectorOn = c->selectorOn; e.selector = static_cast<float>(c->selector); e.midSide = c->midSide; e.freqSplit = c->freqSplit; return e;
    }
    if (const auto* c = std::get_if<SetPatcher>(&command)) {
        device_edit::Edit e{Kind::setPatcher, c->stage, c->rack}; e.patchOp = c->op; e.slot = c->from; e.to = c->to; e.gain = static_cast<float>(c->gain); return e;
    }
    if (const auto* c = std::get_if<SetParallelChain>(&command)) {
        device_edit::Edit e{Kind::setChainMix, c->stage, c->rack}; e.chain = c->chain; e.gain = static_cast<float>(c->gain); e.pan = static_cast<float>(c->pan); e.mute = c->mute; e.crossover = static_cast<float>(c->crossover); return e;
    }
    if (const auto* c = std::get_if<SetPostFaderInserts>(&command)) { device_edit::Edit e{Kind::setPostFader, c->stage, c->rack}; e.to = c->count; return e; }
    if (const auto* c = std::get_if<SetEffectChain>(&command)) { device_edit::Edit e{Kind::setChain, c->stage, c->rack, c->slot}; e.chain = c->chain; return e; }
    if (const auto* c = std::get_if<AddInstrumentLayer>(&command))
        return device_edit::Edit{Kind::addLayer, RackStage::track, c->track, -1, -1, false, c->device, c->low, c->high, static_cast<float>(c->gain), c->velocityLow, c->velocityHigh, c->transpose};
    if (const auto* c = std::get_if<RemoveInstrumentLayer>(&command)) return device_edit::Edit{Kind::removeLayer, RackStage::track, c->track, c->layer};
    if (const auto* c = std::get_if<SetInstrumentLayer>(&command))
        return device_edit::Edit{Kind::setLayer, RackStage::track, c->track, c->layer, -1, false, {}, c->low, c->high, static_cast<float>(c->gain), c->velocityLow, c->velocityHigh, c->transpose};
    if (const auto* c = std::get_if<AddLayerEffect>(&command)) return device_edit::Edit{Kind::addLayerEffect, RackStage::track, c->track, c->layer, -1, false, c->device};
    if (const auto* c = std::get_if<RemoveLayerEffect>(&command)) return device_edit::Edit{Kind::removeLayerEffect, RackStage::track, c->track, c->layer, c->effect};
    return {};
}

std::optional<macro_edit::Edit> macroEdit(const Command& command) {
    using Kind = macro_edit::Kind;
    macro_edit::Edit e;
    if (const auto* c = std::get_if<SetRackMacro>(&command)) { e.kind = Kind::value; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.value = c->value; return e; }
    if (const auto* c = std::get_if<RenameRackMacro>(&command)) { e.kind = Kind::rename; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.name = c->name; return e; }
    if (const auto* c = std::get_if<MapRackMacro>(&command)) {
        e.kind = Kind::map; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        e.target = {c->instance, c->parameter, static_cast<float>(c->from), static_cast<float>(c->to)};
        if (!std::isfinite(c->from) || !std::isfinite(c->to)) e.target.from = -1;   // refused as out of range
        return e;
    }
    if (const auto* c = std::get_if<SetMacroShaper>(&command)) {
        e.kind = Kind::shaper; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        const auto finite = [](double v) { return std::isfinite(v) ? static_cast<float>(v) : -100.0f; };   // refused as out of range
        auto& sh = e.shaper;
        sh.on = c->on; sh.division = c->division; sh.depth = finite(c->depth); sh.smooth = finite(c->smooth); sh.phase = finite(c->phase);
        const auto parts = juce::StringArray::fromTokens(c->steps, ",", "");
        sh.count = parts.size();
        if (parts.size() < 2 || parts.size() > maxShaperSteps) sh.count = 0;   // refused: not 2 to 16 steps
        for (int i = 0; i < std::min(parts.size(), maxShaperSteps); ++i) {
            const auto v = parts[i].trim();
            sh.steps[static_cast<std::size_t>(i)] = v.containsOnly("+-.0123456789eE") && v.isNotEmpty() ? finite(v.getDoubleValue()) : -100.0f;
        }
        return e;
    }
    if (const auto* c = std::get_if<SetMacroFormula>(&command)) {
        e.kind = Kind::formula; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        e.formula.on = c->on; e.formula.text = c->text.toStdString();
        return e;
    }
    if (const auto* c = std::get_if<SetMacroEnvelope>(&command)) {
        e.kind = Kind::envelope; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.followerTrack = c->track;
        const auto finite = [](double v) { return std::isfinite(v) ? static_cast<float>(v) : -100.0f; };   // refused as out of range
        e.envelope = {c->on, 0, finite(c->attackMs), finite(c->decayMs), finite(c->sustain), finite(c->releaseMs), finite(c->depth)};
        return e;
    }
    if (const auto* c = std::get_if<SetMacroFollower>(&command)) {
        e.kind = Kind::follower; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.followerTrack = c->track;
        e.follower.on = c->on;
        const auto finite = [](double v) { return std::isfinite(v) ? static_cast<float>(v) : -100.0f; };   // refused as out of range
        e.follower.attackMs = finite(c->attackMs); e.follower.releaseMs = finite(c->releaseMs); e.follower.depth = finite(c->depth); e.follower.gain = finite(c->gain);
        e.follower.curve = finite(c->curve); e.follower.threshold = finite(c->threshold);
        return e;
    }
    if (const auto* c = std::get_if<SetMacroLfo>(&command)) {
        e.kind = Kind::lfo; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro;
        e.lfo.on = c->on; e.lfo.shape = c->shape; e.lfo.sync = c->sync; e.lfo.division = c->division; e.lfo.fast = c->fast;
        const auto finite = [](double v, float fallback) { return std::isfinite(v) ? static_cast<float>(v) : fallback; };
        e.lfo.rate = finite(c->rate, -1.0f); e.lfo.depth = finite(c->depth, -1.0f); e.lfo.phase = finite(c->phase, -1.0f);   // refused as out of range
        return e;
    }
    if (const auto* c = std::get_if<UnmapRackMacro>(&command)) { e.kind = Kind::unmap; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.target = {c->instance, c->parameter}; return e; }
    if (const auto* c = std::get_if<StoreMacroVariation>(&command)) { e.kind = Kind::storeVariation; e.stage = c->stage; e.rack = c->rack; e.name = c->name; e.variation = c->variation; return e; }
    if (const auto* c = std::get_if<RemoveMacroVariation>(&command)) { e.kind = Kind::removeVariation; e.stage = c->stage; e.rack = c->rack; e.variation = c->variation; return e; }
    if (const auto* c = std::get_if<RenameMacroVariation>(&command)) { e.kind = Kind::renameVariation; e.stage = c->stage; e.rack = c->rack; e.variation = c->variation; e.name = c->name; return e; }
    return std::nullopt;
}

std::optional<sidechain_edit::Edit> sidechainEdit(const Command& command) {
    if (const auto* c = std::get_if<SetSidechain>(&command)) return sidechain_edit::Edit{c->stage, c->rack, c->effect, c->from, c->source};
    return {};
}

std::optional<tempo_edit::Edit> tempoEdit(const Command& command) {
    using Kind = tempo_edit::Kind;
    tempo_edit::Edit e;
    if (const auto* c = std::get_if<SetTempo>(&command)) { e.kind = Kind::projectTempo; e.bpm = tempo_edit::rounded(c->bpm); return e; }
    if (const auto* c = std::get_if<SetTempoChange>(&command)) { e.kind = Kind::setChange; e.tick = c->tick; e.changeBpm = c->bpm; return e; }
    if (const auto* c = std::get_if<MoveTempoChange>(&command)) { e.kind = Kind::moveChange; e.tick = c->tick; e.to = c->to; return e; }
    if (const auto* c = std::get_if<RemoveTempoChange>(&command)) { e.kind = Kind::removeChange; e.tick = c->tick; return e; }
    if (std::holds_alternative<ClearTempoChanges>(command)) { e.kind = Kind::clearChanges; return e; }
    if (const auto* c = std::get_if<SetMeterChange>(&command)) { e.kind = Kind::setMeter; e.bar = c->bar; e.numerator = c->numerator; e.denominator = c->denominator; return e; }
    if (const auto* c = std::get_if<RemoveMeterChange>(&command)) { e.kind = Kind::removeMeter; e.bar = c->bar; return e; }
    if (std::holds_alternative<ClearMeterChanges>(command)) { e.kind = Kind::clearMeters; return e; }
    return std::nullopt;
}

std::optional<drum_pad::Edit> drumPadEdit(const Command& command) {
    drum_pad::Edit e;
    if (const auto* c = std::get_if<ClearDrumPad>(&command)) { e.kind = drum_pad::Kind::clear; e.track = c->track; e.pad = c->pad; return e; }
    if (const auto* c = std::get_if<SetDrumPadSlice>(&command)) { e.kind = drum_pad::Kind::range; e.track = c->track; e.pad = c->pad; e.range = {c->start, c->end}; return e; }
    if (const auto* c = std::get_if<LoadDrumSample>(&command)) { e.kind = drum_pad::Kind::load; e.track = c->track; e.pad = c->pad; e.path = c->path; e.clip = c->clip; return e; }
    if (const auto* c = std::get_if<SliceDrumPad>(&command)) { e.kind = drum_pad::Kind::slice; e.track = c->track; e.pad = c->pad; e.bounds = c->bounds; return e; }
    if (const auto* c = std::get_if<SliceClipToDrumPads>(&command)) { e.kind = drum_pad::Kind::clip; e.track = c->track; e.scene = c->scene; return e; }
    if (const auto* c = std::get_if<SetDrumPadSound>(&command)) {
        e.kind = drum_pad::Kind::sound; e.track = c->track; e.pad = c->pad;
        auto& s = e.sound;
        s.volume = static_cast<float>(c->volume); s.pan = static_cast<float>(c->pan); s.tune = static_cast<float>(c->tune); s.reverse = c->reverse;
        s.attackMs = static_cast<float>(c->attackMs); s.decayMs = static_cast<float>(c->decayMs); s.sustain = static_cast<float>(c->sustain);
        s.releaseMs = static_cast<float>(c->releaseMs); s.filter = c->filter; s.cutoff = static_cast<float>(c->cutoff); s.choke = c->choke;
        s.layerOf = c->layerOf; s.velMin = c->velMin; s.velMax = c->velMax; s.gate = c->gate; s.output = c->output;
        s.keepLength = c->keepLength; s.stretch = static_cast<float>(c->stretch);
        for (std::size_t k = 0; k < s.send.size(); ++k) s.send[k] = static_cast<float>(c->send[k]);
        e.keepInserts = !c->inserts;
        if (c->inserts) s.inserts = *c->inserts;
        return e;
    }
    return std::nullopt;
}

std::optional<rack_channel::Edit> rackChannelEdit(const Command& command) {
    using Kind = rack_channel::Kind;
    rack_channel::Edit e;
    if (const auto* c = std::get_if<AddRackChannel>(&command)) { e.kind = Kind::add; e.text = c->sound; return e; }
    if (const auto* c = std::get_if<AddRackSynthChannel>(&command)) { e.kind = Kind::addSynth; e.value = c->preset; return e; }
    if (const auto* c = std::get_if<RemoveRackChannel>(&command)) { e.kind = Kind::remove; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<MoveRackChannel>(&command)) { e.kind = Kind::move; e.channel = c->channel; e.value = c->to; return e; }
    if (const auto* c = std::get_if<DuplicateRackChannel>(&command)) { e.kind = Kind::duplicate; e.channel = c->channel; e.instance = c->instance; return e; }
    if (const auto* c = std::get_if<RenameRackChannel>(&command)) { e.kind = Kind::rename; e.channel = c->channel; e.text = c->name; return e; }
    if (const auto* c = std::get_if<SetRackChannelVolume>(&command)) { e.kind = Kind::volume; e.channel = c->channel; e.level = c->volume; return e; }
    if (const auto* c = std::get_if<SetRackChannelPan>(&command)) { e.kind = Kind::pan; e.channel = c->channel; e.level = c->pan; return e; }
    if (const auto* c = std::get_if<SetRackChannelMute>(&command)) { e.kind = Kind::mute; e.channel = c->channel; e.on = c->muted; return e; }
    if (const auto* c = std::get_if<SetRackChannelSolo>(&command)) { e.kind = Kind::solo; e.channel = c->channel; e.on = c->soloed; return e; }
    if (const auto* c = std::get_if<SetRackChannelOutput>(&command)) { e.kind = Kind::output; e.channel = c->channel; e.value = c->output; return e; }
    if (const auto* c = std::get_if<SetRackChannelChoke>(&command)) { e.kind = Kind::choke; e.channel = c->channel; e.value = c->group; return e; }
    if (const auto* c = std::get_if<SetRackChannelLayers>(&command)) { e.kind = Kind::layers; e.channel = c->channel; e.members = c->members; return e; }
    if (const auto* c = std::get_if<SetRackChannelDrum>(&command)) {
        e.kind = Kind::drum; e.channel = c->channel;
        e.drum = {static_cast<float>(c->tune), static_cast<float>(c->decay), static_cast<float>(c->punch), static_cast<float>(c->noise), static_cast<float>(c->tone)};
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelStrings>(&command)) {
        e.kind = Kind::strings; e.channel = c->channel;
        e.strings = {static_cast<float>(c->position), static_cast<float>(c->brightness), static_cast<float>(c->ring),
                     static_cast<float>(c->stiffness), static_cast<float>(c->pressure), static_cast<float>(c->speed)};
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelGranular>(&command)) {
        e.kind = Kind::granular; e.channel = c->channel;
        e.granular = {c->on, static_cast<float>(c->position), static_cast<float>(c->grainMs), static_cast<float>(c->density), static_cast<float>(c->spray)};
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelSampleShape>(&command)) {
        e.kind = Kind::shape; e.channel = c->channel;
        auto& s = e.shape;
        s.start = static_cast<float>(c->start); s.reverse = c->reverse; s.fineCents = static_cast<float>(c->fineCents); s.envelope = c->envelope;
        s.attackMs = static_cast<float>(c->attackMs); s.holdMs = static_cast<float>(c->holdMs); s.decayMs = static_cast<float>(c->decayMs);
        s.sustain = static_cast<float>(c->sustain); s.releaseMs = static_cast<float>(c->releaseMs);
        s.filter = static_cast<std::uint8_t>(std::clamp(c->filter, 0, 255)); s.cutoff = static_cast<float>(c->cutoff);
        s.loop = c->loop; s.pingPong = c->pingPong; s.loopStart = static_cast<float>(c->loopStart); s.loopEnd = static_cast<float>(c->loopEnd); s.crossfadeMs = static_cast<float>(c->crossfadeMs);
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelResynthesis>(&command)) {
        e.kind = Kind::resynthesis; e.channel = c->channel;
        rack::Resynthesis::Measurement m;
        m.position = static_cast<float>(c->position); m.fundamental = static_cast<float>(c->fundamental);
        e.partialsFit = c->partials.size() <= m.partials.size();
        for (std::size_t k = 0; k < c->partials.size() && k < m.partials.size(); ++k) m.partials[k] = static_cast<float>(c->partials[k]);
        e.resynthesis = rack::Resynthesis::of(c->on, m);
        return e;
    }
    if (const auto* c = std::get_if<SetRackChannelSound>(&command)) { e.kind = Kind::sound; e.channel = c->channel; e.text = c->sound; return e; }
    if (const auto* c = std::get_if<SilenceRackChannel>(&command)) { e.kind = Kind::silence; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<SetRackChannelSynth>(&command)) { e.kind = Kind::synth; e.channel = c->channel; e.value = c->preset; e.patch = c->patch; return e; }
    if (const auto* c = std::get_if<SetRackChannelPlugin>(&command)) { e.kind = Kind::plugin; e.channel = c->channel; e.description = c->description; e.text = c->name; e.instance = c->instance; return e; }
    if (const auto* c = std::get_if<LoadRackSample>(&command)) { e.kind = Kind::sample; e.channel = c->channel; e.description = c->path; e.text = c->name; return e; }
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) { e.kind = Kind::multisample; e.channel = c->channel; e.files = c->paths; e.text = c->name; return e; }
    if (const auto* c = std::get_if<SetRackChannelSoundFontPreset>(&command)) { e.kind = Kind::soundFontPreset; e.channel = c->channel; e.value = c->preset; return e; }
    if (const auto* c = std::get_if<SliceRackChannel>(&command)) { e.kind = Kind::slice; e.channel = c->channel; e.bounds = c->bounds; return e; }
    if (const auto* c = std::get_if<SetRackChannelKeySlices>(&command)) { e.kind = Kind::keys; e.channel = c->channel; e.bounds = c->bounds; e.value = c->firstKey; return e; }
    if (const auto* c = std::get_if<SetRackChannelKeyZone>(&command)) { e.kind = Kind::zone; e.channel = c->channel; e.zone = c->zone; e.low = c->low; e.high = c->high; e.root = c->root; e.frameStart = c->start; e.frameEnd = c->end; return e; }
    if (const auto* c = std::get_if<RemoveRackChannelKeyZone>(&command)) { e.kind = Kind::removeZone; e.channel = c->channel; e.zone = c->zone; return e; }
    return std::nullopt;
}

std::optional<song_clip::Edit> songClipEdit(const Command& command) {
    using Kind = song_clip::Kind;
    song_clip::Edit e;
    if (const auto* c = std::get_if<MoveSongClips>(&command)) { e.kind = Kind::move; e.clips = c->clips; e.ticks = c->ticks; e.lanes = c->lanes; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<TrimSongClipStart>(&command)) { e.kind = Kind::trimStart; e.clips = {c->clip}; e.ticks = c->tick; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<TrimSongClipEnd>(&command)) { e.kind = Kind::trimEnd; e.clips = {c->clip}; e.ticks = c->tick; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<EditTrackVersion>(&command)) {
        constexpr Kind kinds[] = {Kind::addVersion, Kind::playVersion, Kind::renameVersion, Kind::removeVersion};
        e.kind = kinds[static_cast<int>(c->action)]; e.row = c->track; e.index = c->version; e.name = c->name; return e;
    }
    if (const auto* c = std::get_if<CompTrackPlaylist>(&command)) {
        e.kind = Kind::compPlaylist; e.row = c->track; e.index = c->playlist; e.ticks = c->start; e.end = c->end; return e;
    }
    if (const auto* c = std::get_if<SetSongClipEnvelope>(&command)) { e.kind = Kind::envelope; e.clips = {c->clip}; e.target = c->target; e.points = c->points; e.loop = c->loop; e.controller = c->controller; return e; }
    if (const auto* c = std::get_if<StretchSongClip>(&command)) { e.kind = Kind::stretch; e.clips = {c->clip}; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<SlipSongClips>(&command)) { e.kind = Kind::slip; e.clips = c->clips; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<DeleteSongClips>(&command)) { e.kind = Kind::remove; e.clips = c->clips; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<SetSongClipsMuted>(&command)) { e.kind = Kind::mute; e.clips = c->clips; e.on = c->muted; return e; }
    if (const auto* c = std::get_if<SetSongClipGain>(&command)) { e.kind = Kind::gain; e.clips = c->clips; e.gain = c->gain; return e; }
    if (const auto* c = std::get_if<SetSongClipPitch>(&command)) {
        e.kind = Kind::pitch; e.clips = c->clips; e.semitones = c->semitones; e.cents = c->cents; return e;
    }
    if (const auto* c = std::get_if<SetSongClipFades>(&command)) { e.kind = Kind::fades; e.clips = c->clips; e.ticks = c->fadeIn; e.fadeOut = c->fadeOut; return e; }
    if (const auto* c = std::get_if<SetSongClipFadeIn>(&command)) { e.kind = Kind::fadeIn; e.clips = {c->clip}; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<SetSongClipFadeOut>(&command)) { e.kind = Kind::fadeOut; e.clips = {c->clip}; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<SetSongClipFadeShape>(&command)) { e.kind = Kind::fadeShape; e.clips = c->clips; e.edge = c->edge; e.curve = c->curve; return e; }
    if (const auto* c = std::get_if<RemoveSongClipFades>(&command)) { e.kind = Kind::clearFades; e.clips = c->clips; return e; }
    if (const auto* c = std::get_if<CrossfadeSongClips>(&command)) { e.kind = Kind::crossfade; e.clips = {c->left, c->right}; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<GroupSongClips>(&command)) { e.kind = Kind::group; e.clips = c->clips; e.group = c->group; return e; }
    if (const auto* c = std::get_if<UngroupSongClips>(&command)) { e.kind = Kind::ungroup; e.clips = c->clips; return e; }
    if (const auto* c = std::get_if<LoopSongClips>(&command)) { e.kind = Kind::loopSource; e.clips = c->clips; e.on = c->looped; return e; }
    if (const auto* c = std::get_if<ReverseSongClips>(&command)) { e.kind = Kind::reverse; e.clips = c->clips; e.on = c->reversed; return e; }
    if (const auto* c = std::get_if<SplitSongClips>(&command)) { e.kind = Kind::split; e.clips = c->clips; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<DuplicateSongClips>(&command)) { e.kind = Kind::duplicate; e.clips = c->clips; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<CopySongClips>(&command)) { e.kind = Kind::copy; e.clips = c->clips; e.ticks = c->ticks; e.lanes = c->lanes; e.followAutomation = c->followAutomation; return e; }
    if (const auto* c = std::get_if<CompSongTake>(&command)) { e.kind = Kind::comp; e.take = c->take; e.ticks = c->start; e.end = c->end; return e; }
    if (const auto* c = std::get_if<ForgetSongTake>(&command)) { e.kind = Kind::forget; e.take = c->take; return e; }
    if (const auto* c = std::get_if<SetSongClipWarp>(&command)) { e.kind = Kind::setWarp; e.clips = {c->clip}; e.warp = c->markers; e.warpMode = c->mode; return e; }
    if (const auto* c = std::get_if<AddSongWarpMarker>(&command)) { e.kind = Kind::addWarp; e.clips = {c->clip}; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<MoveSongWarpMarker>(&command)) { e.kind = Kind::moveWarp; e.clips = {c->clip}; e.index = c->marker; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<RemoveSongWarpMarker>(&command)) { e.kind = Kind::removeWarp; e.clips = {c->clip}; e.index = c->marker; return e; }
    if (const auto* c = std::get_if<PlaceSongClip>(&command)) { e.kind = Kind::place; e.row = c->row; e.source = c->source; e.ticks = c->start; e.length = c->length; return e; }
    if (const auto* c = std::get_if<PasteSongClips>(&command)) { e.kind = Kind::paste; e.pasted = c->clips; e.ticks = c->at; e.lanes = c->lanes; return e; }
    if (const auto* c = std::get_if<MoveSongSection>(&command)) { e.kind = Kind::moveSection; e.section = c->section; e.ticks = c->start; return e; }
    if (const auto* c = std::get_if<CopySongSection>(&command)) { e.kind = Kind::copySection; e.section = c->section; e.ticks = c->start; return e; }
    if (const auto* c = std::get_if<SwapSongSections>(&command)) { e.kind = Kind::swapSections; e.section = c->first; e.other = c->second; return e; }
    return std::nullopt;
}

std::optional<automation_link::Edit> linkedAutomationEdit(const Command& command) {
    automation_link::Edit e;
    if (const auto* c = std::get_if<StampLinkedAutomation>(&command)) {
        e.kind = automation_link::Kind::stamp; e.lane = c->lane; e.clip = c->clip; e.start = c->start; e.span = c->span; e.repeats = c->repeats; e.low = c->low; e.high = c->high;
        return e;
    }
    if (const auto* c = std::get_if<EditLinkedAutomationClip>(&command)) { e.kind = automation_link::Kind::editClip; e.clip = c->clip; return e; }
    if (const auto* c = std::get_if<UnlinkAutomationStamps>(&command)) { e.kind = automation_link::Kind::unlink; e.lane = c->lane; return e; }
    return std::nullopt;
}

std::optional<automation_edit::Edit> automationEdit(const Command& command) {
    using Kind = automation_edit::Kind;
    automation_edit::Edit e;
    if (const auto* c = std::get_if<SetAutomationRead>(&command)) { e.kind = Kind::setRead; e.lane = c->lane; e.enabled = c->enabled; return e; }
    if (const auto* c = std::get_if<AddAutomationPoint>(&command)) { e.kind = Kind::addPoint; e.lane = c->lane; e.point = {c->tick, c->value, c->curve, c->handle1, c->handle2}; return e; }
    if (const auto* c = std::get_if<MoveAutomationPoint>(&command)) { e.kind = Kind::movePoint; e.lane = c->lane; e.from = c->from; e.point = {c->tick, c->value, c->curve, c->handle1, c->handle2}; return e; }
    if (const auto* c = std::get_if<RemoveAutomationPoint>(&command)) { e.kind = Kind::removePoint; e.lane = c->lane; e.from = c->tick; return e; }
    if (const auto* c = std::get_if<SetAutomationMode>(&command)) { e.kind = Kind::setMode; e.lane = c->lane; e.mode = c->mode; return e; }
    if (const auto* c = std::get_if<WriteAutomationLane>(&command)) { e.kind = Kind::writeRange; e.lane = c->lane; e.from = c->from; e.to = c->to; e.written = c->points; return e; }
    return std::nullopt;
}

std::optional<song_edit::Edit> songEdit(const Command& command) {
    using Kind = song_edit::Kind;
    song_edit::Edit e;
    if (const auto* c = std::get_if<AddSongMarker>(&command)) { e.kind = Kind::addMarker; e.marker = c->marker; e.tick = c->tick; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<MoveSongMarker>(&command)) { e.kind = Kind::moveMarker; e.marker = c->marker; e.tick = c->tick; return e; }
    if (const auto* c = std::get_if<RenameSongMarker>(&command)) { e.kind = Kind::renameMarker; e.marker = c->marker; e.name = c->name.toStdString(); return e; }
    if (const auto* c = std::get_if<ColourSongMarker>(&command)) { e.kind = Kind::colourMarker; e.marker = c->marker; e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<SetSongMarkerNote>(&command)) { e.kind = Kind::noteMarker; e.marker = c->marker; e.name = c->note.toStdString(); return e; }
    if (const auto* c = std::get_if<SetSongMarkerLock>(&command)) { e.kind = Kind::lockMarker; e.marker = c->marker; e.enabled = c->locked; return e; }
    if (const auto* c = std::get_if<RemoveSongMarker>(&command)) { e.kind = Kind::removeMarker; e.marker = c->marker; return e; }
    if (const auto* c = std::get_if<SetSongLoop>(&command)) { e.kind = Kind::setLoop; e.tick = c->start; e.end = c->end; e.enabled = c->enabled; return e; }
    if (const auto* c = std::get_if<SetSongLength>(&command)) { e.kind = Kind::setLength; e.bars = c->bars; return e; }
    if (const auto* c = std::get_if<AddSongSection>(&command)) { e.kind = Kind::addSection; e.marker = c->section; e.tick = c->start; e.end = c->end; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<EditSongSection>(&command)) { e.kind = Kind::editSection; e.marker = c->section; e.tick = c->start; e.end = c->end; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<RemoveSongSection>(&command)) { e.kind = Kind::removeSection; e.marker = c->section; return e; }
    if (const auto* c = std::get_if<AddSongChord>(&command)) { e.kind = Kind::addChord; e.marker = c->chord; e.tick = c->start; e.end = c->end; e.root = c->root; e.quality = c->quality; e.shape = c->shape; return e; }
    if (const auto* c = std::get_if<EditSongChord>(&command)) { e.kind = Kind::editChord; e.marker = c->chord; e.tick = c->start; e.end = c->end; e.root = c->root; e.quality = c->quality; e.shape = c->shape; return e; }
    if (const auto* c = std::get_if<RemoveSongChord>(&command)) { e.kind = Kind::removeChord; e.marker = c->chord; return e; }
    return std::nullopt;
}

std::optional<clip_notes::Edit> clipNotesEdit(const Command& command) {
    clip_notes::Edit e;
    if (const auto* c = std::get_if<SetClipNotes>(&command)) { e.kind = clip_notes::Kind::cell; e.track = c->track; e.scene = c->scene; e.notes = c->notes; return e; }
    if (const auto* c = std::get_if<SetPlacementClipNotes>(&command)) { e.kind = clip_notes::Kind::placement; e.placement = c->placement; e.notes = c->notes; return e; }
    return std::nullopt;
}

std::optional<rack_pattern::Edit> rackPatternEdit(const Command& command) {
    using Kind = rack_pattern::Kind;
    rack_pattern::Edit e;
    if (const auto* c = std::get_if<SetRackStep>(&command)) { e.kind = Kind::setStep; e.pattern = c->pattern; e.channel = c->channel; e.step = c->step; e.on = c->on; return e; }
    if (const auto* c = std::get_if<SetRackStepValue>(&command)) { e.kind = Kind::setStepValue; e.pattern = c->pattern; e.channel = c->channel; e.step = c->step; e.text = c->field; e.value = c->value; return e; }
    if (const auto* c = std::get_if<FillRackSteps>(&command)) { e.kind = Kind::fill; e.pattern = c->pattern; e.channel = c->channel; e.value = c->every; return e; }
    if (const auto* c = std::get_if<RotateRackSteps>(&command)) { e.kind = Kind::rotate; e.pattern = c->pattern; e.channel = c->channel; e.value = c->distance; return e; }
    if (const auto* c = std::get_if<ReverseRackSteps>(&command)) { e.kind = Kind::reverse; e.pattern = c->pattern; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<RepeatRackSteps>(&command)) { e.kind = Kind::repeat; e.pattern = c->pattern; e.channel = c->channel; e.value = c->period; return e; }
    if (const auto* c = std::get_if<ClearRackSteps>(&command)) { e.kind = Kind::clearSteps; e.pattern = c->pattern; e.channel = c->channel; return e; }
    if (const auto* c = std::get_if<SetRackPatternLength>(&command)) { e.kind = Kind::length; e.pattern = c->pattern; e.value = c->length; return e; }
    if (const auto* c = std::get_if<SetRackRowLength>(&command)) { e.kind = Kind::rowLength; e.pattern = c->pattern; e.channel = c->channel; e.value = c->length; return e; }
    if (const auto* c = std::get_if<SetRackRowRate>(&command)) { e.kind = Kind::rowRate; e.pattern = c->pattern; e.channel = c->channel; e.value = c->rate; return e; }
    if (const auto* c = std::get_if<SetRackSwing>(&command)) { e.kind = Kind::swing; e.amount = c->amount; return e; }
    if (const auto* c = std::get_if<CloneRackPattern>(&command)) { e.kind = Kind::clone; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<SplitRackPatternByChannel>(&command)) { e.kind = Kind::split; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<ClearRackPattern>(&command)) { e.kind = Kind::clear; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<RenameRackPattern>(&command)) { e.kind = Kind::rename; e.pattern = c->pattern; e.text = c->name; return e; }
    if (const auto* c = std::get_if<DeleteRackPattern>(&command)) { e.kind = Kind::remove; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<PasteRackSteps>(&command)) { e.kind = Kind::paste; e.pattern = c->pattern; e.channel = c->channel; e.row = c->row; return e; }
    if (const auto* c = std::get_if<SetRackChannelNotes>(&command)) { e.kind = Kind::notes; e.pattern = c->pattern; e.channel = c->channel; e.notes = c->notes; return e; }
    if (const auto* c = std::get_if<ImportRackGroove>(&command)) { e.kind = Kind::groove; e.groove = c->groove; e.text = c->name; return e; }
    return std::nullopt;
}

std::optional<session_playlist::Edit> sessionPlaylistEdit(const Command& command) {
    if (const auto* c = std::get_if<EditSessionPlaylist>(&command)) return session_playlist::Edit{c->kind, c->track, c->playlist, c->name};
    return std::nullopt;
}

std::optional<track_structure::Edit> trackStructureEdit(const Command& command) {
    using Kind = track_structure::Kind;
    if (std::holds_alternative<CreateTrack>(command)) return track_structure::Edit{Kind::create};
    if (const auto* c = std::get_if<DeleteTrack>(&command)) return track_structure::Edit{Kind::remove,c->track};
    if (const auto* c = std::get_if<MoveTrack>(&command)) return track_structure::Edit{Kind::move,c->track,c->to};
    if (const auto* c = std::get_if<RenameTrack>(&command)) return track_structure::Edit{Kind::rename,c->track,-1,c->name};
    if (const auto* c = std::get_if<ColorTrack>(&command)) return track_structure::Edit{Kind::colour,c->track,-1,{},c->colour};
    return std::nullopt;
}

std::optional<scene_edit::Edit> sceneEdit(const Command& command) {
    using Kind = scene_edit::Kind;
    if (std::holds_alternative<CreateScene>(command)) return scene_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<DuplicateScene>(&command)) return scene_edit::Edit{Kind::duplicate, c->scene};
    if (const auto* c = std::get_if<MoveScene>(&command)) return scene_edit::Edit{Kind::move, c->scene, c->to};
    if (const auto* c = std::get_if<RenameScene>(&command)) return scene_edit::Edit{Kind::rename, c->scene, -1, c->name};
    if (const auto* c = std::get_if<DeleteScene>(&command)) return scene_edit::Edit{Kind::remove, c->scene};
    if (const auto* c = std::get_if<SetSceneFollowAction>(&command)) return scene_edit::Edit{Kind::follow, c->scene, -1, {}, SceneFollow{c->action, c->bars, c->actionB, c->chanceA}};
    if (const auto* c = std::get_if<SetSceneTrigger>(&command)) return scene_edit::Edit{Kind::trigger, c->scene, -1, {}, {}, SceneTrigger{tempo_edit::rounded(c->tempo), c->numerator, c->denominator}};
    return {};
}

std::optional<Command> pluginPanelCommand(const ProjectDocument& d, RackStage stage, int rack, int op, int slot) {
    if (op == 1) {
        const auto* found = sidechain_edit::rackOf(d, stage, rack);
        if (slot == device_edit::midiEffectSlot)
            return SetDeviceBypass{stage, rack, slot, !(found != nullptr && !found->midiEffect.empty() && found->midiEffect.front().bypass)};
        const bool present = found != nullptr && (slot == device_edit::instrumentSlot || (slot >= 0 && slot < static_cast<int>(found->effects.size())));
        const bool bypassed = present && (slot == device_edit::instrumentSlot ? found->instrument : found->effects[static_cast<std::size_t>(slot)]).bypass;
        return SetDeviceBypass{stage, rack, slot, !bypassed};
    }
    if (op == 2) return RemoveDevice{stage, rack, slot};
    if (op != 3 && op != 4) return std::nullopt;
    const auto* found = sidechain_edit::rackOf(d, stage, rack);
    const int to = slot + (op == 3 ? -1 : 1);
    if (found == nullptr || slot < 0 || slot >= static_cast<int>(found->effects.size()) || to < 0 || to >= static_cast<int>(found->effects.size())) return std::nullopt;
    return MoveDevice{stage, rack, slot, to};
}

Result setProjectTempo(ProjectController& controller, double bpm) {
    const auto result = CommandEngine(controller).execute(SetTempo{bpm}, "tempo");
    controller.endTempoAudition();
    return result;
}

bool setProjectScale(ProjectController& controller, int root, ScaleType type, std::uint32_t expectedScope) {
    return expectedScope == controller.document().identityScope
        && CommandEngine(controller).execute(SetProjectScale{root, static_cast<int>(type)}).ok;
}

void routeAudioRecordingEdits(ProjectController& controller) {
    controller.recordAudioTakes = [&controller](const recorded_take::Prepared& prepared) {
        return CommandEngine(controller).execute(RecordAudioTakes{std::make_shared<const recorded_take::Prepared>(prepared)}).error;
    };
}

void routeMidiRecordingEdits(ProjectController& controller) {
    controller.recordMidiNotes = [&controller](int track, int scene, const PianoRollPattern& notes) {
        return CommandEngine(controller).batch(
            {SetClipNotes{track, scene, std::make_shared<const PianoRollPattern>(notes)}}, "Record MIDI").error;
    };
}

void routeAudioLoopRecording(ProjectController& controller) {
    controller.recordAudioLoop = [&controller](int track, int scene, const juce::File& file, std::shared_ptr<SessionAudioClip> clip) -> juce::String {
        const auto plan = controller.prepareAudioImport(file, track, scene, true);
        if (!plan) return "That Session cell is no longer free for the loop.";
        const auto prepared = std::make_shared<const session_audio_import::Prepared>(session_audio_import::Prepared{*plan, {std::move(clip), {}}});
        const auto result = CommandEngine(controller).batch({ImportClipAudio{prepared}, SetClipAudioLoop{track, scene, true}}, "Record audio loop");
        controller.audioImportFinished(*prepared, result.error);
        return result.error;
    };
    // Live looping part 3: the overdubbed copy replaces the cell's audio (it stays looping) as one Undo step. The
    // engine is already playing that copy, so the cell carries on rather than starting again.
    controller.overdubAudioLoop = [&controller](int track, int scene, const juce::File& file, std::shared_ptr<SessionAudioClip> clip) -> juce::String {
        const auto plan = controller.prepareAudioImport(file, track, scene);
        if (!plan || !controller.document().clip(track, scene).isAudioClip()) return "That Session cell no longer holds the loop.";
        const auto* playing = clip.get();
        const auto prepared = std::make_shared<const session_audio_import::Prepared>(session_audio_import::Prepared{*plan, {std::move(clip), {}}});
        controller.seamlessLoop = playing;
        const auto result = CommandEngine(controller).batch({ImportClipAudio{prepared}}, "Overdub audio loop");
        controller.seamlessLoop = nullptr;
        controller.audioImportFinished(*prepared, result.error);
        return result.error;
    };
}

void routeDrumPadEdits(ProjectController& controller) {
    const auto commandFor = [](const drum_pad::Edit& e) {
        return e.kind == drum_pad::Kind::clear ? Command{ClearDrumPad{e.track, e.pad}}
            : e.kind == drum_pad::Kind::range ? Command{SetDrumPadSlice{e.track, e.pad, e.range.start, e.range.end}}
            : e.kind == drum_pad::Kind::load ? Command{LoadDrumSample{e.track, e.pad, e.path, e.clip}}
            : e.kind == drum_pad::Kind::clip ? Command{SliceClipToDrumPads{e.track, e.scene}}
            : e.kind == drum_pad::Kind::sound ? Command{soundCommand(e.track, e.pad, e.sound)}
                                             : Command{SliceDrumPad{e.track, e.pad, e.bounds}};
    };
    controller.drumPadCommands = [&controller, commandFor](const drum_pad::Edit& e, const juce::String& undoLabel) {
        return CommandEngine(controller).batch({commandFor(e)}, undoLabel).error;
    };
    controller.drumKitCommands = [&controller, commandFor](const std::vector<drum_pad::Edit>& edits, const juce::String& undoLabel) {
        std::vector<Command> commands;
        for (const auto& e : edits) commands.push_back(commandFor(e));
        return CommandEngine(controller).batch(commands, undoLabel).error;
    };
}

std::int64_t performanceStart(const ProjectDocument& d) {
    std::int64_t end = 0;
    for (const auto& r : d.timeline.regions) end = std::max(end, r.start + r.length);
    return (end + timeline::ticksPerBar - 1) / timeline::ticksPerBar * timeline::ticksPerBar;
}

std::vector<Command> performanceCommands(const ProjectDocument& d, const std::vector<performance::Take>& takes) {
    std::vector<Command> list;
    const auto at = performanceStart(d);
    for (const auto& take : takes) {
        const auto start = at + static_cast<std::int64_t>(std::llround(take.start * static_cast<double>(timeline::ticksPerBeat)));
        const auto length = static_cast<std::int64_t>(std::llround((take.end - take.start) * static_cast<double>(timeline::ticksPerBeat)));
        if (length > 0) list.emplace_back(PlaceSongClip{take.track, take.scene, start, length});
    }
    return list;
}

Result recordPerformanceToSong(ProjectController& controller, const std::vector<performance::Take>& takes) {
    const auto list = performanceCommands(controller.document(), takes);
    if (list.empty()) { Result r; r.ok = true; return r; }
    return CommandEngine(controller).batch(list, "Record performance to Song");
}

SplitPlacement splitPatternToSong(const ProjectDocument& d, int pattern) {
    SplitPlacement plan;
    if (const auto why = refusal(d, SplitRackPatternByChannel{pattern}); why.isNotEmpty()) { plan.error = why; return plan; }
    const auto playing = static_cast<int>(d.channelRack.playingChannels(pattern).size());
    if (playing > timeline::rackLanes) {
        plan.error = "This pattern has " + juce::String(playing) + " playing channels and the Song has " + juce::String(timeline::rackLanes)
                   + " rack lanes: split it, then place the patterns you want.";
        return plan;
    }
    const auto at = performanceStart(d);
    plan.commands.emplace_back(SplitRackPatternByChannel{pattern});
    // The split appends its patterns after the existing ones, in channel order.
    for (int k = 0; k < playing; ++k) plan.commands.emplace_back(PlaceSongClip{timeline::rackRowBase + k, d.channelRack.patternCount + k, at, 0});
    return plan;
}

Result quickSampleToRack(ProjectController& controller, const SessionClip& source, bool granular) {
    if (!controller.canEditMidiClips())
        return {false, "Finish the current operation before creating a sampler."};
    const auto name = juce::File::createFileWithoutCheckingPath(source.audioFilePath).getFileNameWithoutExtension();
    const int channel = controller.document().channelRack.channelCount;
    std::vector<Command> commands{AddRackChannel{},
        LoadRackSample{channel, source.audioFilePath, name, source.audio, true}};
    if (granular) commands.emplace_back(SetRackChannelGranular{channel, true});
    return CommandEngine(controller).batch(commands, granular ? "Quick granular sample" : "Quick sample");
}

Result quickSliceToRack(ProjectController& controller, const SessionClip& source, int count) {
    if (!controller.canEditMidiClips())
        return {false, "Finish the current operation before creating a sampler."};
    if (!source.audio || source.audio->streamed() || source.audio->frames == 0)
        return {false, "Quick slice needs the clip's audio decoded in memory."};
    if (count < 2 || count > rack_channel::maxSlices)
        return {false, "Slice into 2 to " + juce::String(rack_channel::maxSlices) + " parts."};
    if (controller.document().channelRack.channelCount + count + 1 > rack::maxChannels)
        return {false, "The Channel Rack has no room for the sample and " + juce::String(count) + " slices."};
    const auto bounds = rack_channel::equalSlices(0, static_cast<std::int64_t>(source.audio->frames), count);
    if (bounds.empty()) return {false, "That audio is too short to cut into " + juce::String(count) + " slices."};
    const auto name = juce::File::createFileWithoutCheckingPath(source.audioFilePath).getFileNameWithoutExtension();
    const int channel = controller.document().channelRack.channelCount;
    return CommandEngine(controller).batch({AddRackChannel{}, LoadRackSample{channel, source.audioFilePath, name, source.audio, true},
                                            SliceRackChannel{channel, bounds}}, "Quick slice");
}

Result quickSliceAtAttacks(ProjectController& controller, const SessionClip& source) {
    if (!source.audio || source.audio->streamed() || source.audio->frames == 0)
        return {false, "Slicing at attacks needs the clip's audio decoded in memory."};
    if (static_cast<double>(source.audio->frames) / source.audio->sampleRate > 60.0)
        return {false, "Attack slicing looks at one minute of audio at most; trim the clip or use Quick slice."};
    if (controller.document().channelRack.channelCount + 3 > rack::maxChannels)
        return {false, "The Channel Rack has no room for the sample and two slices."};
    const int channel = controller.document().channelRack.channelCount;
    auto result = quickSampleToRack(controller, source, false);
    if (!result.ok || !result.changed) return result;
    controller.findRackAttacks(channel, [&controller, channel](const std::vector<std::int64_t>& bounds) {
        CommandEngine(controller).batch({SliceRackChannel{channel, bounds}}, "Quick slice at attacks");
    });
    return result;
}

Result quickMultisampleToRack(ProjectController& controller, const std::vector<SessionClip>& sources) {
    if (!controller.canEditMidiClips())
        return {false, "Finish the current operation before creating a sampler."};
    if (sources.size() < 2 || sources.size() > static_cast<std::size_t>(rack::maxKeyZones))
        return {false, "Choose 2 to " + juce::String(rack::maxKeyZones) + " audio clips for a multisample."};
    if (controller.document().channelRack.channelCount >= rack::maxChannels)
        return {false, "The Channel Rack has no room for another channel."};
    std::vector<juce::String> paths;
    std::vector<std::shared_ptr<const SessionAudioClip>> clips;
    for (const auto& source : sources) {
        if (!source.audio || source.audio->streamed() || source.audioFilePath.isEmpty())
            return {false, "A multisample's clips must be decoded in memory."};
        paths.push_back(source.audioFilePath);
        clips.push_back(source.audio);
    }
    const int channel = controller.document().channelRack.channelCount;
    const auto name = rack_channel::multisampleName(rack_channel::fileStems(paths));
    return CommandEngine(controller).batch({AddRackChannel{}, LoadRackMultisample{channel, paths, name, clips, true}}, "Quick multisample");
}

Result quickResynthesisToRack(ProjectController& controller, const SessionClip& source) {
    if (!controller.canEditMidiClips())
        return {false, "Finish the current operation before creating a sampler."};
    if (!source.audio || source.audio->streamed() || source.audio->frames == 0)
        return {false, "Quick resynthesis needs the clip's audio decoded in memory."};
    if (static_cast<double>(source.audio->frames) / source.audio->sampleRate > 60.0)
        return {false, "Quick resynthesis measures at most one minute of audio; trim the clip or use Quick sample."};
    for (const double position : quickResynthesisPositions) {
        const auto found = resynthesis::analyse(*source.audio, position);
        if (!found.found()) continue;
        const auto name = juce::File::createFileWithoutCheckingPath(source.audioFilePath).getFileNameWithoutExtension();
        const int channel = controller.document().channelRack.channelCount;
        return CommandEngine(controller).batch({AddRackChannel{}, LoadRackSample{channel, source.audioFilePath, name, source.audio, true},
                                                resynthesisOf(channel, position, found)}, "Quick resynthesis");
    }
    return {false, "There is no clear pitch in that audio to resynthesize. Quick sample or Quick granular sample suit it better."};
}

AudioToMidiResult audioToMidi(ProjectController& controller, int track, int scene, bool drums) {
    AudioToMidiResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed()) return refuse("Audio to MIDI needs the clip's audio decoded in memory.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate > 60.0) return refuse("Audio to MIDI reads at most one minute of audio.");
    for (int n = 1; n < d.sceneCount() && out.scene < 0; ++n) {
        const int s = (scene + n) % d.sceneCount();
        if (!d.cellClip(track, s)) out.scene = s;
    }
    if (out.scene < 0) return refuse("There is no empty cell on this track for the MIDI clip. Add a scene first.");
    const auto notes = drums ? audio_to_midi::detectDrums(*clip.audio) : audio_to_midi::detect(*clip.audio);
    if (notes.empty()) return refuse(drums ? "No drum hits were found in that audio." : "No melody was found in that audio (it needs one clear pitch at a time).");
    auto pattern = std::make_shared<PianoRollPattern>(audio_to_midi::toPattern(notes, d.bpm, out.truncated));
    out.notes = static_cast<int>(pattern->notes.size());
    out.result = CommandEngine(controller).batch({CreateClip{track, out.scene}, SetClipNotes{track, out.scene, pattern}}, drums ? "Drums to MIDI" : "Audio to MIDI");
    return out;
}

AudioToMidiResult chordsToMidi(ProjectController& controller, int track, int scene) {
    AudioToMidiResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio) return refuse("Chords to MIDI needs the clip's audio.");
    if (!ClipMono(*clip.audio).ok()) return refuse("This clip's audio file could not be read.");
    for (int n = 1; n < d.sceneCount() && out.scene < 0; ++n) {
        const int s = (scene + n) % d.sceneCount();
        if (!d.cellClip(track, s)) out.scene = s;
    }
    if (out.scene < 0) return refuse("There is no empty cell on this track for the MIDI clip. Add a scene first.");
    // The clip as a region from bar 1 of a song at the project tempo, as long as its audio (at most 16 bars).
    const double seconds = static_cast<double>(clip.audio->frames) / clip.audio->sampleRate;
    const double barSeconds = 4.0 * 60.0 / std::max(1.0, d.bpm);
    const int bars = std::clamp(static_cast<int>(std::ceil(seconds / barSeconds - 1e-6)), 1, PianoRollPattern::maxLoopSteps / 16);
    out.truncated = seconds > bars * barSeconds + 1e-6;
    timeline::Timeline song;
    song.tempo = d.bpm;
    if (!song.setLengthBars(bars)) return refuse("That audio is too long to read.");
    timeline::Region region;
    region.start = 0; region.length = song.length();
    const auto heard = chord_detect::audioRegionNotes(region, *clip.audio, song);
    const auto chords = heard ? chord_detect::detectRange(*heard, 0, region.length, song.meterMap()) : std::vector<chord_detect::Chord>{};
    if (chords.empty()) return refuse("No chords were heard clearly enough in that audio.");
    auto pattern = std::make_shared<PianoRollPattern>();
    pattern->loopSteps = bars * 16;
    for (const auto& c : chords) {
        ChordStampSettings voicing; voicing.root = 48 + c.root; voicing.type = c.quality;
        const auto pitches = chordPitches(voicing);
        const double start = static_cast<double>(c.start) / timeline::ticksPerStep, length = static_cast<double>(c.end - c.start) / timeline::ticksPerStep;
        for (std::size_t i = 0; i < pitches.count; ++i) pattern->add(pitches.values[i], start, length, 0.75f);
    }
    out.notes = static_cast<int>(pattern->notes.size());
    out.result = CommandEngine(controller).batch({CreateClip{track, out.scene}, SetClipNotes{track, out.scene, pattern}}, "Chords to MIDI");
    return out;
}

int nextEmptyCell(const ProjectDocument& d, int track, int scene) {
    for (int n = 1; n < d.sceneCount(); ++n) {
        const int s = (scene + n) % d.sceneCount();
        if (!d.cellClip(track, s)) return s;
    }
    return -1;
}

RenderedClipResult saveAndPlaceClip(ProjectController& controller, int track, int scene, const juce::File& folder, const juce::String& sourcePath,
                                    const juce::String& suffix, std::shared_ptr<SessionAudioClip> clip, const juce::String& label) {
    RenderedClipResult out;
    if (!clip || !clip->valid()) { out.result.error = "The new audio could not be made (out of memory?)."; return out; }
    if (!folder.isDirectory() && !folder.createDirectory()) { out.result.error = "Cannot create the folder " + folder.getFullPathName(); return out; }
    auto name = juce::File::createFileWithoutCheckingPath(sourcePath).getFileNameWithoutExtension();
    if (name.isEmpty()) name = "Audio";
    auto naming = controller.namingValues();
    naming.source = name; naming.track = controller.document().tracks[static_cast<std::size_t>(track)].name;
    out.file = folder.getNonexistentChildFile(file_naming::fileName(controller.document().fileNaming.render, "{source}", naming) + suffix, ".wav", false);
    const std::atomic<bool> never{false};
    juce::String writeError;
    if (!writeClipWav(out.file, *clip, never, writeError)) { out.result.error = writeError; return out; }
    const auto plan = controller.prepareAudioImport(out.file, track, scene, true);
    if (!plan) { out.result.error = "That Session cell cannot take audio right now."; return out; }
    const auto prepared = std::make_shared<const session_audio_import::Prepared>(session_audio_import::Prepared{*plan, {std::move(clip), {}}});
    out.result = CommandEngine(controller).batch({ImportClipAudio{prepared}}, label);
    return out;
}

PitchCorrectClipResult pitchCorrectClip(ProjectController& controller, int track, int scene, const juce::File& folder, float speedMs) {
    PitchCorrectClipResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; out.scene = -1; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    if (!d.musicalScale.defined) return refuse("Set a project scale first (the Scale menu on the top bar).");
    if (d.tracks[static_cast<std::size_t>(track)].settings.frozen()) return refuse("Unfreeze the track first.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed() || clip.audio->keyZones) return refuse("Pitch correction needs the clip's audio decoded in memory.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate > 60.0) return refuse("Pitch correction reads at most one minute of audio.");
    out.scene = nextEmptyCell(d, track, scene);
    if (out.scene < 0) return refuse("There is no empty cell on this track for the corrected clip. Add a scene first.");
    const int target = out.scene;
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " in key",
                                         pitch_correct::renderClip(*clip.audio, music::scaleClasses(d.musicalScale), speedMs), "Pitch-correct audio");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

PitchCorrectClipResult denoiseClip(ProjectController& controller, int track, int scene, const juce::File& folder, double noiseFromSec, double noiseToSec, double amount) {
    PitchCorrectClipResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; out.scene = -1; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    if (d.tracks[static_cast<std::size_t>(track)].settings.frozen()) return refuse("Unfreeze the track first.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed() || clip.audio->keyZones) return refuse("Denoise needs the clip's audio decoded in memory.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate > denoise::maxSeconds) return refuse("Denoise reads at most two minutes of audio.");
    if (!(amount >= 0.0 && amount <= 1.0)) return refuse("The amount is from 0 to 1.");
    if (!(noiseFromSec >= 0.0) || !(noiseToSec > noiseFromSec)) return refuse("Name a quiet stretch of the clip that holds only the noise (from, then a later to).");
    const auto rate = clip.audio->sampleRate;
    const auto from = static_cast<std::size_t>(noiseFromSec * rate), to = std::min(static_cast<std::size_t>(noiseToSec * rate), clip.audio->frames);
    if (to <= from || to - from < denoise::frameSize + (denoise::minProfileFrames - 1) * denoise::hopSize)
        return refuse("The noise stretch is too short. It needs at least " + juce::String(static_cast<double>(denoise::frameSize + (denoise::minProfileFrames - 1) * denoise::hopSize) / rate, 2) + " seconds inside the clip.");
    out.scene = nextEmptyCell(d, track, scene);
    if (out.scene < 0) return refuse("There is no empty cell on this track for the denoised clip. Add a scene first.");
    const int target = out.scene;
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " denoised",
                                         denoise::renderClip(*clip.audio, from, to, amount), "Denoise audio");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

PitchCorrectClipResult cleanSampleClip(ProjectController& controller, int track, int scene, const juce::File& folder, sample_clean::Preset preset) {
    PitchCorrectClipResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; out.scene = -1; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    if (d.tracks[static_cast<std::size_t>(track)].settings.frozen()) return refuse("Unfreeze the track first.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed() || clip.audio->keyZones) return refuse("Cleaning needs the clip's audio decoded in memory.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate > sample_clean::maxSeconds) return refuse("Cleaning reads at most two minutes of audio.");
    out.scene = nextEmptyCell(d, track, scene);
    if (out.scene < 0) return refuse("There is no empty cell on this track for the cleaned clip. Add a scene first.");
    const int target = out.scene;
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " clean",
                                         sample_clean::renderClip(*clip.audio, preset), "Clean sample");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

PitchCorrectClipResult editNotePitch(ProjectController& controller, int track, int scene, const juce::File& folder, const std::vector<pitch_notes::Edit>& edits) {
    PitchCorrectClipResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; out.scene = -1; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    if (d.tracks[static_cast<std::size_t>(track)].settings.frozen()) return refuse("Unfreeze the track first.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed() || clip.audio->keyZones) return refuse("Note pitch editing needs the clip's audio decoded in memory.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate > pitch_notes::maxSeconds) return refuse("Note pitch editing reads at most one minute of audio.");
    if (!pitch_notes::validEdits(edits, clip.audio->frames)) return refuse("Each note and its formants can move up to 12 semitones either way, with vibrato from 0 to 200%, and notes cannot overlap.");
    out.scene = nextEmptyCell(d, track, scene);
    if (out.scene < 0) return refuse("There is no empty cell on this track for the edited clip. Add a scene first.");
    const int target = out.scene;
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " notes",
                                         pitch_notes::render(*clip.audio, edits), "Edit note pitch");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

PitchCorrectClipResult editNoteTiming(ProjectController& controller, int track, int scene, const juce::File& folder, const std::vector<pitch_notes::TimingEdit>& edits) {
    PitchCorrectClipResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; out.scene = -1; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    if (d.tracks[static_cast<std::size_t>(track)].settings.frozen()) return refuse("Unfreeze the track first.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed() || clip.audio->keyZones) return refuse("Note timing editing needs the clip's audio decoded in memory.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate > pitch_notes::maxSeconds) return refuse("Note timing editing reads at most one minute of audio.");
    if (!pitch_notes::validTimingEdits(edits, clip.audio->frames, clip.audio->sampleRate))
        return refuse("Each note can move up to one second either way and be half to twice as long, stay inside the clip, and not cross another edited note.");
    // A moved note may not land on a note that stays where it is.
    for (const auto& note : pitch_notes::detect(*clip.audio)) {
        if (std::any_of(edits.begin(), edits.end(), [&](const auto& e) { return e.start < note.end && note.start < e.end; })) continue;
        for (const auto& e : edits) {
            const auto movedStart = static_cast<std::int64_t>(e.start) + e.shift, movedEnd = static_cast<std::int64_t>(e.end) + e.shift + e.grow;
            if (movedStart < static_cast<std::int64_t>(note.end) && static_cast<std::int64_t>(note.start) < movedEnd)
                return refuse("A moved or lengthened note would land on another note. Edit that note too, or change this one less.");
        }
    }
    out.scene = nextEmptyCell(d, track, scene);
    if (out.scene < 0) return refuse("There is no empty cell on this track for the edited clip. Add a scene first.");
    const int target = out.scene;
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " timing",
                                         pitch_notes::renderTiming(*clip.audio, edits), "Edit note timing");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

PitchCorrectClipResult saveEditedClip(ProjectController& controller, int track, int scene, const juce::File& folder, std::shared_ptr<SessionAudioClip> edited) {
    PitchCorrectClipResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; out.scene = -1; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    if (d.tracks[static_cast<std::size_t>(track)].settings.frozen()) return refuse("Unfreeze the track first.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio) return refuse("Choose a Session audio clip.");
    out.scene = nextEmptyCell(d, track, scene);
    if (out.scene < 0) return refuse("There is no empty cell on this track for the edited clip. Add a scene first.");
    const int target = out.scene;
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " edited", std::move(edited), "Edit audio clip");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

TempoMatchResult matchClipToTempo(ProjectController& controller, int track, int scene, const juce::File& folder) {
    TempoMatchResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; out.scene = -1; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    if (d.tracks[static_cast<std::size_t>(track)].settings.frozen()) return refuse("Unfreeze the track first.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed() || clip.audio->keyZones) return refuse("Tempo matching needs the clip's audio decoded in memory.");
    const double seconds = static_cast<double>(clip.audio->frames) / clip.audio->sampleRate;
    if (seconds > 60.0) return refuse("Tempo matching reads at most one minute of audio.");
    if (seconds < tempodetect::minSeconds) return refuse("That clip is too short to find a tempo (it needs at least " + juce::String(tempodetect::minSeconds, 0) + " seconds).");
    const auto found = clip_tempo::knownOrEstimate(*clip.audio);
    if (!found) return refuse("No steady tempo was found in that clip.");
    // The octave of the detected tempo nearest the project tempo; the fitted bars scale with it.
    double heard = found->bpm, bars = found->bars;
    while (heard > d.bpm * std::sqrt(2.0)) { heard *= 0.5; bars *= 0.5; }
    while (heard < d.bpm / std::sqrt(2.0)) { heard *= 2.0; bars *= 2.0; }
    out.heard = heard;
    out.bars = bars >= 1.0 && std::abs(bars - std::round(bars)) < 1e-9 ? static_cast<int>(std::round(bars)) : 0;
    double ratio = heard / d.bpm;
    if (out.bars > 0) ratio = out.bars * 240.0 / d.bpm * clip.audio->sampleRate / static_cast<double>(clip.audio->frames);
    if (std::abs(ratio - 1.0) < 0.002) return refuse("That clip is already at the project tempo (" + juce::String(heard, 1) + " BPM).");
    if (ratio < 0.5 || ratio > 2.0) return refuse("That clip is too far from the project tempo to match.");
    out.scene = nextEmptyCell(d, track, scene);
    if (out.scene < 0) return refuse("There is no empty cell on this track for the matched clip. Add a scene first.");
    const int target = out.scene;
    const std::atomic<bool> never{false};
    auto warped = warpTempo(*clip.audio, ratio, never);
    if (warped && out.bars > 0) {   // exactly the bars: ceil() in the render may add a frame
        const auto exact = static_cast<std::size_t>(std::llround(out.bars * 240.0 / d.bpm * clip.audio->sampleRate));
        if (exact > 0 && exact < warped->frames) {
            warped->frames = exact; warped->left.resize(exact);
            if (warped->channels == 2) warped->right.resize(exact);
            warped->buildWaveform();
        }
    }
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " at " + tempo_edit::bpmText(d.bpm) + " BPM",
                                         std::move(warped), "Match clip to tempo");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

ClipTempoResult tempoFromClip(ProjectController& controller, int track, int scene) {
    ClipTempoResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->keyZones) return refuse("Tempo detection needs the clip's audio.");
    if (!ClipMono(*clip.audio).ok()) return refuse("This clip's audio file could not be read.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate < tempodetect::minSeconds)
        return refuse("That clip is too short to find a tempo (it needs at least " + juce::String(tempodetect::minSeconds, 0) + " seconds).");
    out.tempo = clip_tempo::knownOrEstimate(*clip.audio);   // heard on import when it could be
    if (!out.tempo) return refuse("No steady tempo was found in that clip. The project tempo is unchanged.");
    out.bpm = juce::jlimit(static_cast<int>(timeline::minTempo), static_cast<int>(timeline::maxTempo), juce::roundToInt(out.tempo->bpm));
    if (out.bpm == d.bpm) { out.result.ok = true; return out; }
    out.result = CommandEngine(controller).batch({SetTempo{static_cast<double>(out.bpm)}}, "Tempo from clip");
    return out;
}

Result loadDecodedRackSample(ProjectController& controller, const juce::File& file, int channel, std::shared_ptr<SessionAudioClip> clip) {
    const auto path = file.getFullPathName();
    auto result = CommandEngine(controller).execute(LoadRackSample{channel, path, file.getFileNameWithoutExtension(), clip});
    if (result.ok && !result.changed && !controller.replaceRackSampleAudio(path.toStdString(), clip)) {
        result.ok = false;
        result.error = "Session audio storage is full (512 MiB limit)";
    }
    controller.rackSampleFinished(file, result.error);
    return result;
}

void loadRackSample(ProjectController& controller, const juce::File& file, int channel) {
    if (controller.isBusy()) { controller.reportAudioImportRefusal("The project is busy; try again when it has finished.", file); return; }
    controller.decodeRackSample(file, [&controller, file, channel](const AudioClipImportResult& decoded) {
        if (decoded.clip) loadDecodedRackSample(controller, file, channel, decoded.clip);
        else controller.reportAudioImportRefusal("Could not load sample: " + decoded.error, file);
    });
}

Result loadDecodedRackMultisample(ProjectController& controller, const std::vector<juce::File>& files, int channel,
                                  std::vector<std::shared_ptr<const SessionAudioClip>> clips) {
    std::vector<juce::String> paths;
    for (const auto& file : files) paths.push_back(file.getFullPathName());
    const auto stems = rack_channel::fileStems(paths);
    auto result = CommandEngine(controller).execute(LoadRackMultisample{channel, paths, rack_channel::multisampleName(stems), std::move(clips)});
    if (result.ok) {
        const auto layout = rack_channel::multisampleLayout(stems);
        controller.rackSampleFinished(files.front(), {});
        controller.reportAudioImportRefusal("Loaded " + juce::String(static_cast<int>(files.size())) + " files on keys"
            + (layout.fromNames ? juce::String(", each on the note its name gives.") : juce::String(", one key each from C4 (the names give no notes).")), files.front());
    } else controller.reportAudioImportRefusal("Could not load the multisample: " + result.error, files.front());
    return result;
}

void loadRackMultisample(ProjectController& controller, std::vector<juce::File> files, int channel) {
    if (files.empty()) return;
    if (controller.isBusy()) { controller.reportAudioImportRefusal("The project is busy; try again when it has finished.", files.front()); return; }
    if (files.size() < 2 || files.size() > static_cast<std::size_t>(rack::maxKeyZones)) {
        controller.reportAudioImportRefusal("Choose 2 to " + juce::String(rack::maxKeyZones) + " files for a multisample.", files.front()); return;
    }
    controller.decodeRackSamples(files, [&controller, files, channel](const std::vector<AudioClipImportResult>& decoded) {
        std::vector<std::shared_ptr<const SessionAudioClip>> clips;
        for (std::size_t k = 0; k < decoded.size(); ++k) {
            if (!decoded[k].clip) { controller.reportAudioImportRefusal("Could not load " + files[k].getFileName() + ": " + decoded[k].error, files[k]); return; }
            clips.push_back(decoded[k].clip);
        }
        loadDecodedRackMultisample(controller, files, channel, std::move(clips));
    });
}

void relinkMissingAudio(ProjectController& controller, const juce::File& folder) {
    controller.relinkMissingAudio(folder, [&controller](auto prepared) {
        CommandEngine(controller).execute(RelinkAudio{std::move(prepared)});
    });
}

Result importPreparedAudio(ProjectController& controller, session_audio_import::Prepared prepared) {
    const auto shared = std::make_shared<const session_audio_import::Prepared>(std::move(prepared));
    const auto result = CommandEngine(controller).execute(ImportClipAudio{shared});
    controller.audioImportFinished(*shared, result.error);
    return result;
}

void importAudioFile(ProjectController& controller, const juce::File& file, int track, int scene) {
    auto plan = controller.prepareAudioImport(file, track, scene);
    if (!plan) { controller.reportAudioImportRefusal("Choose an editable Session cell and stop recording before importing audio.", file); return; }
    detail::decodeThenImport(controller, std::move(*plan));
}

void importSampleToCell(ProjectController& controller, const juce::File& file, int track, int scene) {
    if (!controller.canEditMidiClips()) return;
    auto plan = controller.prepareAudioImport(file, track, scene, true);
    if (!plan) { controller.reportAudioImportRefusal("Choose an empty, unfrozen Session cell.", file); return; }
    detail::decodeThenImport(controller, std::move(*plan));
}

void importSampleToSong(ProjectController& controller, const juce::File& file, int track, std::int64_t tick, bool keepClips,
                        std::function<void()> imported) {
    controller.decodeSongSample(file, track, [&controller, file, track, tick, keepClips, imported = std::move(imported)](std::shared_ptr<SessionAudioClip> clip) {
        const auto result = CommandEngine(controller).execute(ImportSongAudio{{track, tick, file, std::move(clip), keepClips}});
        controller.songSampleImported(file, result.ok && result.changed ? juce::String{} : result.error);
        if (result.ok && result.changed && imported) imported();
    });
}

void importSamplesToSong(ProjectController& controller, std::vector<std::pair<juce::File, int>> samples, std::int64_t tick,
                         std::size_t next) {
    if (next >= samples.size()) return;
    const auto [file, track] = samples[next];
    importSampleToSong(controller, file, track, tick, true, [&controller, samples = std::move(samples), tick, next] {
        importSamplesToSong(controller, samples, tick, next + 1);
    });
}

Result installDecodedAudio(ProjectController& controller, const juce::File& file, int track, int scene, std::shared_ptr<SessionAudioClip> clip) {
    const auto plan = controller.prepareAudioImport(file, track, scene);
    if (!plan) {
        Result refused; refused.error = "That Session cell cannot take audio right now.";
        controller.reportAudioImportRefusal(refused.error, file);
        return refused;
    }
    return importPreparedAudio(controller, {*plan, {std::move(clip), {}}});
}

} // namespace alien::command
