// Applies a command to a copy of the project document, for previews.
#include "CommandInternal.h"

namespace alien::command {

using namespace internal;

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

} // namespace alien::command
