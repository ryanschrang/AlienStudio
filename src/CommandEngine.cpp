#include "CommandEngine.h"

namespace alien::command {

namespace {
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
        case Kind::synth: return "Give " + channel + " the synth preset " + juce::String(alien::presetNames[static_cast<std::size_t>(edit->value)]);
        case Kind::plugin: return "Give " + channel + " the plugin instrument \"" + edit->text + "\"";
        case Kind::sample: return "Load \"" + edit->text + "\" into " + channel;
        case Kind::multisample: return "Load a multisample of " + juce::String(static_cast<int>(edit->files.size())) + " files into " + channel;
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
    if (const auto edit = automationEdit(command)) {
        const auto& r = edit->lane;
        const auto lane = r.isMacro()
            ? "the automation of macro " + juce::String(r.macro + 1) + " of " + detail::rackTitle(d, r.stage, r.rack)
            : r.isPlugin()
            ? "the automation of plugin " + juce::String(static_cast<juce::uint64>(r.plugin.instance)) + "'s parameter \"" + juce::String::fromUTF8(r.plugin.parameterId.c_str()) + "\""
            : "the " + juce::String(automation_edit::parameterName(r.parameter)) + " automation of " + detail::trackTitle(d, r.track);
        const auto point = [](const automation::Point& p) {
            return "tick " + juce::String(p.tick) + ", value " + juce::String(p.value, 3) + (p.curve == automation::Curve::hold ? ", held" : p.curve == automation::Curve::exponential ? ", exponential" : "");
        };
        switch (edit->kind) {
        case automation_edit::Kind::setRead: return juce::String(edit->enabled ? "Play " : "Stop playing ") + lane;
        case automation_edit::Kind::addPoint: return "Add a point at " + point(edit->point) + " to " + lane;
        case automation_edit::Kind::movePoint: return "Move the point at tick " + juce::String(edit->from) + " of " + lane + " to " + point(edit->point);
        case automation_edit::Kind::removePoint: return "Delete the point at tick " + juce::String(edit->from) + " of " + lane;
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
        const auto range = [](std::int64_t start, std::int64_t end) { return " from tick " + juce::String(start) + " to " + juce::String(end); };
        const auto chordName = [](int root, ChordType quality) { return juce::String(timeline::chordRootName(root)) + " " + timeline::chordQualityName(quality); };
        const auto sectionTitle = [&](std::uint32_t id) {
            const auto* s = d.timeline.findSection(id);
            return s != nullptr ? "the section \"" + juce::String::fromUTF8(s->name.c_str()) + "\"" : "section " + juce::String(static_cast<juce::int64>(id));
        };
        const auto chordTitle = [&](std::uint32_t id) {
            const auto* c = d.timeline.findChord(id);
            return c != nullptr ? "the " + chordName(c->root, c->quality) + " chord at tick " + juce::String(c->start) : "chord " + juce::String(static_cast<juce::int64>(id));
        };
        if (const auto* c = std::get_if<AddSongSection>(&command)) return "Add the section \"" + c->name.trim() + "\"" + range(c->start, c->end);
        if (const auto* c = std::get_if<EditSongSection>(&command)) return "Make " + sectionTitle(c->section) + " \"" + c->name.trim() + "\", colour " + juce::String(c->colour) + "," + range(c->start, c->end);
        if (const auto* c = std::get_if<RemoveSongSection>(&command)) return "Delete " + sectionTitle(c->section);
        if (const auto* c = std::get_if<AddSongChord>(&command)) return "Add " + chordName(c->root, c->quality) + range(c->start, c->end);
        if (const auto* c = std::get_if<EditSongChord>(&command)) return "Make " + chordTitle(c->chord) + " " + chordName(c->root, c->quality) + range(c->start, c->end);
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
                 + " and the clips inside it to tick " + ticks;
        }
        case Kind::swapSections: {
            const auto name = [&](std::uint32_t id) {
                const auto* section = d.timeline.findSection(id);
                return section != nullptr ? "the section \"" + juce::String::fromUTF8(section->name.c_str()) + "\"" : "section " + juce::String(static_cast<juce::int64>(id));
            };
            return "Swap " + name(edit->section) + " and " + name(edit->other) + ", with their clips and what lies between them";
        }
        case Kind::copySection: {
            const auto* section = d.timeline.findSection(edit->section);
            return "Copy " + (section != nullptr ? "the section \"" + juce::String::fromUTF8(section->name.c_str()) + "\"" : "section " + juce::String(static_cast<juce::int64>(edit->section)))
                 + " and the clips inside it to tick " + ticks;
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
        case Kind::clear: return "Clear " + pattern;
        case Kind::rename: return "Rename " + pattern + " to \"" + edit->text + "\"";
        case Kind::remove: return "Delete " + pattern;
        case Kind::swing: case Kind::groove: break;
        }
    }
    if (const auto edit = tempoEdit(command)) {
        const juce::String thawing = tempo_edit::changesTempo(*edit) && tempo_edit::anyFrozen(d) && !tempo_edit::changesNothing(d, *edit) ? " (frozen tracks are unfrozen first)" : "";
        if (const auto* c = std::get_if<SetTempo>(&command)) return "Set the project tempo to " + juce::String(c->bpm) + " BPM" + thawing;
        if (const auto* c = std::get_if<SetTempoChange>(&command)) return "Set the tempo from tick " + juce::String(c->tick) + " to " + juce::String(c->bpm, 2) + " BPM" + thawing;
        if (const auto* c = std::get_if<MoveTempoChange>(&command)) return "Move the tempo change at tick " + juce::String(c->tick) + " to tick " + juce::String(c->to) + thawing;
        if (const auto* c = std::get_if<RemoveTempoChange>(&command)) return "Remove the tempo change at tick " + juce::String(c->tick) + thawing;
        if (std::holds_alternative<ClearTempoChanges>(command)) return "Remove every tempo change" + thawing;
        if (const auto* c = std::get_if<SetMeterChange>(&command)) return "Set the time signature from bar " + juce::String(c->bar + 1) + " to " + juce::String(c->numerator) + "/" + juce::String(c->denominator);
        if (const auto* c = std::get_if<RemoveMeterChange>(&command)) return "Remove the time signature change at bar " + juce::String(c->bar + 1);
        return "Remove every time signature change";
    }
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) return "Send " + detail::trackTitle(d, c->track) + " to " + (c->bus < 0 ? juce::String("the master") : "bus " + busName(c->bus));
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) return c->device.isEmpty()
        ? "Clear MIDI output from " + detail::trackTitle(d, c->track)
        : "Send MIDI from " + detail::trackTitle(d, c->track) + " to " + c->deviceName + " on channel " + juce::String(c->channel);
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) return "Change MIDI output options for " + detail::trackTitle(d, c->track);
    if (const auto* c = std::get_if<SetSidechain>(&command)) {
        const auto effect = "FX " + juce::String(c->effect + 1) + " on " + detail::rackTitle(d, *c);
        return c->source < 0 ? "Remove the sidechain key from " + effect : "Key " + effect + " from " + detail::keyTitle(d, *c);
    }
    if (const auto* c = std::get_if<InsertDevice>(&command)) {
        const auto rack = detail::rackTitle(d, c->stage, c->rack);
        return "Insert " + pluginDisplayName(c->device) + (c->slot == device_edit::instrumentSlot ? " as the instrument on " : " in FX slot " + juce::String(c->slot + 1) + " on ") + rack;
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
    if (const auto* c = std::get_if<MoveDevice>(&command)) return "Move " + detail::deviceTitle(d, c->stage, c->rack, c->slot) + " to FX slot " + juce::String(c->to + 1);
    if (const auto* c = std::get_if<SetDeviceBypass>(&command)) return juce::String(c->bypassed ? "Bypass " : "Enable ") + detail::deviceTitle(d, c->stage, c->rack, c->slot);
    if (const auto edit = macroEdit(command); edit && (edit->kind == macro_edit::Kind::storeVariation || edit->kind == macro_edit::Kind::removeVariation || edit->kind == macro_edit::Kind::renameVariation)) {
        const auto rackName = detail::rackTitle(d, edit->stage, edit->rack);
        if (edit->kind == macro_edit::Kind::storeVariation && edit->variation == -1) return "Keep " + rackName + "'s macro values as the variation \"" + edit->name.trim() + "\"";
        const auto* rack = sidechain_edit::rackOf(d, edit->stage, edit->rack);
        if (rack == nullptr || edit->variation < 0 || static_cast<std::size_t>(edit->variation) >= rack->macroVariations.size())
            return "Invalid macro variation slot.";
        const auto& variations = rack->macroVariations;
        if (edit->kind == macro_edit::Kind::renameVariation) return "Rename " + rackName + "'s macro variation \"" + variations[static_cast<std::size_t>(edit->variation)].name + "\" to \"" + edit->name.trim() + "\"";
        return juce::String(edit->kind == macro_edit::Kind::storeVariation ? "Update " : "Forget ") + rackName + "'s macro variation \"" + variations[static_cast<std::size_t>(edit->variation)].name + "\"";
    }
    if (const auto edit = macroEdit(command)) {
        const auto& macro = sidechain_edit::rackOf(d, edit->stage, edit->rack)->macros[static_cast<std::size_t>(edit->macro)];
        const auto title = macroDisplayName(macro, edit->macro) + " on " + detail::rackTitle(d, edit->stage, edit->rack);
        juce::String device = "a device";
        if (const auto* rack = sidechain_edit::rackOf(d, edit->stage, edit->rack)) {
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
        case macro_edit::Kind::unmap: return "Stop " + title + " moving " + device + "'s \"" + edit->target.parameterId + "\"";
        }
    }
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) return "Set volume of return " + returnName(c->returnSlot) + " to linear gain " + juce::String(c->gain, 6);
    if (const auto* c = std::get_if<SetReturnPan>(&command)) return "Set pan of return " + returnName(c->returnSlot) + " to " + juce::String(c->pan, 6);
    if (const auto* c = std::get_if<SetReturnMute>(&command)) return juce::String(c->muted ? "Mute return " : "Unmute return ") + returnName(c->returnSlot);
    if (std::holds_alternative<CreateBus>(command)) return "Add \"" + bus_edit::nextName(d) + "\" in bus slot " + juce::String(bus_edit::firstFreeSlot(d));
    if (const auto* c = std::get_if<RenameBus>(&command)) return "Rename bus " + busName(c->bus) + " to \"" + bus_edit::storedName(c->name) + "\"";
    if (const auto* c = std::get_if<DeleteBus>(&command)) return "Delete bus " + busName(c->bus) + ", sending its tracks to the master and dropping its FX";
    if (const auto* c = std::get_if<SetBusVolume>(&command)) return "Set volume of bus " + busName(c->bus) + " to linear gain " + juce::String(c->gain, 6);
    if (const auto* c = std::get_if<SetBusPan>(&command)) return "Set pan of bus " + busName(c->bus) + " to " + juce::String(c->pan, 6);
    if (const auto* c = std::get_if<SetBusMute>(&command)) return juce::String(c->muted ? "Mute bus " : "Unmute bus ") + busName(c->bus);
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
    if (std::holds_alternative<SetPluginPreset>(command)) return label(command);
    if (std::holds_alternative<RecordAudioTakes>(command)) return label(command);
    if (std::holds_alternative<FreezeTrack>(command)) return label(command);
    if (std::holds_alternative<SetConvolutionResponse>(command) || std::holds_alternative<PlaceHarmonicMidi>(command)) return label(command);
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) return "Unfreeze " + detail::trackTitle(d, c->track) + ", restoring its original Song clips";
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) return (c->armed ? "Arm " : "Disarm ") + detail::trackTitle(d, c->track) + (c->armed ? " for recording" : "");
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
    if (const auto* c = std::get_if<SetTrackSound>(&command))
        return "Play " + detail::trackTitle(d, c->track) + (c->drumKit ? juce::String(" with the drum kit")
            : c->preset >= 0 && c->preset < alien::presetCount ? " with the sound " + juce::String(alien::presetNames[static_cast<std::size_t>(c->preset)])
                                                               : " with preset " + juce::String(c->preset));
    if (const auto edit = drumPadEdit(command)) {
        if (edit->kind == drum_pad::Kind::clip) return "Slice the audio in scene " + juce::String(edit->scene + 1) + " of " + detail::trackTitle(d, edit->track) + " to its eight drum pads";
        const auto where = "pad " + juce::String(edit->pad + 1) + " of " + detail::trackTitle(d, edit->track);
        if (edit->kind == drum_pad::Kind::clear) return "Clear " + where;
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
        if (c->action == FollowAction::none) return "Play the clip at " + cell + " until something else is launched";
        const juce::String what = c->action == FollowAction::stop ? "stop the track" : juce::String(followActionTitle(c->action)).replace("scene", "clip").toLowerCase();
        return "After " + juce::String(c->bars) + (c->bars == 1 ? " bar" : " bars") + " of the clip at " + cell + ", " + what;
    }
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
            if (edit->follow.action == FollowAction::none) return "Play " + scene + " until something else is launched";
            return "After " + juce::String(edit->follow.bars) + (edit->follow.bars == 1 ? " bar" : " bars") + " of " + scene + ", "
                + juce::String(followActionTitle(edit->follow.action)).toLowerCase();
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
    if (const auto* edit = std::get_if<SetPluginPreset>(&command)) return preset_edit::apply(d, *edit);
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
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.output = c->bus; return {}; }
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) {
        auto& target = d.tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        target = c->device.isEmpty() ? MidiOutputTarget{{}, {}, c->channel}
                                     : MidiOutputTarget{c->device, c->deviceName, c->channel};
        return {};
    }
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) {
        auto& target = d.tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        target.sendClock = c->clock; target.sendProgramChange = c->programChange; target.offsetMs = c->offsetMs;
        return {};
    }
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) { d.returns[static_cast<std::size_t>(c->returnSlot)].settings.gain = static_cast<float>(c->gain); return {}; }
    if (const auto* c = std::get_if<SetReturnPan>(&command)) { d.returns[static_cast<std::size_t>(c->returnSlot)].settings.pan = static_cast<float>(c->pan); return {}; }
    if (const auto* c = std::get_if<SetReturnMute>(&command)) { d.returns[static_cast<std::size_t>(c->returnSlot)].settings.mute = c->muted; return {}; }
    if (const auto* c = std::get_if<SetBusVolume>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.gain = static_cast<float>(c->gain); return {}; }
    if (const auto* c = std::get_if<SetBusPan>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.pan = static_cast<float>(c->pan); return {}; }
    if (const auto* c = std::get_if<SetBusMute>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.mute = c->muted; return {}; }
    if (const auto* c = std::get_if<SetBusSolo>(&command)) { d.buses[static_cast<std::size_t>(c->bus)].settings.solo = c->soloed; return {}; }
    if (const auto* c = std::get_if<SetTrackSend>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.send[static_cast<std::size_t>(c->returnSlot)] = static_cast<float>(c->level); return {}; }
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.sendPre[static_cast<std::size_t>(c->returnSlot)] = c->preFader; return {}; }
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) { d.masterGain=static_cast<float>(c->gain); return {}; }
    if (const auto* c = std::get_if<SetLivePreset>(&command)) { d.livePreset = c->preset; return {}; }
    if (const auto* c = std::get_if<SetStepOn>(&command)) { d.steps.on[static_cast<std::size_t>(c->step)] = c->on; return {}; }
    if (const auto* c = std::get_if<SetStepPitch>(&command)) { d.steps.pitch[static_cast<std::size_t>(c->step)] = c->pitch; return {}; }
    if (const auto* c = std::get_if<SetStepVelocity>(&command)) { d.steps.velocity[static_cast<std::size_t>(c->step)] = c->velocity; return {}; }
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.armed = c->armed; return {}; }
    if (const auto* c = std::get_if<SetTrackInput>(&command)) { auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings; settings.input = c->input; settings.stereoInput = c->stereo; return {}; }
    if (const auto* c = std::get_if<SetTrackMonitor>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.monitor = c->mode; return {}; }
    if (const auto* c = std::get_if<SetTrackDrum>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.drum = drumOf(*c); return {}; }
    if (const auto* c = std::get_if<SetLiveDrum>(&command)) { d.liveDrum = drumOf(*c); return {}; }
    if (const auto* c = std::get_if<SetLiveStrings>(&command)) { d.liveStrings = stringsOf(*c); return {}; }
    if (const auto* c = std::get_if<SetTrackStrings>(&command)) { d.tracks[static_cast<std::size_t>(c->track)].settings.strings = stringsOf(*c); return {}; }
    if (const auto* c = std::get_if<SetTrackSound>(&command)) {
        auto& settings = d.tracks[static_cast<std::size_t>(c->track)].settings;
        settings.instrument = c->drumKit ? 1 : 0;
        if (!c->drumKit) settings.preset = c->preset;
        return {};
    }
    if (const auto edit = drumPadEdit(command)) return drum_pad::apply(d, *edit);
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) return freeze_edit::unfreeze(d, c->track);
    if (const auto* c = std::get_if<SetProjectScale>(&command)) { d.musicalScale = {true, c->root, static_cast<ScaleType>(c->type)}; return {}; }
    if (const auto* c = std::get_if<SetProjectTuning>(&command)) { d.tuning = detail::projectTuning(*c); return {}; }
    if (const auto* c = std::get_if<SetRecordSettings>(&command)) { d.recording = c->settings; return {}; }
    if (const auto* c = std::get_if<SetExportSettings>(&command)) { d.exportSettings = c->settings; return {}; }
    if (const auto* c = std::get_if<NewSongClip>(&command)) return song_placement::newClip(d, c->row, c->start);
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) return song_placement::makeUnique(d, c->clip);
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) return song_audio_import::apply(d, c->request);
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command)) { d.launchQuantizationSteps = c->steps; return {}; }
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) return session_audio_import::apply(d, *c->prepared);
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) return session_clip::removeAudio(d, c->track, c->scene) ? juce::String{} : "Clip audio could not be removed.";
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command)) return session_clip::setAudioLoop(d, c->track, c->scene, c->loop) ? juce::String{} : "The clip's looping could not be changed.";
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) return d.setClipFollow(c->track, c->scene, {c->action, c->bars}) ? juce::String{} : "The clip's follow action could not be set.";
    if (const auto edit = rackEdit(command)) return rack_command::apply(d, *edit);
    if (const auto edit = duplicateEdit(command)) return session_clip::duplicate(d, *edit);
    if (const auto edit = moveEdit(command)) return session_clip::move(d, *edit) ? juce::String{} : "The Session clip could not be moved.";
    if (const auto edit = clipboardEdit(command)) return clipboard_clip::apply(d, *edit, clipboard);
    if (const auto* c = std::get_if<DeleteClip>(&command)) return session_clip::remove(d, c->track, c->scene) ? juce::String{} : "The Session clip could not be deleted.";
    if (const auto edit = sceneEdit(command)) return scene_edit::apply(d, *edit);
    if(const auto edit=midiEdit(command)) return midi_clip::apply(d,*edit)?juce::String{}:"The MIDI clip edit could not be applied.";
    if (const auto edit = trackStructureEdit(command)) return track_structure::apply(d,*edit);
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
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) {
        if (!d.isValidCell(c->track, c->scene)) return "The Session cell does not exist.";
        if (!d.library.clip(d.cellClip(c->track, c->scene))) return "Only a clip has a follow action; this cell is empty.";
        if (!SceneFollow{c->action, c->bars}.valid()) return "A follow action waits 1 to 64 bars.";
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
    if (const auto* edit = std::get_if<SetPluginPreset>(&command)) return preset_edit::refusal(d, *edit);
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
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) {
        if (const auto why = track(c->track); why.isNotEmpty()) return why;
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
            return c->input >= 0 && c->input + (c->stereo ? 1 : 0) < maxTrackInputs ? juce::String{}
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
    if (const auto* c = std::get_if<SetProjectTuning>(&command))
        return detail::projectTuning(*c).valid() ? juce::String{}
            : juce::String("A tuning lists 1 to 128 rising cents values with a name, up to eight octaves; none (and no name) is the standard tuning. ")
              + detail::projectTuning(*c).problem();
    if (const auto* c = std::get_if<SetProjectScale>(&command))
        return c->root >= 0 && c->root < 12 && c->type >= 0 && c->type < 10 ? juce::String{} : juce::String("A key is a root from 0 (C) to 11 (B) and a scale from 0 to 9.");
    if (const auto* c = std::get_if<SetExportSettings>(&command))
        return c->settings.valid() ? juce::String{}
            : juce::String("Export settings take WAV, FLAC or AIFF at 16 or 24 bits (or a 32-bit float WAV) and 44.1, 48, 88.2 or 96 kHz.");
    if (const auto* c = std::get_if<SetRecordSettings>(&command))
        return c->settings.valid() ? juce::String{}
            : "Recording settings take a metronome volume from 0 to 1, a count-in of 0 to " + juce::String(RecordSettings::maxCountInBars)
              + " bars and latency offsets within " + juce::String(RecordSettings::maxLatencyOffsetMs) + " ms.";
    if (const auto edit = drumPadEdit(command)) { auto candidate = d; return drum_pad::apply(candidate, *edit); }
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) { auto candidate = d; return freeze_edit::unfreeze(candidate, c->track); }
    // Trial runs, which take no identities.
    if (const auto* c = std::get_if<NewSongClip>(&command)) { object_ids::PreviewScope trial; auto candidate = d; return song_placement::newClip(candidate, c->row, c->start); }
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) { object_ids::PreviewScope trial; auto candidate = d; return song_placement::makeUnique(candidate, c->clip); }
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) { object_ids::PreviewScope trial; auto candidate = d; return song_audio_import::apply(candidate, c->request); }   // a trial run takes no identities
    if (const auto* c = std::get_if<SetLivePreset>(&command))
        return c->preset >= 0 && c->preset < alien::presetCount ? juce::String{} : "Synth presets are numbered 0 to " + juce::String(alien::presetCount - 1) + ".";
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
            if (controller.onDocumentRestored) controller.onDocumentRestored();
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
        else if (const auto* m = std::get_if<LoadRackMultisample>(&command)) { for (const auto& clip : m->clips) audioBytes += clip->decodedBytes(); }
        else if (const auto* k = std::get_if<LoadDrumSample>(&command)) audioBytes += k->clip->decodedBytes();
        else if (const auto* a = std::get_if<ImportSongAudio>(&command)) audioBytes += a->request.clip->decodedBytes();
        else if (const auto* t = std::get_if<RecordAudioTakes>(&command)) {
            const auto bytes = recorded_take::audioBytes(*t->prepared);
            if (bytes > controller.availableAudioBytes() || audioBytes > controller.availableAudioBytes() - bytes) return refused("Session audio storage is full (512 MiB limit)");
            audioBytes += bytes;
        }
        else if (const auto* f = std::get_if<FreezeTrack>(&command)) audioBytes += f->audio->decodedBytes();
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
    if (controller.onDocumentRestored && std::any_of(commands.begin(), commands.end(), [](const auto& c) {
        return std::holds_alternative<FreezeTrack>(c);
    })) controller.onDocumentRestored();
    return result;
}

