// Project actions built from commands and the controller: performance to Song, quick sampling, clip processing, imports.
#include "CommandInternal.h"

namespace alien::command {

using namespace internal;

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
