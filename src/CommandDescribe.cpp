// What a command is called and what it will do, in words.
#include "CommandInternal.h"

namespace alien::command {

using namespace internal;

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

juce::String label(const Command& command) {
    if (loadsFactoryPreset(command)) return "Load factory preset";
    if (const auto* edit = std::get_if<PlaceHarmonicMidi>(&command))
        return std::holds_alternative<timeline::SongChord>(edit->source)
            ? "Create chord MIDI clip" : "Create section progression MIDI";
    if (const auto* groove = std::get_if<SetTrackGroove>(&command); groove != nullptr && groove->followChords) return "Follow the chord track";
    return detail::stableLabel(command.index());
}

} // namespace alien::command
