// Previews, runs and batches commands.
#include "CommandInternal.h"

namespace alien::command {

using namespace internal;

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

} // namespace alien::command