bool CommandEngine::run(const Command& command, const clipboard_clip::Clipboard& clipboard) {
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) {
        // An unchanged output is a no-op, not a failure: the rest of a batch still runs.
        return controller.document().tracks[static_cast<std::size_t>(c->track)].settings.output == c->bus || controller.setTrackOutput(c->track, c->bus);
    }
    if (const auto* c = std::get_if<SetTrackMidiOutput>(&command)) {
        const auto& current = controller.document().tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        const MidiOutputTarget target = c->device.isEmpty() ? MidiOutputTarget{{}, {}, c->channel}
                                                            : MidiOutputTarget{c->device, c->deviceName, c->channel};
        return current == target || controller.setTrackMidiOutput(c->track, target);
    }
    if (const auto* c = std::get_if<SetTrackMidiOutputOptions>(&command)) {
        const auto& current = controller.document().tracks[static_cast<std::size_t>(c->track)].settings.midiOut;
        return (current.sendClock == c->clock && current.sendProgramChange == c->programChange && current.offsetMs == c->offsetMs)
            || controller.setTrackMidiOutputOptions(c->track, c->clock, c->programChange, c->offsetMs);
    }
    if (const auto edit = sidechainEdit(command)) return controller.applySidechainCommand(*edit);
    if (const auto* edit = std::get_if<SetPluginPreset>(&command)) return controller.applyPluginPresetCommand(*edit);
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
    if (const auto* c = std::get_if<LoadRackSample>(&command)) return controller.applyRackSampleCommand(*rackChannelEdit(command), c->clip, c->share);
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) return controller.applyRackMultisampleCommand(*rackChannelEdit(command), c->clips);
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
    if (const auto* c = std::get_if<SetBusVolume>(&command)) return controller.setBusVolume(c->bus, c->gain);
    if (const auto* c = std::get_if<SetBusPan>(&command)) return controller.setBusPan(c->bus, c->pan);
    if (const auto* c = std::get_if<SetBusMute>(&command)) return controller.setBusMute(c->bus, c->muted);
    if (const auto* c = std::get_if<SetBusSolo>(&command)) return controller.setBusSolo(c->bus, c->soloed);
    if (const auto* c = std::get_if<SetTrackSend>(&command)) return controller.setTrackSend(c->track, c->returnSlot, c->level);
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) return controller.setTrackSendMode(c->track, c->returnSlot, c->preFader);
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) return controller.setMasterVolume(c->gain);
    if (const auto* c = std::get_if<SetLivePreset>(&command)) return controller.setLivePreset(c->preset);
    if (const auto* c = std::get_if<SetStepOn>(&command)) return controller.setStepOn(c->step, c->on);
    if (const auto* c = std::get_if<SetStepPitch>(&command)) return controller.setStepPitch(c->step, c->pitch);
    if (const auto* c = std::get_if<SetStepVelocity>(&command)) return controller.setStepVelocity(c->step, c->velocity);
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) return controller.setTrackArmed(c->track, c->armed);
    if (const auto* c = std::get_if<SetTrackInput>(&command)) return controller.setTrackInput(c->track, c->input, c->stereo);
    if (const auto* c = std::get_if<SetTrackMonitor>(&command)) return controller.setTrackMonitor(c->track, c->mode);
    if (const auto* c = std::get_if<SetTrackSound>(&command)) return controller.setTrackSound(c->track, c->preset, c->drumKit);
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
    if (const auto* c = std::get_if<SetProjectScale>(&command)) return controller.applyProjectScale(c->root, static_cast<ScaleType>(c->type));
    if (const auto* c = std::get_if<SetProjectTuning>(&command)) return controller.applyProjectTuning(detail::projectTuning(*c));
    if (const auto* c = std::get_if<SetRecordSettings>(&command)) return controller.applyRecordSettings(c->settings);
    if (const auto* c = std::get_if<SetExportSettings>(&command)) return controller.applyExportSettings(c->settings);
    if (const auto* c = std::get_if<NewSongClip>(&command)) return controller.applyNewSongClip(c->row, c->start);
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) return controller.applyMakePlacementUnique(c->clip);
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) return controller.applySongAudioImport(c->request);
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command)) return controller.setLaunchQuantization(c->steps);
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) return controller.applyImportAudioCommand(*c->prepared);
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) return controller.applyRemoveClipAudioCommand(c->track,c->scene);
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command)) return controller.applyClipAudioLoopCommand(c->track, c->scene, c->loop);
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) return controller.applyClipFollowCommand(c->track, c->scene, {c->action, c->bars});
    if (const auto edit = rackEdit(command)) return controller.applyRackCommand(*edit);
    if (const auto edit = duplicateEdit(command)) return controller.applyDuplicateClipCommand(*edit);
    if (const auto edit = moveEdit(command)) return controller.applyMoveClipCommand(*edit);
    if (const auto edit = clipboardEdit(command)) return controller.applyClipboardClipCommand(*edit, clipboard);
    if (const auto edit = sceneEdit(command)) return controller.applySceneCommand(*edit);
    if (const auto* c = std::get_if<DeleteClip>(&command)) return controller.applyDeleteClipCommand(c->track, c->scene);
    if(const auto edit=midiEdit(command)) return controller.applyMidiClipCommand(*edit);
    if (const auto edit = trackStructureEdit(command)) return controller.applyTrackStructureCommand(*edit);
    if (const auto* c = std::get_if<SetTrackVolume>(&command)) return controller.setTrackVolume(c->track, c->gain);
    if (const auto* c = std::get_if<SetTrackPan>(&command)) return controller.setTrackPan(c->track, c->pan);
    if (const auto* c = std::get_if<SetTrackMute>(&command)) return controller.setTrackMute(c->track, c->muted);
    if (const auto* c = std::get_if<SetTrackSolo>(&command)) return controller.setTrackSolo(c->track, c->soloed);
    return false;
}

} // namespace alien::command
