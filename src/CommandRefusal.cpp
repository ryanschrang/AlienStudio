// Why a command cannot run on this project; an empty string when it can.
#include "CommandInternal.h"

namespace alien::command {

using namespace internal;

namespace {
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
} // namespace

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

} // namespace alien::command
