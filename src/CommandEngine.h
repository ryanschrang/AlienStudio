#pragma once
#include "AudioToMidi.h"
#include "ChordDetectAudio.h"
#include "AudioFileWrite.h"
#include "PitchCorrectRender.h"
#include "MusicalContext.h"
#include "ClipTempo.h"
#include "TempoWarp.h"
#include "ProjectController.h"
#include "SceneCommands.h"
#include "DeviceCommands.h"
#include "TempoCommands.h"
#include "RackChannelCommands.h"
#include "RackPatternCommands.h"
#include "SongMarkerCommands.h"
#include "SongClipCommands.h"
#include "SongPlacementEdit.h"
#include "DrumPadEdit.h"
#include "ClipNotesCommands.h"
#include "AutomationCommands.h"
#include "FreezeCommands.h"
#include "MacroCommands.h"
#include <juce_core/juce_core.h>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <tuple>
#include <variant>
#include <vector>

// Named, undoable commands (roadmap T1-02). A command has a stable name and
// typed arguments. execute() applies one command as one undo step; batch()
// applies several as one undo step, all or nothing; preview() applies them to
// a copy of the document and reports the result without touching the
// project, the engine or the undo history. Commands run through the
// controller's own operations and commit(), so undo/redo remain the snapshot
// history in DocumentHistory. Tracks are numbered from zero. Message thread only.
namespace alien::command {

struct CreateTrack {};                              // appended after the last track
struct DeleteTrack { int track{-1}; };
struct MoveTrack { int track{-1}, to{-1}; };        // `to` is the track's index afterwards
struct RenameTrack { int track{-1}; juce::String name; };
struct ColorTrack { int track{-1}, colour{-1}; };   // index into the track colour palette
struct SetMasterVolume { double gain{1.0}; }; // linear master gain, 0..maxMasterGain
struct SetLivePreset { int preset{}; };            // the factory synth sound played live and by the step synth
struct SetLaunchQuantization { int steps{16}; };   // Session clips and scenes launch on the next beat (4) or bar (16)
// The 16-step sequencer's row for the live synth. `step` counts from 0.
struct SetStepOn { int step{}; bool on{}; };
struct SetStepPitch { int step{}; int pitch{60}; };          // MIDI note 0..127
struct SetStepVelocity { int step{}; int velocity{100}; };   // 1..127
// A track's built-in sound: a factory synth preset, or the drum kit (which leaves the preset as it is).
struct SetTrackSound { int track{-1}; int preset{}; bool drumKit{}; };
// A track's recording setup. `input` is the first device input, counted from 0; a stereo input also takes the next one.
struct SetTrackArmed { int track{-1}; bool armed{}; };
// A frozen Song track gets its original clips and live devices back (the Song track menu's Unfreeze).
struct UnfreezeTrack { int track{-1}; };
using FreezeTrack = freeze_edit::Install;
using SetPluginPreset = preset_edit::Prepared;
struct RecordAudioTakes { std::shared_ptr<const recorded_take::Prepared> prepared; };
using PlaceHarmonicMidi = song_placement::HarmonicMidi;
using SetConvolutionResponse = device_edit::ConvolutionResponseEdit;
struct RelinkAudio { std::shared_ptr<const ProjectController::PreparedRelink> prepared; };
struct SetTrackInput { int track{-1}; int input{}; bool stereo{}; };
struct SetTrackMonitor { int track{-1}; int mode{}; };   // InputMonitor: 0 automatic (while armed), 1 always, 2 off
// Song edits that also touch the Session or the Channel Rack (see SongPlacementEdit.h). NewSongClip puts a new,
// empty MIDI clip on a track's lane at `start`; MakeSongClipUnique gives one Song clip its own copy of what it plays.
struct NewSongClip { int row{-1}; std::int64_t start{}; };
struct MakeSongClipUnique { std::uint32_t clip{}; };
// Project-wide settings. SetProjectScale defines the project's key: `root` is a pitch class (0 = C) and `type` is a
// ScaleType (0 major .. 9 chromatic). SetRecordSettings replaces the recording options (metronome, count-in, latency
// offsets, overdub or replace, punch).
struct SetProjectScale { int root{}; int type{}; };
// MIDI-09: the project's tuning for the built-in synths: degrees in cents above middle C, rising, the last being the
// period (see Tuning.h). No cents (and no name) is the standard 12-tone equal tuning.
// Part 3: `mapping` is the Scala keyboard mapping that goes with it (the default: linear from middle C).
struct SetProjectTuning { juce::String name; std::vector<double> cents; KeyboardMapping mapping{}; };
struct SetRecordSettings { RecordSettings settings; };
// A track's drum pads (see DrumPadEdit.h). A slice is in frames of the pad's source file, end exclusive, and {0, 0}
// is the whole sample. SliceDrumPad cuts the pad's sample at `bounds` (N + 1 ascending frames) and gives the slices
// to pads 0 to N - 1, clearing the rest. LoadDrumSample takes decoded audio, so it has no script form.
struct ClearDrumPad { int track{-1}; int pad{-1}; };
struct SetDrumPadSlice { int track{-1}; int pad{-1}; int start{}; int end{}; };
struct LoadDrumSample { int track{-1}; int pad{-1}; juce::String path; std::shared_ptr<SessionAudioClip> clip; };
struct SliceDrumPad { int track{-1}; int pad{-1}; std::vector<std::int64_t> bounds; };
// A Session clip's audio cut into eight equal parts, one to each drum pad of its track. The kit is replaced; the clip stays.
struct SliceClipToDrumPads { int track{-1}; int scene{-1}; };
// A decoded sample placed on the Song at a tick (see SongAudioImport.h). It has no script form.
struct ImportSongAudio { song_audio_import::Request request; };
struct SetTrackVolume { int track{-1}; double gain{1.0}; }; // linear gain, 0..2 (1 is unity)
struct SetTrackPan { int track{-1}; double pan{}; };         // -1 left, 0 centre, 1 right
struct SetTrackMute { int track{-1}; bool muted{}; };
struct SetTrackSolo { int track{-1}; bool soloed{}; }; // additive: other tracks keep their solo state

// Sends and returns, addressed by return slot (0 is send A). Slots never move.
struct SetTrackSend { int track{-1}, returnSlot{-1}; double level{}; }; // linear level, 0..1
struct SetTrackSendMode { int track{-1}, returnSlot{-1}; bool preFader{}; };
struct CreateReturn {};                                        // takes the first free slot
struct RenameReturn { int returnSlot{-1}; juce::String name; };
struct DeleteReturn { int returnSlot{-1}; };                   // also drops its sends, automation and FX
struct SetReturnVolume { int returnSlot{-1}; double gain{1.0}; }; // linear gain, 0..2 (1 is unity)
struct SetReturnPan { int returnSlot{-1}; double pan{}; };        // -1 left, 0 centre, 1 right
struct SetReturnMute { int returnSlot{-1}; bool muted{}; };

// Group buses, addressed by bus slot. Slots never move.
struct CreateBus {};                                 // takes the first free slot
struct RenameBus { int bus{-1}; juce::String name; };
struct DeleteBus { int bus{-1}; };                   // its tracks go to the master; drops its FX
struct SetBusVolume { int bus{-1}; double gain{1.0}; }; // linear gain, 0..2 (1 is unity)
struct SetBusPan { int bus{-1}; double pan{}; };        // -1 left, 0 centre, 1 right
struct SetBusMute { int bus{-1}; bool muted{}; };
struct SetBusSolo { int bus{-1}; bool soloed{}; };

// Routing. A track's bus is also its group: there is no separate membership to set.
struct SetTrackOutput { int track{-1}, bus{-1}; };   // -1 is the master
// What keys an effect's sidechain input. `rack` is a track, return slot or bus slot (0 for
// the master); `source` is a track, bus slot or return slot, or -1 for no key.
struct SetSidechain { RackStage stage{RackStage::track}; int rack{-1}, effect{-1}; KeySource from{KeySource::track}; int source{-1}; };
// The devices in a rack. A slot of -1 is a track's instrument; other slots are FX slots.
struct InsertDevice { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; PluginState device; };   // an instrument replaces the one there
struct RemoveDevice { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; };
struct MoveDevice { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}, to{-1}; };
struct SetDeviceBypass { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; bool bypassed{}; };
// A plugin rack's eight macros (RACK-01): each moves the parameters mapped to it, value 0 to 1 across each
// target's own range. A target names a device in the same rack by identity and a parameter by persistent ID.
struct SetRackMacro { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; double value{}; };
// Macro variations (T2-02): keep the rack's eight macro values under a name, or forget one. Recalling a variation is a
// batch of SetRackMacro (macro_edit::variationValues), so it is undone like any macro move.
struct StoreMacroVariation { RackStage stage{RackStage::track}; int rack{-1}; juce::String name; int variation{-1}; };
struct RemoveMacroVariation { RackStage stage{RackStage::track}; int rack{-1}, variation{-1}; };
struct RenameMacroVariation { RackStage stage{RackStage::track}; int rack{-1}, variation{-1}; juce::String name; };
struct RenameRackMacro { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; juce::String name; };
struct MapRackMacro { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; std::uint64_t instance{}; juce::String parameter; double from{0}, to{1}; };
struct UnmapRackMacro { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; std::uint64_t instance{}; juce::String parameter; };

// Session cells, zero-based. CreateClip is MIDI-only; duplication supports all types.
struct CreateClip { int track{-1}, scene{-1}; };
struct DuplicateClip { int track{-1}, scene{-1}, toTrack{-1}, toScene{-1}; bool linked{}; };
struct MakeClipUnique { int track{-1}, scene{-1}; };

struct RemoveClipAudio { int track{-1}, scene{-1}; };
// T2-05: a Session audio clip plays over and over (loop) or once.
struct SetClipAudioLoop { int track{-1}, scene{-1}; bool loop{}; };
// Installs audio that has already been decoded, at the destination captured before
// decoding (see importAudioFile below). It does no file I/O, so Preview and Batch are
// pure; a decoded clip cannot be written as arguments, so parse() refuses this one.
struct ImportClipAudio { std::shared_ptr<const session_audio_import::Prepared> prepared; };
struct CreateRackPattern {};
struct AssignRackClip { int track{-1}, scene{-1}; std::uint64_t clip{}; };
struct MoveClip { int track{-1}, scene{-1}, toTrack{-1}, toScene{-1}; };
struct PasteClip { int track{-1}, scene{-1}; };
struct PasteLinkedClip { int track{-1}, scene{-1}; };
struct DeleteClip { int track{-1}, scene{-1}; }; // remove one Session cell, any clip type

struct CreateScene {};
struct DuplicateScene { int scene{-1}; };
struct MoveScene { int scene{-1}, to{-1}; };
struct RenameScene { int scene{-1}; juce::String name; };
// What a scene launches by itself after playing `bars` bars (T2-05): "none", "next", "previous", "first", "last",
// "other" (any other scene) or "stop" (every clip).
struct SetSceneFollowAction { int scene{-1}; FollowAction action{FollowAction::none}; int bars{4}; };
// What a Session clip launches on its own track after playing `bars` bars (T2-05): the same actions as a scene's,
// among the track's clips ("stop" stops the track).
struct SetClipFollowAction { int track{-1}, scene{-1}; FollowAction action{FollowAction::none}; int bars{4}; };
struct DeleteScene { int scene{-1}; };

// The project tempo, and the Song's tempo and time signature changes. Tempo edits unfreeze frozen tracks.
struct SetTempo { int bpm{}; };
struct SetTempoChange { std::int64_t tick{}; double bpm{}; };
struct MoveTempoChange { std::int64_t tick{}, to{}; };
struct RemoveTempoChange { std::int64_t tick{}; };
struct ClearTempoChanges {};
struct SetMeterChange { int bar{}, numerator{}, denominator{}; };   // bars count from 0
struct RemoveMeterChange { int bar{}; };
struct ClearMeterChanges {};

// The Channel Rack's channels, zero-based. AddRackChannel takes a built-in sound id, or nothing for an empty sampler.
struct AddRackChannel { juce::String sound; };
struct AddRackSynthChannel { int preset{-1}; };
struct RemoveRackChannel { int channel{-1}; };
struct MoveRackChannel { int channel{-1}, to{-1}; };
struct DuplicateRackChannel { int channel{-1}; std::uint64_t instance{rack_channel::freshInstance()}; };   // carries the copy's plugin identity
struct RenameRackChannel { int channel{-1}; juce::String name; };
struct SetRackChannelVolume { int channel{-1}; double volume{}; };
struct SetRackChannelPan { int channel{-1}; double pan{}; };
struct SetRackChannelMute { int channel{-1}; bool muted{}; };
struct SetRackChannelSolo { int channel{-1}; bool soloed{}; };
struct SetRackChannelOutput { int channel{-1}, output{rack::masterOutput}; };   // -1 is the master
struct SetRackChannelChoke { int channel{-1}, group{}; };
// A sample channel's granular playback (T2-01): on, position 0-1, grain length in ms, grains a second, spray 0-1.
struct SetRackChannelGranular { int channel{-1}; bool on{}; double position{}, grainMs{80}, density{20}, spray{0.1}; };
// A layer channel (T2-02): its notes play the channels on `members` (rows) together; none makes it ordinary again.
struct SetRackChannelLayers { int channel{-1}; std::vector<int> members; };
// A sample channel's resynthesis (T2-01): on, the position measured (0-1), the pitch found there in Hz (0: none yet)
// and the level of each harmonic from the first (at most 32, each 0-1). ProjectController::measureRackResynthesis
// finds them.
struct SetRackChannelResynthesis { int channel{-1}; bool on{}; double position{}, fundamental{}; std::vector<double> partials; };
inline SetRackChannelResynthesis resynthesisOf(int channel, double position, const resynthesis::Analysis& found) {
    SetRackChannelResynthesis edit{channel, true, position, found.fundamental, {}};
    for (const float a : found.partials) edit.partials.push_back(a);
    return edit;
}
// A track's instrument layers (instrument racks part 2): up to three more instruments, each playing the track's notes
// from `low` to `high` at `gain` (0 to 4), mixed with the track's instrument before its FX. A layer is numbered from 0.
// A layer plays notes struck from velocityLow to velocityHigh (1 to 127; omitted, every velocity), `transpose`
// semitones away (-24 to +24; omitted, 0).
struct AddInstrumentLayer { int track{-1}; PluginState device; int low{0}, high{127}; double gain{1.0}; int velocityLow{1}, velocityHigh{127}, transpose{0}; };
struct RemoveInstrumentLayer { int track{-1}, layer{-1}; };
struct SetInstrumentLayer { int track{-1}, layer{-1}; int low{0}, high{127}; double gain{1.0}; int velocityLow{1}, velocityHigh{127}, transpose{0}; };
// A layer's own FX (instrument racks part 3): up to four effects that run on that layer alone, in order, before it is
// mixed in. Added at the end of the layer's chain; `effect` is numbered from 0.
struct AddLayerEffect { int track{-1}, layer{-1}; PluginState device; };
struct RemoveLayerEffect { int track{-1}, layer{-1}, effect{-1}; };
// The Channel Rack's steps and patterns, zero-based. A step value's field is its name: velocity, pan, pitch, probability, gate, nudge,
// ratchet or condition (PROD-04: an index into rack::conditionNames, 0 plays on every pass).
struct SetRackStep { int pattern{-1}, channel{-1}, step{-1}; bool on{}; };
struct SetRackStepValue { int pattern{-1}, channel{-1}, step{-1}; juce::String field; int value{}; };
struct FillRackSteps { int pattern{-1}, channel{-1}, every{}; };
struct RotateRackSteps { int pattern{-1}, channel{-1}, distance{}; };
struct ReverseRackSteps { int pattern{-1}, channel{-1}; };
struct RepeatRackSteps { int pattern{-1}, channel{-1}, period{}; };
struct ClearRackSteps { int pattern{-1}, channel{-1}; };
struct SetRackPatternLength { int pattern{-1}, length{}; };
// PROD-04: a step row's own loop length inside the pattern, 0 to follow the pattern.
struct SetRackRowLength { int pattern{-1}, channel{-1}, length{}; };
// PROD-04: a step row's rate against the pattern: an index into rack::rowRateNames (0 1x, 1 1/2x, 2 2x, 3 1/4x, 4 4x).
struct SetRackRowRate { int pattern{-1}, channel{-1}, rate{}; };
struct SetRackSwing { double amount{}; };   // 0 is straight, 1 the most shuffled; applies to every pattern
struct CloneRackPattern { int pattern{-1}; };
struct ClearRackPattern { int pattern{-1}; };
struct RenameRackPattern { int pattern{-1}; juce::String name; };
struct DeleteRackPattern { int pattern{-1}; };
// What a rack channel plays. A plugin's identity is carried, so Preview and execute agree. Copied steps exist only as data, so PasteRackSteps has no script form.
struct SetRackChannelSound { int channel{-1}; juce::String sound; };
struct SilenceRackChannel { int channel{-1}; };
struct SetRackChannelSynth { int channel{-1}, preset{-1}; };
struct SetRackChannelPlugin { int channel{-1}; juce::String description, name; std::uint64_t instance{rack_channel::freshInstance()}; };
struct PasteRackSteps { int pattern{-1}, channel{-1}; std::shared_ptr<const rack::Project::StepRow> row; };
// Edits that carry their content as data, so like PasteRackSteps none has a script form.
struct SetRackChannelNotes { int pattern{-1}, channel{-1}; std::shared_ptr<const PianoRollPattern> notes; };
struct ImportRackGroove { std::shared_ptr<const midi_import::ImportedClip> groove; juce::String name; };
struct LoadRackSample { int channel{-1}; juce::String path, name; std::shared_ptr<const SessionAudioClip> clip; bool share{}; };
// A multisample (T2-01): several decoded files on one channel's keys, laid out by rack_channel::multisampleLayout
// (each file on the note its name says, the keys between split halfway; or one key each from C4 when a name says
// none). `clips` are the decoded `paths`, in the same order.
struct LoadRackMultisample { int channel{-1}; std::vector<juce::String> paths; juce::String name; std::vector<std::shared_ptr<SessionAudioClip>> clips; };
// Song markers and the loop range. A marker is named by its id, which lasts while the project is open
// (a project gives its markers new ids when it opens). AddSongMarker carries its new marker's id, so Preview and execute agree.
struct AddSongMarker { std::int64_t tick{}; juce::String name; int colour{}; std::uint32_t marker{timeline::newId()}; };
struct MoveSongMarker { std::uint32_t marker{}; std::int64_t tick{}; };
struct RenameSongMarker { std::uint32_t marker{}; juce::String name; };
struct ColourSongMarker { std::uint32_t marker{}; int colour{}; };
struct RemoveSongMarker { std::uint32_t marker{}; };
struct SetSongLoop { std::int64_t start{}, end{}; bool enabled{true}; };
struct SetSongLength { int bars{}; };
// Song sections and chords, named by their ids like markers; the adds carry their new id. A section or chord runs
// from `start` to `end` (ticks, end exclusive). A chord's root is 0 (C) to 11 (B) and its quality a ChordType.
struct AddSongSection { std::int64_t start{}, end{}; juce::String name; int colour{}; std::uint32_t section{timeline::newId()}; };
struct EditSongSection { std::uint32_t section{}; std::int64_t start{}, end{}; juce::String name; int colour{}; };
struct RemoveSongSection { std::uint32_t section{}; };
// A section and the clips wholly inside it, moved so the section starts at `start`. Everything else in the Song stays.
struct MoveSongSection { std::uint32_t section{}; std::int64_t start{}; };
struct CopySongSection { std::uint32_t section{}; std::int64_t start{}; };   // a copy of the section and its clips at `start` (T2-04)
struct SwapSongSections { std::uint32_t first{}, second{}; };   // two sections trade places with their clips (T2-04)
struct AddSongChord { std::int64_t start{}, end{}; int root{}; ChordType quality{}; std::uint32_t chord{timeline::newId()}; };
struct EditSongChord { std::uint32_t chord{}; std::int64_t start{}, end{}; int root{}; ChordType quality{}; };
struct RemoveSongChord { std::uint32_t chord{}; };
// Clips placed in the Song, named by their region ids (which last while the project is open). A move or slip is a
// distance in ticks; trims, fade handles and crossfades act on one clip (a crossfade on a touching left and right pair).
// GroupSongClips carries its new group's id, so Preview and execute agree.
struct MoveSongClips { timeline::Ids clips; std::int64_t ticks{}; int lanes{}; };
struct TrimSongClipStart { std::uint32_t clip{}; std::int64_t tick{}; };
struct TrimSongClipEnd { std::uint32_t clip{}; std::int64_t tick{}; };
struct SlipSongClips { timeline::Ids clips; std::int64_t ticks{}; };
struct DeleteSongClips { timeline::Ids clips; };
struct SetSongClipsMuted { timeline::Ids clips; bool muted{}; };
struct SetSongClipGain { timeline::Ids clips; double gain{1.0}; };
struct SetSongClipFades { timeline::Ids clips; std::int64_t fadeIn{}, fadeOut{}; };
struct SetSongClipFadeIn { std::uint32_t clip{}; std::int64_t ticks{}; };
struct SetSongClipFadeOut { std::uint32_t clip{}; std::int64_t ticks{}; };
struct SetSongClipFadeShape { timeline::Ids clips; timeline::FadeEdge edge{}; timeline::FadeCurve curve{}; };
struct RemoveSongClipFades { timeline::Ids clips; };
struct CrossfadeSongClips { std::uint32_t left{}, right{}; std::int64_t ticks{}; };
struct GroupSongClips { timeline::Ids clips; std::uint32_t group{timeline::newId()}; };
struct UngroupSongClips { timeline::Ids clips; };
struct LoopSongClips { timeline::Ids clips; bool looped{}; };
struct ReverseSongClips { timeline::Ids clips; bool reversed{}; };
// These make clips. The new ones take the next Song ids, which a Preview of them hands out too.
// CopySongClips copies the clips `ticks` later (earlier when negative) and rack patterns `lanes` lanes down, as one unit.
struct SplitSongClips { timeline::Ids clips; std::int64_t tick{}; };
struct DuplicateSongClips { timeline::Ids clips; };
struct CopySongClips { timeline::Ids clips; std::int64_t ticks{}; int lanes{}; };
// Recorded takes, by id. CompSongTake plays the take from `start` to `end` (ticks) on its track over what is
// there, as new Song clips; the take is kept. ForgetSongTake removes it from the take list; the comp and its
// audio stay.
struct CompSongTake { std::uint32_t take{}; std::int64_t start{}, end{}; };
struct ForgetSongTake { std::uint32_t take{}; };
// Warp markers pin an audio clip's source seconds to ticks of its content (counted like Region::offset).
// SetSongClipWarp sets the whole list: none turns warp off, two or more turn it on. The first and last markers
// bound the warped audio, so Add puts one between them and Move and Remove leave those two alone.
struct SetSongClipWarp { std::uint32_t clip{}; std::vector<timeline::WarpMarker> markers; };
struct AddSongWarpMarker { std::uint32_t clip{}; std::int64_t tick{}; };
struct MoveSongWarpMarker { std::uint32_t clip{}; int marker{}; std::int64_t tick{}; };
struct RemoveSongWarpMarker { std::uint32_t clip{}; int marker{}; };
// Automation lanes: a track's volume, pan or send lane, or a plugin parameter's lane (see automation_edit::LaneRef).
// A point is named by its tick; one at a tick that already has a point replaces it. Adding a lane's first point
// makes the lane, and removing its last point leaves the lane empty. A value is the parameter's own (linear gain
// 0 to 2 for volume, -1 to 1 for pan, 0 to 1 for a send or a plugin parameter); curve 0 is linear, 1 is hold.
struct SetAutomationRead { automation_edit::LaneRef lane; bool enabled{true}; };
struct AddAutomationPoint { automation_edit::LaneRef lane; std::int64_t tick{}; float value{}; automation::Curve curve{}; };
struct MoveAutomationPoint { automation_edit::LaneRef lane; std::int64_t from{}, tick{}; float value{}; automation::Curve curve{}; };
struct RemoveAutomationPoint { automation_edit::LaneRef lane; std::int64_t tick{}; };
// Puts a Session cell (`row` is a track, `source` a scene) or a rack pattern (`row` is a rack lane row, from
// timeline::rackRowBase) in the Song at `start`, over whatever is there. `length` 0 is the clip's own length.
struct PlaceSongClip { int row{}, source{}; std::int64_t start{}, length{}; };
// Pastes copied Song clips at `at` (ticks), moving rack patterns `lanes` lanes, over what is there. A placement clip that
// was cut or edited since it was copied comes back with its copied notes, as part of the paste. The copied clips exist
// only as data, so like PasteRackSteps it has no script form.
struct PasteSongClips { std::shared_ptr<const song_clip::Pasted> clips; std::int64_t at{}; int lanes{}; };
// The notes of a Session MIDI clip, or of a Song placement clip (named by its library clip id, which every Song clip
// playing it shares), as the piano roll writes them. Each carries the clip's whole note sequence, so like
// SetRackChannelNotes neither has a script form. A gesture runs one per change under one coalescing key.
struct SetClipNotes { int track{-1}, scene{-1}; std::shared_ptr<const PianoRollPattern> notes; };
struct SetPlacementClipNotes { std::uint64_t placement{}; std::shared_ptr<const PianoRollPattern> notes; };

// Slices a channel playing an audio file into new channels after it (T2-01): one for each part between consecutive
// `bounds` (the file's frames, ascending), with the channel's mix settings and no steps. The channel stays.
struct SliceRackChannel { int channel{-1}; std::vector<std::int64_t> bounds; };
// Puts the slices between consecutive `bounds` (the file's frames, ascending) on the channel's keys, the first on
// `firstKey` and each next one a key higher, so one channel plays them all from the piano roll or a step's pitch.
// Each slice plays at its own pitch, and other keys are silent. No bounds plays the sample on every key again.
struct SetRackChannelKeySlices { int channel{-1}; std::vector<std::int64_t> bounds; int firstKey{rack::stepPitchBaseNote}; };
// A key zone's keys and root (T2-01 zone editor); the zone keeps its file or slice. Zones stay on keys above the one before.
// `start` and `end` (T2-01): the zone's new source frames, end exclusive ({0, 0} the whole file); -1 keeps them.
struct SetRackChannelKeyZone { int channel{-1}; int zone{-1}; int low{}; int high{}; int root{}; std::int64_t start{-1}, end{-1}; };
// Takes a key zone away; with none left the channel plays its sample on every key.
struct RemoveRackChannelKeyZone { int channel{-1}; int zone{-1}; };


using Command = std::variant<CreateTrack, DeleteTrack, MoveTrack, RenameTrack, ColorTrack, SetTrackVolume, SetTrackPan, SetTrackMute, SetTrackSolo, CreateClip, DuplicateClip, MakeClipUnique, CreateScene, DuplicateScene, MoveScene, RenameScene, DeleteScene, DeleteClip, PasteClip, PasteLinkedClip, MoveClip, CreateRackPattern, AssignRackClip, RemoveClipAudio, SetMasterVolume, ImportClipAudio, SetTrackSend, SetTrackSendMode, CreateReturn, RenameReturn, DeleteReturn, SetReturnVolume, SetReturnPan, SetReturnMute, CreateBus, RenameBus, DeleteBus, SetBusVolume, SetBusPan, SetBusMute, SetBusSolo, SetTrackOutput, SetSidechain, InsertDevice, RemoveDevice, MoveDevice, SetDeviceBypass, SetTempo, SetTempoChange, MoveTempoChange, RemoveTempoChange, ClearTempoChanges, SetMeterChange, RemoveMeterChange, ClearMeterChanges, AddRackChannel, AddRackSynthChannel, RemoveRackChannel, MoveRackChannel, DuplicateRackChannel, RenameRackChannel, SetRackChannelVolume, SetRackChannelPan, SetRackChannelMute, SetRackChannelSolo, SetRackChannelOutput, SetRackChannelChoke, SetRackStep, SetRackStepValue, FillRackSteps, RotateRackSteps, ReverseRackSteps, RepeatRackSteps, ClearRackSteps, SetRackPatternLength, SetRackSwing, CloneRackPattern, ClearRackPattern, RenameRackPattern, DeleteRackPattern, SetRackChannelSound, SilenceRackChannel, SetRackChannelSynth, SetRackChannelPlugin, PasteRackSteps, SetRackChannelNotes, ImportRackGroove, LoadRackSample, AddSongMarker, MoveSongMarker, RenameSongMarker, ColourSongMarker, RemoveSongMarker, SetSongLoop, MoveSongClips, TrimSongClipStart, TrimSongClipEnd, SlipSongClips, DeleteSongClips, SetSongClipsMuted, SetSongClipGain, SetSongClipFades, SetSongClipFadeIn, SetSongClipFadeOut, SetSongClipFadeShape, RemoveSongClipFades, CrossfadeSongClips, GroupSongClips, UngroupSongClips, LoopSongClips, ReverseSongClips, SplitSongClips, DuplicateSongClips, CopySongClips, AddSongSection, EditSongSection, RemoveSongSection, AddSongChord, EditSongChord, RemoveSongChord, SetSongLength, CompSongTake, ForgetSongTake, SetSongClipWarp, AddSongWarpMarker, MoveSongWarpMarker, RemoveSongWarpMarker, SetAutomationRead, AddAutomationPoint, MoveAutomationPoint, RemoveAutomationPoint, PlaceSongClip, PasteSongClips, SetClipNotes, SetPlacementClipNotes, SliceRackChannel, SetLivePreset, SetLaunchQuantization, SetRackChannelKeySlices, SetStepOn, SetStepPitch, SetStepVelocity, SetTrackSound, ImportSongAudio, SetTrackArmed, SetTrackInput, SetTrackMonitor, NewSongClip, MakeSongClipUnique, SetProjectScale, SetRecordSettings, ClearDrumPad, SetDrumPadSlice, LoadDrumSample, SliceDrumPad, SliceClipToDrumPads, MoveSongSection, UnfreezeTrack, RelinkAudio, SetConvolutionResponse, PlaceHarmonicMidi, FreezeTrack, LoadRackMultisample, SetRackMacro, RenameRackMacro, MapRackMacro, UnmapRackMacro, SetRackChannelKeyZone, RemoveRackChannelKeyZone, CopySongSection, SetPluginPreset, SwapSongSections, RecordAudioTakes, SetRackChannelGranular, SetRackChannelLayers, AddInstrumentLayer, RemoveInstrumentLayer, SetInstrumentLayer, AddLayerEffect, RemoveLayerEffect, SetRackChannelResynthesis, SetSceneFollowAction, StoreMacroVariation, RemoveMacroVariation, SetClipAudioLoop, SetClipFollowAction, SetRackRowLength, SetRackRowRate, SetProjectTuning, RenameMacroVariation>;

namespace detail {
// MIDI-09: the document tuning a SetProjectTuning names. No cents is the standard tuning (its name is dropped); a
// tuning given no name is called "Custom tuning", since a saved tuning always has one.
inline ProjectTuning projectTuning(const SetProjectTuning& c) {
    ProjectTuning t;
    t.mapping = c.mapping;   // a mapping with no cents is refused by valid()
    if (c.cents.empty()) return t;
    t.cents = c.cents;
    t.name = c.name.trim().isEmpty() ? std::string("Custom tuning") : c.name.trim().toStdString();
    return t;
}
// Indexed like Command's alternatives.
inline constexpr std::array<const char*, 190> names{"CreateTrack", "DeleteTrack", "MoveTrack", "RenameTrack", "ColorTrack", "SetTrackVolume", "SetTrackPan", "SetTrackMute", "SetTrackSolo", "CreateClip", "DuplicateClip", "MakeClipUnique", "CreateScene", "DuplicateScene", "MoveScene", "RenameScene", "DeleteScene", "DeleteClip", "PasteClip", "PasteLinkedClip", "MoveClip", "CreateRackPattern", "AssignRackClip", "RemoveClipAudio", "SetMasterVolume", "ImportClipAudio", "SetTrackSend", "SetTrackSendMode", "CreateReturn", "RenameReturn", "DeleteReturn", "SetReturnVolume", "SetReturnPan", "SetReturnMute", "CreateBus", "RenameBus", "DeleteBus", "SetBusVolume", "SetBusPan", "SetBusMute", "SetBusSolo", "SetTrackOutput", "SetSidechain", "InsertDevice", "RemoveDevice", "MoveDevice", "SetDeviceBypass", "SetTempo", "SetTempoChange", "MoveTempoChange", "RemoveTempoChange", "ClearTempoChanges", "SetMeterChange", "RemoveMeterChange", "ClearMeterChanges", "AddRackChannel", "AddRackSynthChannel", "RemoveRackChannel", "MoveRackChannel", "DuplicateRackChannel", "RenameRackChannel", "SetRackChannelVolume", "SetRackChannelPan", "SetRackChannelMute", "SetRackChannelSolo", "SetRackChannelOutput", "SetRackChannelChoke", "SetRackStep", "SetRackStepValue", "FillRackSteps", "RotateRackSteps", "ReverseRackSteps", "RepeatRackSteps", "ClearRackSteps", "SetRackPatternLength", "SetRackSwing", "CloneRackPattern", "ClearRackPattern", "RenameRackPattern", "DeleteRackPattern", "SetRackChannelSound", "SilenceRackChannel", "SetRackChannelSynth", "SetRackChannelPlugin", "PasteRackSteps", "SetRackChannelNotes", "ImportRackGroove", "LoadRackSample", "AddSongMarker", "MoveSongMarker", "RenameSongMarker", "ColourSongMarker", "RemoveSongMarker", "SetSongLoop", "MoveSongClips", "TrimSongClipStart", "TrimSongClipEnd", "SlipSongClips", "DeleteSongClips", "SetSongClipsMuted", "SetSongClipGain", "SetSongClipFades", "SetSongClipFadeIn", "SetSongClipFadeOut", "SetSongClipFadeShape", "RemoveSongClipFades", "CrossfadeSongClips", "GroupSongClips", "UngroupSongClips", "LoopSongClips", "ReverseSongClips", "SplitSongClips", "DuplicateSongClips", "CopySongClips", "AddSongSection", "EditSongSection", "RemoveSongSection", "AddSongChord", "EditSongChord", "RemoveSongChord", "SetSongLength", "CompSongTake", "ForgetSongTake", "SetSongClipWarp", "AddSongWarpMarker", "MoveSongWarpMarker", "RemoveSongWarpMarker", "SetAutomationRead", "AddAutomationPoint", "MoveAutomationPoint", "RemoveAutomationPoint", "PlaceSongClip", "PasteSongClips", "SetClipNotes", "SetPlacementClipNotes", "SliceRackChannel", "SetLivePreset", "SetLaunchQuantization", "SetRackChannelKeySlices", "SetStepOn", "SetStepPitch", "SetStepVelocity", "SetTrackSound", "ImportSongAudio", "SetTrackArmed", "SetTrackInput", "SetTrackMonitor", "NewSongClip", "MakeSongClipUnique", "SetProjectScale", "SetRecordSettings", "ClearDrumPad", "SetDrumPadSlice", "LoadDrumSample", "SliceDrumPad", "SliceClipToDrumPads", "MoveSongSection", "UnfreezeTrack", "RelinkAudio", "SetConvolutionResponse", "PlaceHarmonicMidi", "FreezeTrack", "LoadRackMultisample", "SetRackMacro", "RenameRackMacro", "MapRackMacro", "UnmapRackMacro", "SetRackChannelKeyZone", "RemoveRackChannelKeyZone", "CopySongSection", "SetPluginPreset", "SwapSongSections", "RecordAudioTakes", "SetRackChannelGranular", "SetRackChannelLayers", "AddInstrumentLayer", "RemoveInstrumentLayer", "SetInstrumentLayer", "AddLayerEffect", "RemoveLayerEffect", "SetRackChannelResynthesis", "SetSceneFollowAction", "StoreMacroVariation", "RemoveMacroVariation", "SetClipAudioLoop", "SetClipFollowAction", "SetRackRowLength", "SetRackRowRate", "SetProjectTuning", "RenameMacroVariation"};
inline constexpr std::array<const char*, 190> labels{"Add track", "Delete track", "Move track", "Rename track", "Colour track", "Set track volume", "Set track pan", "Set track mute", "Set track solo", "Create MIDI clip", "Duplicate clip", "Make clip independent", "Add scene", "Duplicate scene", "Move scene", "Rename scene", "Delete scene", "Clear clip", "Paste clip", "Paste linked clip", "Move clip", "New pattern", "Assign rack clip", "Remove audio", "Set master volume", "Import audio", "Set send level", "Set send mode", "Add return", "Rename return", "Remove return", "Set return volume", "Set return pan", "Set return mute", "Add bus", "Rename bus", "Delete bus", "Set bus volume", "Set bus pan", "Set bus mute", "Set bus solo", "Set track output", "Set sidechain", "Insert device", "Remove device", "Move device", "Set device bypass", "Change tempo", "Tempo change", "Move tempo change", "Remove tempo change", "Remove tempo changes", "Time signature change", "Remove time signature change", "Remove time signature changes", "Add channel", "Add synth channel", "Delete channel", "Move channel", "Duplicate channel", "Rename channel", "Change channel volume", "Change channel pan", "Mute channel", "Solo channel", "Route channel", "Change choke group", "Edit step", "Edit step", "Edit channel steps", "Edit channel steps", "Edit channel steps", "Edit channel steps", "Clear channel", "Change pattern length", "Change swing", "Clone pattern", "Clear pattern", "Rename pattern", "Delete pattern", "Change channel sound", "Silence channel", "Change channel instrument", "Change channel instrument", "Paste steps", "Edit channel notes", "Import drum groove", "Load channel sample", "Add marker", "Move marker", "Rename marker", "Colour marker", "Delete marker", "Set loop", "Move clips", "Trim clip start", "Resize clip", "Slip clips", "Delete clips", "Mute clips", "Set clip gain", "Fade clips", "Fade in", "Fade out", "Fade shape", "Remove fades", "Crossfade clips", "Group clips", "Ungroup clips", "Loop clip source", "Reverse clips", "Split", "Duplicate", "Copy clips", "Add Song section", "Edit Song section", "Delete Song section", "Add Song chord", "Edit Song chord", "Delete Song chord", "Change song length", "Comp recording take", "Forget recording take", "Set warp markers", "Add warp marker", "Move warp marker", "Remove warp marker", "Set automation read", "Add automation point", "Move automation point", "Remove automation point", "Place Song clip", "Paste", "Edit notes", "Edit notes", "Slice channel", "Change live sound", "Change launch timing", "Slices on keys", "Toggle step", "Change step pitch", "Change step velocity", "Change track sound", "Import sample to Song", "Arm track", "Change track input", "Change input monitoring", "New clip", "Make placement unique", "Set project key and scale", "Change recording settings", "Clear drum pad", "Edit drum slice", "Load drum sample", "Slice sample to pads", "Slice sample to 8 pads", "Move section and clips", "Unfreeze track", "Relink audio", "Change convolution response", "Create harmonic MIDI clip", "Freeze track", "Load multisample", "Move macro", "Rename macro", "Map macro", "Unmap macro", "Edit key zone", "Remove key zone", "Copy section and clips", "Load plugin preset", "Swap sections", "Record take", "Change granular", "Change layer", "Add instrument layer", "Remove instrument layer", "Change instrument layer", "Add layer FX", "Remove layer FX", "Change resynthesis", "Set scene follow action", "Store macro variation", "Remove macro variation", "Loop clip audio", "Set clip follow action", "Set row length", "Set row rate", "Set tuning", "Rename macro variation"};
static_assert(names.size() == std::variant_size_v<Command> && labels.size() == names.size());

// SetSongClipFadeShape's "edge" argument.
inline const char* fadeEdgeName(timeline::FadeEdge edge) noexcept {
    return edge == timeline::FadeEdge::in ? "in" : edge == timeline::FadeEdge::out ? "out" : "crossfade";
}
inline std::optional<timeline::FadeEdge> fadeEdgeNamed(const juce::String& name) noexcept {
    if (name == "in") return timeline::FadeEdge::in;
    if (name == "out") return timeline::FadeEdge::out;
    if (name == "crossfade") return timeline::FadeEdge::crossfade;
    return std::nullopt;
}

// The name the controller stores for `name` (it trims and caps track names).
inline juce::String trackName(const juce::String& name) { return track_structure::name(name); }

inline juce::String trackTitle(const ProjectDocument& d, int track) {
    return "track " + juce::String(track + 1) + " \"" + d.tracks[static_cast<std::size_t>(track)].name + "\"";
}

inline const char* stageName(RackStage stage) noexcept {
    return stage == RackStage::master ? "master" : stage == RackStage::bus ? "bus" : stage == RackStage::returnTrack ? "return" : "track";
}
inline std::optional<RackStage> stageNamed(const juce::String& name) {
    for (const auto stage : {RackStage::track, RackStage::bus, RackStage::returnTrack, RackStage::master}) if (name == stageName(stage)) return stage;
    return {};
}
inline std::optional<KeySource> keySourceNamed(const juce::String& name) {
    for (const auto from : {KeySource::track, KeySource::trackPostFader, KeySource::bus, KeySource::returnTrack}) if (name == keySourceName(from)) return from;
    return {};
}
inline juce::String rackTitle(const ProjectDocument& d, RackStage stage, int rack) {
    if (stage == RackStage::master) return "the master";
    if (stage == RackStage::track) return trackTitle(d, rack);
    return stage == RackStage::bus ? "bus \"" + d.buses[static_cast<std::size_t>(rack)].name + "\""
                                   : "return \"" + d.returns[static_cast<std::size_t>(rack)].name + "\"";
}
inline juce::String rackTitle(const ProjectDocument& d, const SetSidechain& c) { return rackTitle(d, c.stage, c.rack); }
inline juce::String deviceTitle(const ProjectDocument& d, RackStage stage, int rack, int slot) {
    const auto* found = sidechain_edit::rackOf(d, stage, rack);
    const auto& device = slot == device_edit::instrumentSlot ? found->instrument : found->effects[static_cast<std::size_t>(slot)];
    return pluginDisplayName(device) + (slot == device_edit::instrumentSlot ? " (instrument)" : " (FX " + juce::String(slot + 1) + ")") + " on " + rackTitle(d, stage, rack);
}
inline juce::String keyTitle(const ProjectDocument& d, const SetSidechain& c) {
    if (c.from == KeySource::bus) return "bus \"" + d.buses[static_cast<std::size_t>(c.source)].name + "\"";
    if (c.from == KeySource::returnTrack) return "return \"" + d.returns[static_cast<std::size_t>(c.source)].name + "\"";
    return trackTitle(d, c.source) + (c.from == KeySource::trackPostFader ? " after its fader" : "");
}
} // namespace detail

// The stable name, e.g. "RenameTrack". Scripts, macros and key bindings refer to commands by it.
inline juce::String name(const Command& command) { return detail::names[command.index()]; }
// What the undo menu shows for the command on its own.
inline juce::String label(const Command& command) {
    if (const auto* edit = std::get_if<PlaceHarmonicMidi>(&command))
        return std::holds_alternative<timeline::SongChord>(edit->source)
            ? "Create chord MIDI clip" : "Create section progression MIDI";
    return detail::labels[command.index()];
}

inline std::optional<midi_clip::Edit> midiEdit(const Command& command) {
    if(const auto* c=std::get_if<CreateClip>(&command)) return midi_clip::Edit{midi_clip::Kind::create,c->track,c->scene};
    return {};
}

inline std::optional<rack_command::Edit> rackEdit(const Command& command) {
    if (std::holds_alternative<CreateRackPattern>(command)) return rack_command::Edit{rack_command::Kind::create};
    if (const auto* c = std::get_if<AssignRackClip>(&command)) return rack_command::Edit{rack_command::Kind::assign, c->track, c->scene, c->clip};
    return {};
}

inline std::optional<session_clip::Duplicate> duplicateEdit(const Command& command) {
    if (const auto* c = std::get_if<DuplicateClip>(&command)) return session_clip::Duplicate{c->track, c->scene, c->toTrack, c->toScene, c->linked};
    return {};
}

inline std::optional<session_clip::Move> moveEdit(const Command& command) {
    if (const auto* c = std::get_if<MoveClip>(&command)) return session_clip::Move{c->track, c->scene, c->toTrack, c->toScene};
    return {};
}

inline std::optional<clipboard_clip::Edit> clipboardEdit(const Command& command) {
    using Kind = clipboard_clip::Kind;
    if (const auto* c = std::get_if<PasteClip>(&command)) return clipboard_clip::Edit{Kind::paste, c->track, c->scene};
    if (const auto* c = std::get_if<PasteLinkedClip>(&command)) return clipboard_clip::Edit{Kind::link, c->track, c->scene};
    if (const auto* c = std::get_if<MakeClipUnique>(&command)) return clipboard_clip::Edit{Kind::unique, c->track, c->scene};
    return {};
}

inline std::optional<return_edit::Edit> returnEdit(const Command& command) {
    using Kind = return_edit::Kind;
    if (std::holds_alternative<CreateReturn>(command)) return return_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameReturn>(&command)) return return_edit::Edit{Kind::rename, c->returnSlot, c->name};
    if (const auto* c = std::get_if<DeleteReturn>(&command)) return return_edit::Edit{Kind::remove, c->returnSlot};
    return {};
}

inline std::optional<bus_edit::Edit> busEdit(const Command& command) {
    using Kind = bus_edit::Kind;
    if (std::holds_alternative<CreateBus>(command)) return bus_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameBus>(&command)) return bus_edit::Edit{Kind::rename, c->bus, c->name};
    if (const auto* c = std::get_if<DeleteBus>(&command)) return bus_edit::Edit{Kind::remove, c->bus};
    return {};
}

inline std::optional<device_edit::Edit> deviceEdit(const Command& command) {
    using Kind = device_edit::Kind;
    if (const auto* c = std::get_if<InsertDevice>(&command)) return device_edit::Edit{Kind::insert, c->stage, c->rack, c->slot, -1, false, c->device};
    if (const auto* c = std::get_if<RemoveDevice>(&command)) return device_edit::Edit{Kind::remove, c->stage, c->rack, c->slot};
    if (const auto* c = std::get_if<MoveDevice>(&command)) return device_edit::Edit{Kind::move, c->stage, c->rack, c->slot, c->to};
    if (const auto* c = std::get_if<SetDeviceBypass>(&command)) return device_edit::Edit{Kind::bypass, c->stage, c->rack, c->slot, -1, c->bypassed};
    if (const auto* c = std::get_if<AddInstrumentLayer>(&command))
        return device_edit::Edit{Kind::addLayer, RackStage::track, c->track, -1, -1, false, c->device, c->low, c->high, static_cast<float>(c->gain), c->velocityLow, c->velocityHigh, c->transpose};
    if (const auto* c = std::get_if<RemoveInstrumentLayer>(&command)) return device_edit::Edit{Kind::removeLayer, RackStage::track, c->track, c->layer};
    if (const auto* c = std::get_if<SetInstrumentLayer>(&command))
        return device_edit::Edit{Kind::setLayer, RackStage::track, c->track, c->layer, -1, false, {}, c->low, c->high, static_cast<float>(c->gain), c->velocityLow, c->velocityHigh, c->transpose};
    if (const auto* c = std::get_if<AddLayerEffect>(&command)) return device_edit::Edit{Kind::addLayerEffect, RackStage::track, c->track, c->layer, -1, false, c->device};
    if (const auto* c = std::get_if<RemoveLayerEffect>(&command)) return device_edit::Edit{Kind::removeLayerEffect, RackStage::track, c->track, c->layer, c->effect};
    return {};
}

inline std::optional<macro_edit::Edit> macroEdit(const Command& command) {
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
    if (const auto* c = std::get_if<UnmapRackMacro>(&command)) { e.kind = Kind::unmap; e.stage = c->stage; e.rack = c->rack; e.macro = c->macro; e.target = {c->instance, c->parameter}; return e; }
    if (const auto* c = std::get_if<StoreMacroVariation>(&command)) { e.kind = Kind::storeVariation; e.stage = c->stage; e.rack = c->rack; e.name = c->name; e.variation = c->variation; return e; }
    if (const auto* c = std::get_if<RemoveMacroVariation>(&command)) { e.kind = Kind::removeVariation; e.stage = c->stage; e.rack = c->rack; e.variation = c->variation; return e; }
    if (const auto* c = std::get_if<RenameMacroVariation>(&command)) { e.kind = Kind::renameVariation; e.stage = c->stage; e.rack = c->rack; e.variation = c->variation; e.name = c->name; return e; }
    return std::nullopt;
}
inline std::optional<sidechain_edit::Edit> sidechainEdit(const Command& command) {
    if (const auto* c = std::get_if<SetSidechain>(&command)) return sidechain_edit::Edit{c->stage, c->rack, c->effect, c->from, c->source};
    return {};
}

inline std::optional<tempo_edit::Edit> tempoEdit(const Command& command) {
    using Kind = tempo_edit::Kind;
    tempo_edit::Edit e;
    if (const auto* c = std::get_if<SetTempo>(&command)) { e.kind = Kind::projectTempo; e.bpm = c->bpm; return e; }
    if (const auto* c = std::get_if<SetTempoChange>(&command)) { e.kind = Kind::setChange; e.tick = c->tick; e.changeBpm = c->bpm; return e; }
    if (const auto* c = std::get_if<MoveTempoChange>(&command)) { e.kind = Kind::moveChange; e.tick = c->tick; e.to = c->to; return e; }
    if (const auto* c = std::get_if<RemoveTempoChange>(&command)) { e.kind = Kind::removeChange; e.tick = c->tick; return e; }
    if (std::holds_alternative<ClearTempoChanges>(command)) { e.kind = Kind::clearChanges; return e; }
    if (const auto* c = std::get_if<SetMeterChange>(&command)) { e.kind = Kind::setMeter; e.bar = c->bar; e.numerator = c->numerator; e.denominator = c->denominator; return e; }
    if (const auto* c = std::get_if<RemoveMeterChange>(&command)) { e.kind = Kind::removeMeter; e.bar = c->bar; return e; }
    if (std::holds_alternative<ClearMeterChanges>(command)) { e.kind = Kind::clearMeters; return e; }
    return std::nullopt;
}

// The drum pad commands as the reducer's edit.
inline std::optional<drum_pad::Edit> drumPadEdit(const Command& command) {
    drum_pad::Edit e;
    if (const auto* c = std::get_if<ClearDrumPad>(&command)) { e.kind = drum_pad::Kind::clear; e.track = c->track; e.pad = c->pad; return e; }
    if (const auto* c = std::get_if<SetDrumPadSlice>(&command)) { e.kind = drum_pad::Kind::range; e.track = c->track; e.pad = c->pad; e.range = {c->start, c->end}; return e; }
    if (const auto* c = std::get_if<LoadDrumSample>(&command)) { e.kind = drum_pad::Kind::load; e.track = c->track; e.pad = c->pad; e.path = c->path; e.clip = c->clip; return e; }
    if (const auto* c = std::get_if<SliceDrumPad>(&command)) { e.kind = drum_pad::Kind::slice; e.track = c->track; e.pad = c->pad; e.bounds = c->bounds; return e; }
    if (const auto* c = std::get_if<SliceClipToDrumPads>(&command)) { e.kind = drum_pad::Kind::clip; e.track = c->track; e.scene = c->scene; return e; }
    return std::nullopt;
}
inline std::optional<rack_channel::Edit> rackChannelEdit(const Command& command) {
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
    if (const auto* c = std::get_if<SetRackChannelGranular>(&command)) {
        e.kind = Kind::granular; e.channel = c->channel;
        e.granular = {c->on, static_cast<float>(c->position), static_cast<float>(c->grainMs), static_cast<float>(c->density), static_cast<float>(c->spray)};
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
    if (const auto* c = std::get_if<SetRackChannelSynth>(&command)) { e.kind = Kind::synth; e.channel = c->channel; e.value = c->preset; return e; }
    if (const auto* c = std::get_if<SetRackChannelPlugin>(&command)) { e.kind = Kind::plugin; e.channel = c->channel; e.description = c->description; e.text = c->name; e.instance = c->instance; return e; }
    if (const auto* c = std::get_if<LoadRackSample>(&command)) { e.kind = Kind::sample; e.channel = c->channel; e.description = c->path; e.text = c->name; return e; }
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) { e.kind = Kind::multisample; e.channel = c->channel; e.files = c->paths; e.text = c->name; return e; }
    if (const auto* c = std::get_if<SliceRackChannel>(&command)) { e.kind = Kind::slice; e.channel = c->channel; e.bounds = c->bounds; return e; }
    if (const auto* c = std::get_if<SetRackChannelKeySlices>(&command)) { e.kind = Kind::keys; e.channel = c->channel; e.bounds = c->bounds; e.value = c->firstKey; return e; }
    if (const auto* c = std::get_if<SetRackChannelKeyZone>(&command)) { e.kind = Kind::zone; e.channel = c->channel; e.zone = c->zone; e.low = c->low; e.high = c->high; e.root = c->root; e.frameStart = c->start; e.frameEnd = c->end; return e; }
    if (const auto* c = std::get_if<RemoveRackChannelKeyZone>(&command)) { e.kind = Kind::removeZone; e.channel = c->channel; e.zone = c->zone; return e; }
    return std::nullopt;
}

inline std::optional<song_clip::Edit> songClipEdit(const Command& command) {
    using Kind = song_clip::Kind;
    song_clip::Edit e;
    if (const auto* c = std::get_if<MoveSongClips>(&command)) { e.kind = Kind::move; e.clips = c->clips; e.ticks = c->ticks; e.lanes = c->lanes; return e; }
    if (const auto* c = std::get_if<TrimSongClipStart>(&command)) { e.kind = Kind::trimStart; e.clips = {c->clip}; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<TrimSongClipEnd>(&command)) { e.kind = Kind::trimEnd; e.clips = {c->clip}; e.ticks = c->tick; return e; }
    if (const auto* c = std::get_if<SlipSongClips>(&command)) { e.kind = Kind::slip; e.clips = c->clips; e.ticks = c->ticks; return e; }
    if (const auto* c = std::get_if<DeleteSongClips>(&command)) { e.kind = Kind::remove; e.clips = c->clips; return e; }
    if (const auto* c = std::get_if<SetSongClipsMuted>(&command)) { e.kind = Kind::mute; e.clips = c->clips; e.on = c->muted; return e; }
    if (const auto* c = std::get_if<SetSongClipGain>(&command)) { e.kind = Kind::gain; e.clips = c->clips; e.gain = c->gain; return e; }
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
    if (const auto* c = std::get_if<DuplicateSongClips>(&command)) { e.kind = Kind::duplicate; e.clips = c->clips; return e; }
    if (const auto* c = std::get_if<CopySongClips>(&command)) { e.kind = Kind::copy; e.clips = c->clips; e.ticks = c->ticks; e.lanes = c->lanes; return e; }
    if (const auto* c = std::get_if<CompSongTake>(&command)) { e.kind = Kind::comp; e.take = c->take; e.ticks = c->start; e.end = c->end; return e; }
    if (const auto* c = std::get_if<ForgetSongTake>(&command)) { e.kind = Kind::forget; e.take = c->take; return e; }
    if (const auto* c = std::get_if<SetSongClipWarp>(&command)) { e.kind = Kind::setWarp; e.clips = {c->clip}; e.warp = c->markers; return e; }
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

inline std::optional<automation_edit::Edit> automationEdit(const Command& command) {
    using Kind = automation_edit::Kind;
    automation_edit::Edit e;
    if (const auto* c = std::get_if<SetAutomationRead>(&command)) { e.kind = Kind::setRead; e.lane = c->lane; e.enabled = c->enabled; return e; }
    if (const auto* c = std::get_if<AddAutomationPoint>(&command)) { e.kind = Kind::addPoint; e.lane = c->lane; e.point = {c->tick, c->value, c->curve}; return e; }
    if (const auto* c = std::get_if<MoveAutomationPoint>(&command)) { e.kind = Kind::movePoint; e.lane = c->lane; e.from = c->from; e.point = {c->tick, c->value, c->curve}; return e; }
    if (const auto* c = std::get_if<RemoveAutomationPoint>(&command)) { e.kind = Kind::removePoint; e.lane = c->lane; e.from = c->tick; return e; }
    return std::nullopt;
}
inline std::optional<song_edit::Edit> songEdit(const Command& command) {
    using Kind = song_edit::Kind;
    song_edit::Edit e;
    if (const auto* c = std::get_if<AddSongMarker>(&command)) { e.kind = Kind::addMarker; e.marker = c->marker; e.tick = c->tick; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<MoveSongMarker>(&command)) { e.kind = Kind::moveMarker; e.marker = c->marker; e.tick = c->tick; return e; }
    if (const auto* c = std::get_if<RenameSongMarker>(&command)) { e.kind = Kind::renameMarker; e.marker = c->marker; e.name = c->name.toStdString(); return e; }
    if (const auto* c = std::get_if<ColourSongMarker>(&command)) { e.kind = Kind::colourMarker; e.marker = c->marker; e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<RemoveSongMarker>(&command)) { e.kind = Kind::removeMarker; e.marker = c->marker; return e; }
    if (const auto* c = std::get_if<SetSongLoop>(&command)) { e.kind = Kind::setLoop; e.tick = c->start; e.end = c->end; e.enabled = c->enabled; return e; }
    if (const auto* c = std::get_if<SetSongLength>(&command)) { e.kind = Kind::setLength; e.bars = c->bars; return e; }
    if (const auto* c = std::get_if<AddSongSection>(&command)) { e.kind = Kind::addSection; e.marker = c->section; e.tick = c->start; e.end = c->end; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<EditSongSection>(&command)) { e.kind = Kind::editSection; e.marker = c->section; e.tick = c->start; e.end = c->end; e.name = c->name.toStdString(); e.colour = c->colour; return e; }
    if (const auto* c = std::get_if<RemoveSongSection>(&command)) { e.kind = Kind::removeSection; e.marker = c->section; return e; }
    if (const auto* c = std::get_if<AddSongChord>(&command)) { e.kind = Kind::addChord; e.marker = c->chord; e.tick = c->start; e.end = c->end; e.root = c->root; e.quality = c->quality; return e; }
    if (const auto* c = std::get_if<EditSongChord>(&command)) { e.kind = Kind::editChord; e.marker = c->chord; e.tick = c->start; e.end = c->end; e.root = c->root; e.quality = c->quality; return e; }
    if (const auto* c = std::get_if<RemoveSongChord>(&command)) { e.kind = Kind::removeChord; e.marker = c->chord; return e; }
    return std::nullopt;
}

inline std::optional<clip_notes::Edit> clipNotesEdit(const Command& command) {
    clip_notes::Edit e;
    if (const auto* c = std::get_if<SetClipNotes>(&command)) { e.kind = clip_notes::Kind::cell; e.track = c->track; e.scene = c->scene; e.notes = c->notes; return e; }
    if (const auto* c = std::get_if<SetPlacementClipNotes>(&command)) { e.kind = clip_notes::Kind::placement; e.placement = c->placement; e.notes = c->notes; return e; }
    return std::nullopt;
}
inline std::optional<rack_pattern::Edit> rackPatternEdit(const Command& command) {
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
    if (const auto* c = std::get_if<ClearRackPattern>(&command)) { e.kind = Kind::clear; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<RenameRackPattern>(&command)) { e.kind = Kind::rename; e.pattern = c->pattern; e.text = c->name; return e; }
    if (const auto* c = std::get_if<DeleteRackPattern>(&command)) { e.kind = Kind::remove; e.pattern = c->pattern; return e; }
    if (const auto* c = std::get_if<PasteRackSteps>(&command)) { e.kind = Kind::paste; e.pattern = c->pattern; e.channel = c->channel; e.row = c->row; return e; }
    if (const auto* c = std::get_if<SetRackChannelNotes>(&command)) { e.kind = Kind::notes; e.pattern = c->pattern; e.channel = c->channel; e.notes = c->notes; return e; }
    if (const auto* c = std::get_if<ImportRackGroove>(&command)) { e.kind = Kind::groove; e.groove = c->groove; e.text = c->name; return e; }
    return std::nullopt;
}

inline std::optional<track_structure::Edit> trackStructureEdit(const Command& command) {
    using Kind = track_structure::Kind;
    if (std::holds_alternative<CreateTrack>(command)) return track_structure::Edit{Kind::create};
    if (const auto* c = std::get_if<DeleteTrack>(&command)) return track_structure::Edit{Kind::remove,c->track};
    if (const auto* c = std::get_if<MoveTrack>(&command)) return track_structure::Edit{Kind::move,c->track,c->to};
    if (const auto* c = std::get_if<RenameTrack>(&command)) return track_structure::Edit{Kind::rename,c->track,-1,c->name};
    if (const auto* c = std::get_if<ColorTrack>(&command)) return track_structure::Edit{Kind::colour,c->track,-1,{},c->colour};
    return std::nullopt;
}
inline std::optional<scene_edit::Edit> sceneEdit(const Command& command) {
    using Kind = scene_edit::Kind;
    if (std::holds_alternative<CreateScene>(command)) return scene_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<DuplicateScene>(&command)) return scene_edit::Edit{Kind::duplicate, c->scene};
    if (const auto* c = std::get_if<MoveScene>(&command)) return scene_edit::Edit{Kind::move, c->scene, c->to};
    if (const auto* c = std::get_if<RenameScene>(&command)) return scene_edit::Edit{Kind::rename, c->scene, -1, c->name};
    if (const auto* c = std::get_if<DeleteScene>(&command)) return scene_edit::Edit{Kind::remove, c->scene};
    if (const auto* c = std::get_if<SetSceneFollowAction>(&command)) return scene_edit::Edit{Kind::follow, c->scene, -1, {}, SceneFollow{c->action, c->bars}};
    return {};
}

// Why `command` cannot be applied to `d`, or an empty string when it can.
inline juce::String refusal(const ProjectDocument& d, const Command& command, const clipboard_clip::Clipboard* clipboard = nullptr) {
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

// One line saying what `command` does to `d` (call before applying it).
inline juce::String describe(const ProjectDocument& d, const Command& command) {
    auto returnName = [&](int r) { return "\"" + d.returns[static_cast<std::size_t>(r)].name + "\""; };
    auto busName = [&](int b) { return "\"" + d.buses[static_cast<std::size_t>(b)].name + "\""; };
    if (const auto edit = clipNotesEdit(command)) {
        const int count = edit->notes != nullptr ? static_cast<int>(edit->notes->count) : 0;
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
            return "tick " + juce::String(p.tick) + ", value " + juce::String(p.value, 3) + (p.curve == automation::Curve::hold ? ", held" : "");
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

// Applies `command` to a document on its own, exactly as the controller's
// operation changes the document (the engine is not involved). Returns the
// refusal, or an empty string when it was applied.
inline juce::String applyTo(ProjectDocument& d, const Command& command, const clipboard_clip::Clipboard* clipboard = nullptr) {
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

// The command's arguments as an object, e.g. {"track": 2, "name": "Bass"}.
inline juce::var arguments(const Command& command) {
    auto* object = new juce::DynamicObject();
    juce::var result(object);
    if (const auto* c = std::get_if<SetTrackOutput>(&command)) { object->setProperty("track", c->track); object->setProperty("bus", c->bus); return result; }
    if (const auto* c = std::get_if<AddRackChannel>(&command)) { object->setProperty("sound", c->sound); return result; }
    if (const auto* c = std::get_if<AddRackSynthChannel>(&command)) { object->setProperty("preset", c->preset); return result; }
    if (const auto* c = std::get_if<RemoveRackChannel>(&command)) { object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<MoveRackChannel>(&command)) { object->setProperty("channel", c->channel); object->setProperty("to", c->to); return result; }
    if (const auto* c = std::get_if<DuplicateRackChannel>(&command)) { object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<RenameRackChannel>(&command)) { object->setProperty("channel", c->channel); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<SetRackChannelVolume>(&command)) { object->setProperty("channel", c->channel); object->setProperty("volume", c->volume); return result; }
    if (const auto* c = std::get_if<SetRackChannelPan>(&command)) { object->setProperty("channel", c->channel); object->setProperty("pan", c->pan); return result; }
    if (const auto* c = std::get_if<SetRackChannelMute>(&command)) { object->setProperty("channel", c->channel); object->setProperty("muted", c->muted); return result; }
    if (const auto* c = std::get_if<SetRackChannelSolo>(&command)) { object->setProperty("channel", c->channel); object->setProperty("soloed", c->soloed); return result; }
    if (const auto* c = std::get_if<SetRackChannelOutput>(&command)) { object->setProperty("channel", c->channel); object->setProperty("output", c->output); return result; }
    if (const auto* c = std::get_if<SetRackChannelChoke>(&command)) { object->setProperty("channel", c->channel); object->setProperty("group", c->group); return result; }
    if (const auto* c = std::get_if<AddInstrumentLayer>(&command)) {
        object->setProperty("track", c->track); object->setProperty("description", c->device.descriptionXml);
        object->setProperty("low", c->low); object->setProperty("high", c->high); object->setProperty("gain", c->gain);
        object->setProperty("velocityLow", c->velocityLow); object->setProperty("velocityHigh", c->velocityHigh);
        object->setProperty("transpose", c->transpose); return result;
    }
    if (const auto* c = std::get_if<RemoveInstrumentLayer>(&command)) { object->setProperty("track", c->track); object->setProperty("layer", c->layer); return result; }
    if (const auto* c = std::get_if<AddLayerEffect>(&command)) {
        object->setProperty("track", c->track); object->setProperty("layer", c->layer); object->setProperty("description", c->device.descriptionXml); return result;
    }
    if (const auto* c = std::get_if<RemoveLayerEffect>(&command)) {
        object->setProperty("track", c->track); object->setProperty("layer", c->layer); object->setProperty("effect", c->effect); return result;
    }
    if (const auto* c = std::get_if<SetInstrumentLayer>(&command)) {
        object->setProperty("track", c->track); object->setProperty("layer", c->layer);
        object->setProperty("low", c->low); object->setProperty("high", c->high); object->setProperty("gain", c->gain);
        object->setProperty("velocityLow", c->velocityLow); object->setProperty("velocityHigh", c->velocityHigh);
        object->setProperty("transpose", c->transpose); return result;
    }
    if (const auto* c = std::get_if<SetRackChannelLayers>(&command)) {
        object->setProperty("channel", c->channel);
        juce::Array<juce::var> members; for (const int row : c->members) members.add(row);
        object->setProperty("members", members);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelGranular>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("on", c->on); object->setProperty("position", c->position);
        object->setProperty("grainMs", c->grainMs); object->setProperty("density", c->density); object->setProperty("spray", c->spray);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelResynthesis>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("on", c->on); object->setProperty("position", c->position);
        object->setProperty("fundamental", c->fundamental);
        juce::Array<juce::var> partials; for (const double a : c->partials) partials.add(a);
        object->setProperty("partials", partials);
        return result;
    }
    if (const auto* c = std::get_if<SetRackStep>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("step", c->step); object->setProperty("on", c->on); return result; }
    if (const auto* c = std::get_if<SetRackStepValue>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("step", c->step); object->setProperty("field", c->field); object->setProperty("value", c->value); return result; }
    if (const auto* c = std::get_if<FillRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("every", c->every); return result; }
    if (const auto* c = std::get_if<RotateRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("distance", c->distance); return result; }
    if (const auto* c = std::get_if<ReverseRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<RepeatRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("period", c->period); return result; }
    if (const auto* c = std::get_if<ClearRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetRackPatternLength>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("length", c->length); return result; }
    if (const auto* c = std::get_if<SetRackRowLength>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("length", c->length); return result; }
    if (const auto* c = std::get_if<SetRackRowRate>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); object->setProperty("rate", c->rate); return result; }
    if (const auto* c = std::get_if<SetRackSwing>(&command)) { object->setProperty("amount", c->amount); return result; }
    if (const auto* c = std::get_if<CloneRackPattern>(&command)) { object->setProperty("pattern", c->pattern); return result; }
    if (const auto* c = std::get_if<ClearRackPattern>(&command)) { object->setProperty("pattern", c->pattern); return result; }
    if (const auto* c = std::get_if<RenameRackPattern>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<DeleteRackPattern>(&command)) { object->setProperty("pattern", c->pattern); return result; }
    if (const auto* c = std::get_if<SetRackChannelSound>(&command)) { object->setProperty("channel", c->channel); object->setProperty("sound", c->sound); return result; }
    if (const auto* c = std::get_if<SilenceRackChannel>(&command)) { object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetRackChannelSynth>(&command)) { object->setProperty("channel", c->channel); object->setProperty("preset", c->preset); return result; }
    if (const auto* c = std::get_if<SetRackChannelPlugin>(&command)) { object->setProperty("channel", c->channel); object->setProperty("description", c->description); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<PasteRackSteps>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetRackChannelNotes>(&command)) { object->setProperty("pattern", c->pattern); object->setProperty("channel", c->channel); return result; }
    if (const auto* c = std::get_if<SetClipNotes>(&command)) { object->setProperty("track", c->track); object->setProperty("scene", c->scene); object->setProperty("notes", c->notes != nullptr ? static_cast<int>(c->notes->count) : 0); return result; }
    if (const auto* c = std::get_if<SetPlacementClipNotes>(&command)) { object->setProperty("placement", static_cast<juce::int64>(c->placement)); object->setProperty("notes", c->notes != nullptr ? static_cast<int>(c->notes->count) : 0); return result; }
    if (const auto* c = std::get_if<SliceRackChannel>(&command)) {
        object->setProperty("channel", c->channel);
        juce::Array<juce::var> bounds;
        for (const auto b : c->bounds) bounds.add(static_cast<juce::int64>(b));
        object->setProperty("bounds", bounds);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelKeySlices>(&command)) {
        object->setProperty("channel", c->channel);
        juce::Array<juce::var> bounds;
        for (const auto b : c->bounds) bounds.add(static_cast<juce::int64>(b));
        object->setProperty("bounds", bounds);
        object->setProperty("firstKey", c->firstKey);
        return result;
    }
    if (const auto* c = std::get_if<SetRackChannelKeyZone>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("zone", c->zone);
        object->setProperty("low", c->low); object->setProperty("high", c->high); object->setProperty("root", c->root);
        if (c->start >= 0 || c->end >= 0) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); }
        return result;
    }
    if (const auto* c = std::get_if<RemoveRackChannelKeyZone>(&command)) { object->setProperty("channel", c->channel); object->setProperty("zone", c->zone); return result; }
    if (const auto* c = std::get_if<ImportRackGroove>(&command)) { object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<LoadRackSample>(&command)) { object->setProperty("channel", c->channel); object->setProperty("path", c->path); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<LoadRackMultisample>(&command)) {
        object->setProperty("channel", c->channel); object->setProperty("name", c->name);
        juce::Array<juce::var> paths;
        for (const auto& path : c->paths) paths.add(path);
        object->setProperty("paths", paths);
        return result;
    }
    if (const auto* c = std::get_if<SetTempo>(&command)) { object->setProperty("bpm", c->bpm); return result; }
    if (const auto* c = std::get_if<SetTempoChange>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); object->setProperty("bpm", c->bpm); return result; }
    if (const auto* c = std::get_if<MoveTempoChange>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); object->setProperty("to", static_cast<juce::int64>(c->to)); return result; }
    if (const auto* c = std::get_if<RemoveTempoChange>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); return result; }
    if (std::holds_alternative<ClearTempoChanges>(command) || std::holds_alternative<ClearMeterChanges>(command)) return result;
    if (const auto* c = std::get_if<SetMeterChange>(&command)) { object->setProperty("bar", c->bar); object->setProperty("numerator", c->numerator); object->setProperty("denominator", c->denominator); return result; }
    if (const auto* c = std::get_if<RemoveMeterChange>(&command)) { object->setProperty("bar", c->bar); return result; }
    if (const auto* c = std::get_if<AddSongMarker>(&command)) { object->setProperty("tick", static_cast<juce::int64>(c->tick)); object->setProperty("name", c->name); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<MoveSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("tick", static_cast<juce::int64>(c->tick)); return result; }
    if (const auto* c = std::get_if<RenameSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<ColourSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<RemoveSongMarker>(&command)) { object->setProperty("marker", static_cast<juce::int64>(c->marker)); return result; }
    if (const auto* c = std::get_if<AddSongSection>(&command)) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("name", c->name); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<EditSongSection>(&command)) { object->setProperty("section", static_cast<juce::int64>(c->section)); object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("name", c->name); object->setProperty("colour", c->colour); return result; }
    if (const auto* c = std::get_if<RemoveSongSection>(&command)) { object->setProperty("section", static_cast<juce::int64>(c->section)); return result; }
    if (const auto* c = std::get_if<AddSongChord>(&command)) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("root", c->root); object->setProperty("quality", static_cast<int>(c->quality)); return result; }
    if (const auto* c = std::get_if<EditSongChord>(&command)) { object->setProperty("chord", static_cast<juce::int64>(c->chord)); object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("root", c->root); object->setProperty("quality", static_cast<int>(c->quality)); return result; }
    if (const auto* c = std::get_if<RemoveSongChord>(&command)) { object->setProperty("chord", static_cast<juce::int64>(c->chord)); return result; }
    if (const auto* c = std::get_if<SetSongLoop>(&command)) { object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); object->setProperty("enabled", c->enabled); return result; }
    if (const auto* c = std::get_if<SetSongLength>(&command)) { object->setProperty("bars", c->bars); return result; }
    if (const auto edit = automationEdit(command)) {
        const auto& r = edit->lane;
        if (r.isMacro()) {
            object->setProperty("stage", detail::stageName(r.stage)); object->setProperty("rack", r.rack); object->setProperty("macro", r.macro);
        } else if (r.isPlugin()) {
            object->setProperty("instance", juce::String(static_cast<juce::uint64>(r.plugin.instance)));
            object->setProperty("parameterId", juce::String::fromUTF8(r.plugin.parameterId.c_str()));
        } else { object->setProperty("track", r.track); object->setProperty("parameter", juce::String(automation_edit::parameterName(r.parameter))); }
        using Kind = automation_edit::Kind;
        if (edit->kind == Kind::setRead) object->setProperty("enabled", edit->enabled);
        if (edit->kind == Kind::movePoint) object->setProperty("from", static_cast<juce::int64>(edit->from));
        if (edit->kind == Kind::removePoint) object->setProperty("tick", static_cast<juce::int64>(edit->from));
        if (edit->kind == Kind::addPoint || edit->kind == Kind::movePoint) {
            object->setProperty("tick", static_cast<juce::int64>(edit->point.tick));
            object->setProperty("value", static_cast<double>(edit->point.value));
            object->setProperty("curve", static_cast<int>(edit->point.curve));
        }
        return result;
    }
    if (const auto* c = std::get_if<CompSongTake>(&command)) { object->setProperty("take", static_cast<juce::int64>(c->take)); object->setProperty("start", static_cast<juce::int64>(c->start)); object->setProperty("end", static_cast<juce::int64>(c->end)); return result; }
    if (const auto* c = std::get_if<ForgetSongTake>(&command)) { object->setProperty("take", static_cast<juce::int64>(c->take)); return result; }
    if (const auto edit = songClipEdit(command)) {
        using Kind = song_clip::Kind;
        const auto id = [](std::uint32_t v) { return juce::var(static_cast<juce::int64>(v)); };
        if (edit->kind == Kind::swapSections) {
            object->setProperty("first", id(edit->section)); object->setProperty("second", id(edit->other));
            return result;
        }
        if (edit->kind == Kind::moveSection || edit->kind == Kind::copySection) {
            object->setProperty("section", id(edit->section)); object->setProperty("start", static_cast<juce::int64>(edit->ticks));
            return result;
        }
        if (edit->kind == Kind::paste) {
            object->setProperty("at", static_cast<juce::int64>(edit->ticks)); object->setProperty("lanes", edit->lanes);
            object->setProperty("clips", edit->pasted != nullptr ? static_cast<int>(edit->pasted->clips.regions.size()) : 0);
            return result;
        }
        if (edit->kind == Kind::place) {
            object->setProperty("row", edit->row); object->setProperty("source", edit->source);
            object->setProperty("start", static_cast<juce::int64>(edit->ticks));
            if (edit->length != 0) object->setProperty("length", static_cast<juce::int64>(edit->length));
            return result;
        }
        if (edit->kind == Kind::crossfade) {
            object->setProperty("left", id(edit->clips[0])); object->setProperty("right", id(edit->clips[1]));
            object->setProperty("ticks", static_cast<juce::int64>(edit->ticks)); return result;
        }
        if (song_clip::warpEdit(edit->kind)) {
            object->setProperty("clip", id(edit->clips[0]));
            if (edit->kind == Kind::setWarp) {
                juce::Array<juce::var> markers;
                for (const auto& m : edit->warp) {
                    auto* marker = new juce::DynamicObject;
                    marker->setProperty("tick", static_cast<juce::int64>(m.tick)); marker->setProperty("seconds", m.seconds);
                    markers.add(juce::var(marker));
                }
                object->setProperty("markers", markers);
            }
            if (edit->kind == Kind::moveWarp || edit->kind == Kind::removeWarp) object->setProperty("marker", edit->index);
            if (edit->kind == Kind::addWarp || edit->kind == Kind::moveWarp) object->setProperty("tick", static_cast<juce::int64>(edit->ticks));
            return result;
        }
        if (song_clip::oneClip(edit->kind)) {
            object->setProperty("clip", id(edit->clips[0]));
            object->setProperty(edit->kind == Kind::trimStart || edit->kind == Kind::trimEnd ? "tick" : "ticks", static_cast<juce::int64>(edit->ticks));
            return result;
        }
        juce::Array<juce::var> list;
        for (const auto v : edit->clips) list.add(id(v));
        object->setProperty("clips", list);
        switch (edit->kind) {
        case Kind::move: case Kind::copy: object->setProperty("ticks", static_cast<juce::int64>(edit->ticks)); object->setProperty("lanes", edit->lanes); break;
        case Kind::split: object->setProperty("tick", static_cast<juce::int64>(edit->ticks)); break;
        case Kind::slip: object->setProperty("ticks", static_cast<juce::int64>(edit->ticks)); break;
        case Kind::mute: object->setProperty("muted", edit->on); break;
        case Kind::gain: object->setProperty("gain", edit->gain); break;
        case Kind::fades: object->setProperty("fadeIn", static_cast<juce::int64>(edit->ticks)); object->setProperty("fadeOut", static_cast<juce::int64>(edit->fadeOut)); break;
        case Kind::fadeShape: object->setProperty("edge", detail::fadeEdgeName(edit->edge)); object->setProperty("curve", static_cast<int>(edit->curve)); break;
        case Kind::loopSource: object->setProperty("looped", edit->on); break;
        case Kind::reverse: object->setProperty("reversed", edit->on); break;
        default: break;
        }
        return result;
    }
    if (const auto* c = std::get_if<SetSidechain>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("effect", c->effect);
        object->setProperty("from", keySourceName(c->from)); object->setProperty("source", c->source); return result;
    }
    if (const auto* c = std::get_if<InsertDevice>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot);
        object->setProperty("description", c->device.descriptionXml); return result;
    }
    if (const auto* c = std::get_if<RemoveDevice>(&command)) { object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); return result; }
    if (const auto* c = std::get_if<MoveDevice>(&command)) { object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); object->setProperty("to", c->to); return result; }
    if (const auto* c = std::get_if<StoreMacroVariation>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("name", c->name);
        if (c->variation != -1) object->setProperty("variation", c->variation);
        return result;
    }
    if (const auto* c = std::get_if<RemoveMacroVariation>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("variation", c->variation); return result;
    }
    if (const auto* c = std::get_if<RenameMacroVariation>(&command)) {
        object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack);
        object->setProperty("variation", c->variation); object->setProperty("name", c->name); return result;
    }
    if (const auto edit = macroEdit(command)) {
        object->setProperty("stage", detail::stageName(edit->stage)); object->setProperty("rack", edit->rack); object->setProperty("macro", edit->macro);
        if (const auto* c = std::get_if<SetRackMacro>(&command)) object->setProperty("value", c->value);
        if (const auto* c = std::get_if<RenameRackMacro>(&command)) object->setProperty("name", c->name);
        if (const auto* c = std::get_if<MapRackMacro>(&command)) {
            object->setProperty("instance", instanceIdString(c->instance)); object->setProperty("parameter", c->parameter);
            object->setProperty("from", c->from); object->setProperty("to", c->to);
        }
        if (const auto* c = std::get_if<UnmapRackMacro>(&command)) { object->setProperty("instance", instanceIdString(c->instance)); object->setProperty("parameter", c->parameter); }
        return result;
    }
    if (const auto* c = std::get_if<SetDeviceBypass>(&command)) { object->setProperty("stage", detail::stageName(c->stage)); object->setProperty("rack", c->rack); object->setProperty("slot", c->slot); object->setProperty("bypassed", c->bypassed); return result; }
    if (const auto* c = std::get_if<SetTrackSend>(&command)) { object->setProperty("track", c->track); object->setProperty("return", c->returnSlot); object->setProperty("level", c->level); return result; }
    if (const auto* c = std::get_if<SetTrackSendMode>(&command)) { object->setProperty("track", c->track); object->setProperty("return", c->returnSlot); object->setProperty("preFader", c->preFader); return result; }
    if (const auto* c = std::get_if<RenameReturn>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<SetReturnVolume>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("gain", c->gain); return result; }
    if (const auto* c = std::get_if<SetReturnPan>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("pan", c->pan); return result; }
    if (const auto* c = std::get_if<SetReturnMute>(&command)) { object->setProperty("return", c->returnSlot); object->setProperty("muted", c->muted); return result; }
    if (const auto* c = std::get_if<RenameBus>(&command)) { object->setProperty("bus", c->bus); object->setProperty("name", c->name); return result; }
    if (const auto* c = std::get_if<DeleteBus>(&command)) { object->setProperty("bus", c->bus); return result; }
    if (const auto* c = std::get_if<SetBusVolume>(&command)) { object->setProperty("bus", c->bus); object->setProperty("gain", c->gain); return result; }
    if (const auto* c = std::get_if<SetBusPan>(&command)) { object->setProperty("bus", c->bus); object->setProperty("pan", c->pan); return result; }
    if (const auto* c = std::get_if<SetBusMute>(&command)) { object->setProperty("bus", c->bus); object->setProperty("muted", c->muted); return result; }
    if (const auto* c = std::get_if<SetBusSolo>(&command)) { object->setProperty("bus", c->bus); object->setProperty("soloed", c->soloed); return result; }
    if (const auto* c = std::get_if<DeleteReturn>(&command)) { object->setProperty("return", c->returnSlot); return result; }
    if (const auto* c = std::get_if<SetMasterVolume>(&command)) { object->setProperty("gain",c->gain); return result; }
    if (const auto* c = std::get_if<SetLivePreset>(&command)) { object->setProperty("preset", c->preset); return result; }
    if (const auto* c = std::get_if<SetStepOn>(&command)) { object->setProperty("step", c->step); object->setProperty("on", c->on); return result; }
    if (const auto* c = std::get_if<SetStepPitch>(&command)) { object->setProperty("step", c->step); object->setProperty("pitch", c->pitch); return result; }
    if (const auto* c = std::get_if<SetStepVelocity>(&command)) { object->setProperty("step", c->step); object->setProperty("velocity", c->velocity); return result; }
    if (const auto* c = std::get_if<SetTrackArmed>(&command)) { object->setProperty("track", c->track); object->setProperty("armed", c->armed); return result; }
    if (const auto* c = std::get_if<UnfreezeTrack>(&command)) { object->setProperty("track", c->track); return result; }
    if (const auto* c = std::get_if<SetTrackInput>(&command)) { object->setProperty("track", c->track); object->setProperty("input", c->input); object->setProperty("stereo", c->stereo); return result; }
    if (const auto* c = std::get_if<SetTrackMonitor>(&command)) { object->setProperty("track", c->track); object->setProperty("mode", c->mode); return result; }
    if (const auto* c = std::get_if<SetTrackSound>(&command)) { object->setProperty("track", c->track); object->setProperty("preset", c->preset); object->setProperty("drumKit", c->drumKit); return result; }
    if (const auto* c = std::get_if<ClearDrumPad>(&command)) { object->setProperty("track", c->track); object->setProperty("pad", c->pad); return result; }
    if (const auto* c = std::get_if<SetDrumPadSlice>(&command)) { object->setProperty("track", c->track); object->setProperty("pad", c->pad); object->setProperty("start", c->start); object->setProperty("end", c->end); return result; }
    if (const auto* c = std::get_if<LoadDrumSample>(&command)) { object->setProperty("track", c->track); object->setProperty("pad", c->pad); object->setProperty("path", c->path); return result; }
    if (const auto* c = std::get_if<SliceClipToDrumPads>(&command)) { object->setProperty("track", c->track); object->setProperty("scene", c->scene); return result; }
    if (const auto* c = std::get_if<SliceDrumPad>(&command)) {
        object->setProperty("track", c->track); object->setProperty("pad", c->pad);
        juce::Array<juce::var> bounds;
        for (const auto b : c->bounds) bounds.add(static_cast<juce::int64>(b));
        object->setProperty("bounds", bounds);
        return result;
    }
    if (const auto* c = std::get_if<SetProjectScale>(&command)) { object->setProperty("root", c->root); object->setProperty("type", c->type); return result; }
    if (const auto* c = std::get_if<SetProjectTuning>(&command)) {
        object->setProperty("name", c->name);
        juce::Array<juce::var> cents;
        for (const double v : c->cents) cents.add(v);
        object->setProperty("cents", cents);
        if (const auto& m = c->mapping; !m.isDefault()) {   // MIDI-09 part 3
            auto* mapping = new juce::DynamicObject();
            mapping->setProperty("name", juce::String(m.name)); mapping->setProperty("size", m.size);
            mapping->setProperty("first", m.first); mapping->setProperty("last", m.last); mapping->setProperty("middle", m.middle);
            mapping->setProperty("reference", m.reference); mapping->setProperty("referenceHz", m.referenceHz);
            mapping->setProperty("octaveDegree", m.octaveDegree);
            juce::Array<juce::var> keys; for (const int k : m.keys) keys.add(k);
            mapping->setProperty("keys", keys);
            object->setProperty("mapping", juce::var(mapping));
        }
        return result;
    }
    if (const auto* c = std::get_if<SetRecordSettings>(&command)) {
        const auto& r = c->settings;
        object->setProperty("metronome", r.metronome); object->setProperty("metronomeVolume", static_cast<double>(r.metronomeVolume));
        object->setProperty("countInBars", r.countInBars); object->setProperty("latencyOffsetMs", r.latencyOffsetMs); object->setProperty("replace", r.replace);
        object->setProperty("audioLatencyOffsetMs", r.audioLatencyOffsetMs); object->setProperty("punch", r.punch);
        return result;
    }
    if (const auto* c = std::get_if<NewSongClip>(&command)) { object->setProperty("row", c->row); object->setProperty("start", static_cast<juce::int64>(c->start)); return result; }
    if (const auto* c = std::get_if<MakeSongClipUnique>(&command)) { object->setProperty("clip", static_cast<juce::int64>(c->clip)); return result; }
    if (const auto* c = std::get_if<ImportSongAudio>(&command)) {
        object->setProperty("track", c->request.track); object->setProperty("tick", static_cast<juce::int64>(c->request.tick));
        object->setProperty("path", c->request.file.getFullPathName()); object->setProperty("keepClips", c->request.keepClips);
        return result;
    }
    if (const auto* c = std::get_if<SetLaunchQuantization>(&command)) { object->setProperty("steps", c->steps); return result; }
    if (const auto* c = std::get_if<ImportClipAudio>(&command)) {
        if (c->prepared) object->setProperty("file", c->prepared->plan.file.getFullPathName());
        return result;
    }
    if (const auto* c = std::get_if<SetClipFollowAction>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene);
        object->setProperty("action", followActionName(c->action)); object->setProperty("bars", c->bars); return result;
    }
    if (const auto* c = std::get_if<SetClipAudioLoop>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene); object->setProperty("loop", c->loop); return result;
    }
    if (const auto* c = std::get_if<RemoveClipAudio>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene); return result;
    }
    if (const auto edit = rackEdit(command)) {
        if (edit->kind == rack_command::Kind::assign) {
            object->setProperty("track", edit->track); object->setProperty("scene", edit->scene);
            object->setProperty("clip", juce::String(static_cast<juce::uint64>(edit->clip)));
        }
        return result;
    }
    if (const auto edit = duplicateEdit(command)) {
        object->setProperty("track", edit->track); object->setProperty("scene", edit->scene);
        object->setProperty("toTrack", edit->toTrack); object->setProperty("toScene", edit->toScene);
        if (edit->linked) object->setProperty("linked", true);
        return result;
    }
    if (const auto edit = moveEdit(command)) {
        object->setProperty("track", edit->track); object->setProperty("scene", edit->scene);
        object->setProperty("toTrack", edit->toTrack); object->setProperty("toScene", edit->toScene); return result;
    }
    if (const auto edit = clipboardEdit(command)) {
        object->setProperty("track", edit->track); object->setProperty("scene", edit->scene); return result;
    }
    if (const auto* c = std::get_if<DeleteClip>(&command)) {
        object->setProperty("track", c->track); object->setProperty("scene", c->scene); return result;
    }
    if (const auto edit = sceneEdit(command)) {
        if (edit->kind != scene_edit::Kind::create) object->setProperty("scene", edit->scene);
        if (edit->kind == scene_edit::Kind::move) object->setProperty("to", edit->to);
        if (edit->kind == scene_edit::Kind::rename) object->setProperty("name", edit->name);
        if (edit->kind == scene_edit::Kind::follow) { object->setProperty("action", followActionName(edit->follow.action)); object->setProperty("bars", edit->follow.bars); }
        return result;
    }
    if(const auto edit=midiEdit(command)) {
        if(const auto* copy=std::get_if<DuplicateClip>(&command)) {
            object->setProperty("track",copy->track);object->setProperty("scene",copy->scene);
            object->setProperty("toTrack",copy->toTrack);object->setProperty("toScene",copy->toScene);
        } else {object->setProperty("track",edit->track);object->setProperty("scene",edit->scene);}
        return result;
    }
    if (const auto* c = std::get_if<DeleteTrack>(&command)) object->setProperty("track", c->track);
    else if (const auto* c = std::get_if<MoveTrack>(&command)) { object->setProperty("track", c->track); object->setProperty("to", c->to); }
    else if (const auto* c = std::get_if<RenameTrack>(&command)) { object->setProperty("track", c->track); object->setProperty("name", c->name); }
    else if (const auto* c = std::get_if<ColorTrack>(&command)) { object->setProperty("track", c->track); object->setProperty("colour", c->colour); }
    else if (const auto* c = std::get_if<SetTrackVolume>(&command)) { object->setProperty("track", c->track); object->setProperty("gain", c->gain); }
    else if (const auto* c = std::get_if<SetTrackPan>(&command)) { object->setProperty("track", c->track); object->setProperty("pan", c->pan); }
    else if (const auto* c = std::get_if<SetTrackMute>(&command)) { object->setProperty("track", c->track); object->setProperty("muted", c->muted); }
    else if (const auto* c = std::get_if<SetTrackSolo>(&command)) { object->setProperty("track", c->track); object->setProperty("soloed", c->soloed); }
    return result;
}

// Builds a command from its stable name and arguments (as arguments() gives
// them). Unknown names, missing or mistyped arguments and unknown argument
// names are refused with a reason in `error`. Ranges are checked when the
// command is applied, against the document it is applied to.
inline std::optional<Command> parse(const juce::String& commandName, const juce::var& args, juce::String& error) {
    std::size_t index = 0;
    while (index < detail::names.size() && commandName != detail::names[index]) ++index;
    if (index >= detail::names.size()) { error = "Unknown command \"" + commandName + "\"."; return std::nullopt; }
    if (commandName == "LoadRackMultisample") {
        error = "LoadRackMultisample takes decoded audio, which cannot be written as arguments.";
        return std::nullopt;
    }
    if (commandName == "SetPluginPreset") {
        error = "SetPluginPreset takes prepared plugin state, which cannot be written as arguments.";
        return std::nullopt;
    }
    if (commandName == "RecordAudioTakes") {
        error = "RecordAudioTakes takes prepared audio, which cannot be written as arguments.";
        return {};
    }
    if (commandName == "FreezeTrack") {
        error = "FreezeTrack takes a prepared audio render.";
        return std::nullopt;
    }
    if (commandName == "PlaceHarmonicMidi") {
        error = "PlaceHarmonicMidi takes captured Song chord or section data.";
        return std::nullopt;
    }
    if (commandName == "SetConvolutionResponse") {
        error = "SetConvolutionResponse takes prepared plugin state, which cannot be written as arguments.";
        return std::nullopt;
    }
    if (commandName == "RelinkAudio") {
        error = "RelinkAudio takes decoded audio, which cannot be written as arguments.";
        return std::nullopt;
    }
    if (index == 25) { error = "ImportClipAudio takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 84) { error = "PasteRackSteps takes copied steps, which cannot be written as arguments."; return std::nullopt; }
    if (index == 85) { error = "SetRackChannelNotes takes a note sequence, which cannot be written as arguments."; return std::nullopt; }
    if (index == 86) { error = "ImportRackGroove takes a read MIDI file, which cannot be written as arguments."; return std::nullopt; }
    if (index == 87) { error = "LoadRackSample takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 153) { error = "LoadDrumSample takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 143) { error = "ImportSongAudio takes decoded audio, which cannot be written as arguments."; return std::nullopt; }
    if (index == 132) { error = "PasteSongClips takes copied Song clips, which cannot be written as arguments."; return std::nullopt; }
    if (index == 133 || index == 134) { error = juce::String(detail::names[index]) + " takes a note sequence, which cannot be written as arguments."; return std::nullopt; }
    static const std::array<juce::StringArray, 190> allowed{
        juce::StringArray{}, juce::StringArray{"track"}, juce::StringArray{"track", "to"},
        juce::StringArray{"track", "name"}, juce::StringArray{"track", "colour"},
        juce::StringArray{"track", "gain"}, juce::StringArray{"track", "pan"},
        juce::StringArray{"track", "muted"}, juce::StringArray{"track", "soloed"},
        juce::StringArray{"track","scene"},juce::StringArray{"track","scene","toTrack","toScene"},juce::StringArray{"track","scene"},
        juce::StringArray{},juce::StringArray{"scene"},juce::StringArray{"scene","to"},juce::StringArray{"scene","name"},juce::StringArray{"scene"},juce::StringArray{"track","scene"},juce::StringArray{"track","scene"},juce::StringArray{"track","scene"},juce::StringArray{"track","scene","toTrack","toScene"},juce::StringArray{},juce::StringArray{"track","scene","clip"},juce::StringArray{"track","scene"},juce::StringArray{"gain"},juce::StringArray{},
        juce::StringArray{"track","return","level"},juce::StringArray{"track","return","preFader"},juce::StringArray{},juce::StringArray{"return","name"},juce::StringArray{"return"},
        juce::StringArray{"return","gain"},juce::StringArray{"return","pan"},juce::StringArray{"return","muted"},
        juce::StringArray{},juce::StringArray{"bus","name"},juce::StringArray{"bus"},
        juce::StringArray{"bus","gain"},juce::StringArray{"bus","pan"},juce::StringArray{"bus","muted"},juce::StringArray{"bus","soloed"},
        juce::StringArray{"track","bus"},juce::StringArray{"stage","rack","effect","from","source"},juce::StringArray{"stage","rack","slot","description"},juce::StringArray{"stage","rack","slot"},juce::StringArray{"stage","rack","slot","to"},juce::StringArray{"stage","rack","slot","bypassed"},
        {"bpm"}, {"tick", "bpm"}, {"tick", "to"}, {"tick"}, {}, {"bar", "numerator", "denominator"}, {"bar"}, {},
        {"sound"}, {"preset"}, {"channel"}, {"channel", "to"}, {"channel"}, {"channel", "name"}, {"channel", "volume"}, {"channel", "pan"}, {"channel", "muted"}, {"channel", "soloed"}, {"channel", "output"}, {"channel", "group"},
        {"pattern", "channel", "step", "on"}, {"pattern", "channel", "step", "field", "value"}, {"pattern", "channel", "every"}, {"pattern", "channel", "distance"}, {"pattern", "channel"}, {"pattern", "channel", "period"}, {"pattern", "channel"},
        {"pattern", "length"}, {"amount"}, {"pattern"}, {"pattern"}, {"pattern", "name"}, {"pattern"},
        {"channel", "sound"}, {"channel"}, {"channel", "preset"}, {"channel", "description", "name"}, {}, {}, {}, {},
        {"tick", "name", "colour"}, {"marker", "tick"}, {"marker", "name"}, {"marker", "colour"}, {"marker"}, {"start", "end", "enabled"},
        {"clips", "ticks", "lanes"}, {"clip", "tick"}, {"clip", "tick"}, {"clips", "ticks"}, {"clips"}, {"clips", "muted"}, {"clips", "gain"}, {"clips", "fadeIn", "fadeOut"}, {"clip", "ticks"}, {"clip", "ticks"}, {"clips", "edge", "curve"}, {"clips"}, {"left", "right", "ticks"}, {"clips"}, {"clips"}, {"clips", "looped"}, {"clips", "reversed"},
        {"clips", "tick"}, {"clips"}, {"clips", "ticks", "lanes"},
        {"start", "end", "name", "colour"}, {"section", "start", "end", "name", "colour"}, {"section"}, {"start", "end", "root", "quality"}, {"chord", "start", "end", "root", "quality"}, {"chord"}, {"bars"}, {"take", "start", "end"}, {"take"},
        {"clip", "markers"}, {"clip", "tick"}, {"clip", "marker", "tick"}, {"clip", "marker"},
        {"track", "parameter", "instance", "parameterId", "stage", "rack", "macro", "enabled"}, {"track", "parameter", "instance", "parameterId", "stage", "rack", "macro", "tick", "value", "curve"},
        {"track", "parameter", "instance", "parameterId", "stage", "rack", "macro", "from", "tick", "value", "curve"}, {"track", "parameter", "instance", "parameterId", "stage", "rack", "macro", "tick"},
        {"row", "source", "start", "length"}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{"channel", "bounds"}, juce::StringArray{"preset"}, juce::StringArray{"steps"}, juce::StringArray{"channel", "bounds", "firstKey"},
        juce::StringArray{"step", "on"}, juce::StringArray{"step", "pitch"}, juce::StringArray{"step", "velocity"},
        juce::StringArray{"track", "preset", "drumKit"}, juce::StringArray{},
        juce::StringArray{"track", "armed"}, juce::StringArray{"track", "input", "stereo"}, juce::StringArray{"track", "mode"},
        juce::StringArray{"row", "start"}, juce::StringArray{"clip"},
        juce::StringArray{"root", "type"}, juce::StringArray{"metronome", "metronomeVolume", "countInBars", "latencyOffsetMs", "replace", "audioLatencyOffsetMs", "punch"},
        juce::StringArray{"track", "pad"}, juce::StringArray{"track", "pad", "start", "end"}, juce::StringArray{}, juce::StringArray{"track", "pad", "bounds"},
        juce::StringArray{"track", "scene"}, juce::StringArray{"section", "start"}, juce::StringArray{"track"}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{}, juce::StringArray{},
        juce::StringArray{"stage", "rack", "macro", "value"}, juce::StringArray{"stage", "rack", "macro", "name"},
        juce::StringArray{"stage", "rack", "macro", "instance", "parameter", "from", "to"}, juce::StringArray{"stage", "rack", "macro", "instance", "parameter"},
        juce::StringArray{"channel", "zone", "low", "high", "root", "start", "end"}, juce::StringArray{"channel", "zone"}, juce::StringArray{"section", "start"}, juce::StringArray{}, juce::StringArray{"first", "second"}, juce::StringArray{},
        juce::StringArray{"channel", "on", "position", "grainMs", "density", "spray"}, juce::StringArray{"channel", "members"},
        juce::StringArray{"track", "description", "low", "high", "gain", "velocityLow", "velocityHigh", "transpose"}, juce::StringArray{"track", "layer"},
        juce::StringArray{"track", "layer", "low", "high", "gain", "velocityLow", "velocityHigh", "transpose"},
        juce::StringArray{"track", "layer", "description"}, juce::StringArray{"track", "layer", "effect"},
        juce::StringArray{"channel", "on", "position", "fundamental", "partials"}, juce::StringArray{"scene", "action", "bars"},
        juce::StringArray{"stage", "rack", "name", "variation"}, juce::StringArray{"stage", "rack", "variation"},
        juce::StringArray{"track", "scene", "loop"}, juce::StringArray{"track", "scene", "action", "bars"},
        juce::StringArray{"pattern", "channel", "length"}, juce::StringArray{"pattern", "channel", "rate"},
        juce::StringArray{"name", "cents", "mapping"}, {"stage", "rack", "variation", "name"}
    };
    static_assert(std::tuple_size_v<std::remove_cvref_t<decltype(allowed)>> == detail::names.size(), "every command lists its arguments");
    const auto* object = args.getDynamicObject();
    if (object == nullptr && !args.isVoid()) { error = commandName + " takes an object of arguments."; return std::nullopt; }
    if (object != nullptr)
        for (const auto& property : object->getProperties())
            if (!allowed[index].contains(property.name.toString())) {
                error = commandName + " has no \"" + property.name.toString() + "\" argument."; return std::nullopt;
            }
    bool ok = true;
    auto integer = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && (value.isInt() || value.isInt64())) {
            const auto wide = static_cast<juce::int64>(value);
            if (wide >= std::numeric_limits<int>::min() && wide <= std::numeric_limits<int>::max()) return static_cast<int>(wide);
        }
        if (ok) error = commandName + " needs a whole-number \"" + juce::String(key) + "\" argument.";
        ok = false;
        return -1;
    };
    auto text = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && value.isString()) return value.toString();
        if (ok) error = commandName + " needs a text \"" + juce::String(key) + "\" argument.";
        ok = false;
        return juce::String{};
    };
    std::optional<Command> command;
    auto number = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && (value.isInt() || value.isInt64() || value.isDouble())) {
            const double numeric = static_cast<double>(value);
            if (std::isfinite(numeric)) return numeric;
        }
        if (ok) error = commandName + " needs a finite-number \"" + juce::String(key) + "\" argument.";
        ok = false;
        return 0.0;
    };
    auto boolean = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && value.isBool()) return static_cast<bool>(value);
        if (ok) error = commandName + " needs a boolean \"" + juce::String(key) + "\" argument.";
        ok = false;
        return false;
    };
    auto wide = [&](const char* key) {
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && (value.isInt() || value.isInt64())) return static_cast<std::int64_t>(static_cast<juce::int64>(value));
        if (ok) error = commandName + " needs a whole-number \"" + juce::String(key) + "\" argument.";
        ok = false;
        return std::int64_t{};
    };
    // A marker id is a positive whole number that fits 32 bits.
    auto marker = [&](const char* key) {
        const auto value = wide(key);
        if (ok && (value <= 0 || value > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max()))) {
            error = commandName + " needs a positive \"" + juce::String(key) + "\" id that fits 32 bits."; ok = false;
        }
        return ok ? static_cast<std::uint32_t>(value) : std::uint32_t{};
    };
    // An automation lane: "track" and "parameter" (volume, pan, sendA to sendH), a plugin's "instance" (a decimal
    // string, as arguments() writes it) and "parameterId", or a rack macro's "stage", "rack" and "macro" (0 to 7).
    auto automationLane = [&] {
        automation_edit::LaneRef lane;
        if (object != nullptr && (object->hasProperty("stage") || object->hasProperty("rack") || object->hasProperty("macro"))) {
            if (ok && (object->hasProperty("track") || object->hasProperty("parameter") || object->hasProperty("instance") || object->hasProperty("parameterId"))) {
                error = commandName + " takes a macro's stage, rack and macro, not a track or plugin lane as well."; ok = false; return lane;
            }
            const auto stageText = text("stage"); lane.rack = integer("rack"); lane.macro = integer("macro");
            if (!ok) return lane;
            if (const auto stage = detail::stageNamed(stageText)) lane.stage = *stage;
            else { error = commandName + " needs a \"stage\" of track, bus, return or master."; ok = false; }
            if (ok && lane.macro < 0) { error = commandName + " needs \"macro\" to be 0 to 7."; ok = false; }
            return lane;
        }
        const bool plugin = object != nullptr && (object->hasProperty("instance") || object->hasProperty("parameterId"));
        if (plugin) {
            if (ok && (object->hasProperty("track") || object->hasProperty("parameter"))) {
                error = commandName + " takes a track and parameter, or a plugin instance and parameterId, not both."; ok = false; return lane;
            }
            const auto value = text("instance");
            const auto digits = value.toStdString(); std::uint64_t instance{};
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), instance);
            if (ok && (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || instance == 0
                || value != juce::String(static_cast<juce::uint64>(instance)))) {
                error = commandName + " needs a positive canonical decimal-string plugin \"instance\"."; ok = false;
            }
            lane.plugin = {instance, text("parameterId").toStdString()};
            return lane;
        }
        lane.track = integer("track");
        const auto name = text("parameter");
        if (const auto parameter = automation_edit::parameterNamed(name)) lane.parameter = *parameter;
        else if (ok) { error = commandName + " needs \"parameter\" to be volume, pan or sendA to sendH."; ok = false; }
        return lane;
    };
    auto curve = [&] {
        const int value = integer("curve");
        if (ok && value != 0 && value != 1) { error = commandName + " needs \"curve\" to be 0 (linear) or 1 (hold)."; ok = false; }
        return static_cast<automation::Curve>(value);
    };
    auto pointValue = [&] {
        const double value = number("value");
        if (ok && std::abs(value) > 1.0e6) { error = commandName + " needs a \"value\" the parameter can hold."; ok = false; }
        return static_cast<float>(value);
    };
    // A list of Song clip ids: an array of positive whole numbers that fit 32 bits.
    auto clips = [&](const char* key) {
        timeline::Ids ids;
        const auto value = object != nullptr ? object->getProperty(key) : juce::var{};
        if (ok && !value.isArray()) { error = commandName + " needs a \"" + juce::String(key) + "\" list of clip ids."; ok = false; }
        if (ok) for (const auto& item : *value.getArray()) {
            const bool whole = item.isInt() || item.isInt64();
            const auto v = whole ? static_cast<juce::int64>(item) : juce::int64{};
            if (!whole || v <= 0 || v > static_cast<juce::int64>(std::numeric_limits<std::uint32_t>::max())) {
                error = commandName + " needs \"" + juce::String(key) + "\" to list positive clip ids that fit 32 bits."; ok = false; break;
            }
            ids.push_back(static_cast<std::uint32_t>(v));
        }
        return ids;
    };
    switch (index) {
        case 88: { const auto tick = wide("tick"); const auto name = text("name"); command = AddSongMarker{tick, name, integer("colour")}; break; }
        case 89: { const auto id = marker("marker"); command = MoveSongMarker{id, wide("tick")}; break; }
        case 90: { const auto id = marker("marker"); command = RenameSongMarker{id, text("name")}; break; }
        case 91: { const auto id = marker("marker"); command = ColourSongMarker{id, integer("colour")}; break; }
        case 92: command = RemoveSongMarker{marker("marker")}; break;
        case 93: { const auto start = wide("start"), end = wide("end"); command = SetSongLoop{start, end, boolean("enabled")}; break; }
        case 94: { auto ids = clips("clips"); const auto ticks = wide("ticks"); command = MoveSongClips{std::move(ids), ticks, integer("lanes")}; break; }
        case 95: { const auto id = marker("clip"); command = TrimSongClipStart{id, wide("tick")}; break; }
        case 96: { const auto id = marker("clip"); command = TrimSongClipEnd{id, wide("tick")}; break; }
        case 97: { auto ids = clips("clips"); command = SlipSongClips{std::move(ids), wide("ticks")}; break; }
        case 98: command = DeleteSongClips{clips("clips")}; break;
        case 99: { auto ids = clips("clips"); command = SetSongClipsMuted{std::move(ids), boolean("muted")}; break; }
        case 100: { auto ids = clips("clips"); command = SetSongClipGain{std::move(ids), number("gain")}; break; }
        case 101: { auto ids = clips("clips"); const auto in = wide("fadeIn"); command = SetSongClipFades{std::move(ids), in, wide("fadeOut")}; break; }
        case 102: { const auto id = marker("clip"); command = SetSongClipFadeIn{id, wide("ticks")}; break; }
        case 103: { const auto id = marker("clip"); command = SetSongClipFadeOut{id, wide("ticks")}; break; }
        case 104: {
            auto ids = clips("clips"); const auto edge = detail::fadeEdgeNamed(text("edge")); const int curve = integer("curve");
            if (ok && !edge) { ok = false; error = "SetSongClipFadeShape needs an \"edge\" of in, out or crossfade."; }
            if (ok && (curve < 0 || curve >= timeline::fadeCurveCount)) { ok = false; error = "SetSongClipFadeShape needs a \"curve\" from 0 to " + juce::String(timeline::fadeCurveCount - 1) + "."; }
            if (ok) command = SetSongClipFadeShape{std::move(ids), *edge, static_cast<timeline::FadeCurve>(curve)};
            break;
        }
        case 105: command = RemoveSongClipFades{clips("clips")}; break;
        case 106: { const auto left = marker("left"), right = marker("right"); command = CrossfadeSongClips{left, right, wide("ticks")}; break; }
        case 107: command = GroupSongClips{clips("clips")}; break;
        case 108: command = UngroupSongClips{clips("clips")}; break;
        case 109: { auto ids = clips("clips"); command = LoopSongClips{std::move(ids), boolean("looped")}; break; }
        case 110: { auto ids = clips("clips"); command = ReverseSongClips{std::move(ids), boolean("reversed")}; break; }
        case 111: { auto ids = clips("clips"); command = SplitSongClips{std::move(ids), wide("tick")}; break; }
        case 112: command = DuplicateSongClips{clips("clips")}; break;
        case 113: { auto ids = clips("clips"); const auto ticks = wide("ticks"); command = CopySongClips{std::move(ids), ticks, integer("lanes")}; break; }
        case 114: { const auto start = wide("start"), end = wide("end"); const auto name = text("name"); command = AddSongSection{start, end, name, integer("colour")}; break; }
        case 115: { const auto id = marker("section"); const auto start = wide("start"), end = wide("end"); const auto name = text("name"); command = EditSongSection{id, start, end, name, integer("colour")}; break; }
        case 116: command = RemoveSongSection{marker("section")}; break;
        case 117: case 118: {
            const auto id = index == 118 ? marker("chord") : std::uint32_t{};
            const auto start = wide("start"), end = wide("end"); const int root = integer("root"), quality = integer("quality");
            if (ok && (quality < 0 || quality > 8)) { ok = false; error = commandName + " needs a \"quality\" from 0 to 8."; }
            if (!ok) break;
            if (index == 117) command = AddSongChord{start, end, root, static_cast<ChordType>(quality)};
            else command = EditSongChord{id, start, end, root, static_cast<ChordType>(quality)};
            break;
        }
        case 119: command = RemoveSongChord{marker("chord")}; break;
        case 120: command = SetSongLength{integer("bars")}; break;
        case 121: { const auto take = marker("take"); const auto start = wide("start"); command = CompSongTake{take, start, wide("end")}; break; }
        case 122: command = ForgetSongTake{marker("take")}; break;
        case 123: {
            const auto id = marker("clip");
            std::vector<timeline::WarpMarker> markers;
            const auto list = object != nullptr ? object->getProperty("markers") : juce::var{};
            if (ok && !list.isArray()) { error = commandName + " needs a \"markers\" list of {tick, seconds}."; ok = false; }
            if (ok) for (const auto& item : *list.getArray()) {
                const auto* m = item.getDynamicObject();
                const auto tick = m != nullptr ? m->getProperty("tick") : juce::var{};
                const auto seconds = m != nullptr ? m->getProperty("seconds") : juce::var{};
                const bool numeric = seconds.isInt() || seconds.isInt64() || seconds.isDouble();
                if (m == nullptr || m->getProperties().size() != 2 || !(tick.isInt() || tick.isInt64()) || !numeric || !std::isfinite(static_cast<double>(seconds))) {
                    error = commandName + " needs each marker to be {tick: whole number, seconds: finite number}."; ok = false; break;
                }
                markers.push_back({static_cast<std::int64_t>(static_cast<juce::int64>(tick)), static_cast<double>(seconds)});
            }
            command = SetSongClipWarp{id, std::move(markers)};
            break;
        }
        case 124: { const auto id = marker("clip"); command = AddSongWarpMarker{id, wide("tick")}; break; }
        case 125: { const auto id = marker("clip"); const int index = integer("marker"); command = MoveSongWarpMarker{id, index, wide("tick")}; break; }
        case 126: { const auto id = marker("clip"); command = RemoveSongWarpMarker{id, integer("marker")}; break; }
        case 127: { const auto lane = automationLane(); command = SetAutomationRead{lane, boolean("enabled")}; break; }
        case 128: { const auto lane = automationLane(); const auto tick = wide("tick"); const auto value = pointValue(); command = AddAutomationPoint{lane, tick, value, curve()}; break; }
        case 129: {
            const auto lane = automationLane(); const auto from = wide("from"), tick = wide("tick"); const auto value = pointValue();
            command = MoveAutomationPoint{lane, from, tick, value, curve()}; break;
        }
        case 130: { const auto lane = automationLane(); command = RemoveAutomationPoint{lane, wide("tick")}; break; }
        case 135: case 138: {
            const int channel = integer("channel");
            std::vector<std::int64_t> bounds;
            const auto value = object != nullptr ? object->getProperty("bounds") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"bounds\" list of frames."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64())) { error = commandName + " needs \"bounds\" to list whole frame numbers."; ok = false; break; }
                bounds.push_back(static_cast<std::int64_t>(static_cast<juce::int64>(item)));
            }
            if (index == 135) command = SliceRackChannel{channel, std::move(bounds)};
            else { const int firstKey = integer("firstKey"); command = SetRackChannelKeySlices{channel, std::move(bounds), firstKey}; }
            break;
        }
        case 131: {
            // "length" may be left out: the clip's own length.
            const int row = integer("row"); const int source = integer("source"); const auto start = wide("start");
            const auto length = object != nullptr && object->hasProperty("length") ? wide("length") : std::int64_t{};
            command = PlaceSongClip{row, source, start, length};
            break;
        }
        case 55: command = AddRackChannel{text("sound")}; break;
        case 56: command = AddRackSynthChannel{integer("preset")}; break;
        case 57: command = RemoveRackChannel{integer("channel")}; break;
        case 58: { const int channel = integer("channel"); command = MoveRackChannel{channel, integer("to")}; break; }
        case 59: command = DuplicateRackChannel{integer("channel")}; break;
        case 60: { const int channel = integer("channel"); command = RenameRackChannel{channel, text("name")}; break; }
        case 61: { const int channel = integer("channel"); command = SetRackChannelVolume{channel, number("volume")}; break; }
        case 62: { const int channel = integer("channel"); command = SetRackChannelPan{channel, number("pan")}; break; }
        case 63: { const int channel = integer("channel"); command = SetRackChannelMute{channel, boolean("muted")}; break; }
        case 64: { const int channel = integer("channel"); command = SetRackChannelSolo{channel, boolean("soloed")}; break; }
        case 65: { const int channel = integer("channel"); command = SetRackChannelOutput{channel, integer("output")}; break; }
        case 66: { const int channel = integer("channel"); command = SetRackChannelChoke{channel, integer("group")}; break; }
        case 67: { const int pattern = integer("pattern"), channel = integer("channel"), step = integer("step"); command = SetRackStep{pattern, channel, step, boolean("on")}; break; }
        case 68: { const int pattern = integer("pattern"), channel = integer("channel"), step = integer("step"); const auto field = text("field"); command = SetRackStepValue{pattern, channel, step, field, integer("value")}; break; }
        case 69: { const int pattern = integer("pattern"), channel = integer("channel"); command = FillRackSteps{pattern, channel, integer("every")}; break; }
        case 70: { const int pattern = integer("pattern"), channel = integer("channel"); command = RotateRackSteps{pattern, channel, integer("distance")}; break; }
        case 71: { const int pattern = integer("pattern"); command = ReverseRackSteps{pattern, integer("channel")}; break; }
        case 72: { const int pattern = integer("pattern"), channel = integer("channel"); command = RepeatRackSteps{pattern, channel, integer("period")}; break; }
        case 73: { const int pattern = integer("pattern"); command = ClearRackSteps{pattern, integer("channel")}; break; }
        case 74: { const int pattern = integer("pattern"); command = SetRackPatternLength{pattern, integer("length")}; break; }
        case 75: command = SetRackSwing{number("amount")}; break;
        case 76: command = CloneRackPattern{integer("pattern")}; break;
        case 77: command = ClearRackPattern{integer("pattern")}; break;
        case 78: { const int pattern = integer("pattern"); command = RenameRackPattern{pattern, text("name")}; break; }
        case 79: command = DeleteRackPattern{integer("pattern")}; break;
        case 80: { const int channel = integer("channel"); command = SetRackChannelSound{channel, text("sound")}; break; }
        case 81: command = SilenceRackChannel{integer("channel")}; break;
        case 82: { const int channel = integer("channel"); command = SetRackChannelSynth{channel, integer("preset")}; break; }
        case 83: { const int channel = integer("channel"); const auto description = text("description"); command = SetRackChannelPlugin{channel, description, text("name")}; break; }
        case 47: command = SetTempo{integer("bpm")}; break;
        case 48: { const auto tick = wide("tick"); command = SetTempoChange{tick, number("bpm")}; break; }
        case 49: { const auto tick = wide("tick"); command = MoveTempoChange{tick, wide("to")}; break; }
        case 50: command = RemoveTempoChange{wide("tick")}; break;
        case 51: command = ClearTempoChanges{}; break;
        case 52: { const int bar = integer("bar"), top = integer("numerator"); command = SetMeterChange{bar, top, integer("denominator")}; break; }
        case 53: command = RemoveMeterChange{integer("bar")}; break;
        case 54: command = ClearMeterChanges{}; break;
        case 0: command = CreateTrack{}; break;
        case 1: command = DeleteTrack{integer("track")}; break;
        case 2: { const int track = integer("track"); command = MoveTrack{track, integer("to")}; break; }
        case 3: { const int track = integer("track"); command = RenameTrack{track, text("name")}; break; }
        case 4: { const int track = integer("track"); command = ColorTrack{track, integer("colour")}; break; }
        case 5: { const int track = integer("track"); command = SetTrackVolume{track, number("gain")}; break; }
        case 6: { const int track = integer("track"); command = SetTrackPan{track, number("pan")}; break; }
        case 7: { const int track = integer("track"); command = SetTrackMute{track, boolean("muted")}; break; }
        case 8: { const int track = integer("track"); command = SetTrackSolo{track, boolean("soloed")}; break; }
        case 9: {const int t=integer("track"),s=integer("scene");command=CreateClip{t,s};break;}
        case 10: {
            const int track = integer("track"), scene = integer("scene");
            const int toTrack = integer("toTrack"), toScene = integer("toScene");
            const bool linked = object != nullptr && object->hasProperty("linked") && boolean("linked");
            command = DuplicateClip{track, scene, toTrack, toScene, linked}; break;
        }
        case 11: {const int t=integer("track"),s=integer("scene");command=MakeClipUnique{t,s};break;}
        case 18: { const int t = integer("track"), s = integer("scene"); command = PasteClip{t, s}; break; }
        case 19: { const int t = integer("track"), s = integer("scene"); command = PasteLinkedClip{t, s}; break; }
        case 20: { const int t = integer("track"), s = integer("scene"), to = integer("toTrack"), scene = integer("toScene"); command = MoveClip{t, s, to, scene}; break; }
        case 24: command = SetMasterVolume{number("gain")}; break;
        case 136: command = SetLivePreset{integer("preset")}; break;
        case 137: command = SetLaunchQuantization{integer("steps")}; break;
        case 139: { const int step = integer("step"); command = SetStepOn{step, boolean("on")}; break; }
        case 140: { const int step = integer("step"); command = SetStepPitch{step, integer("pitch")}; break; }
        case 141: { const int step = integer("step"); command = SetStepVelocity{step, integer("velocity")}; break; }
        case 155: { const int track = integer("track"); command = SliceClipToDrumPads{track, integer("scene")}; break; }
        case 156: { const auto id = marker("section"); command = MoveSongSection{id, wide("start")}; break; }
        case 157: command = UnfreezeTrack{integer("track")}; break;
        case 182: case 183: case 189: {
            const auto stageText = text("stage"); const int rack = integer("rack");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            if (index == 182) {
                const int variation = object != nullptr && object->hasProperty("variation") ? integer("variation") : -1;
                const auto name = variation == -1 ? text("name") : juce::String{};
                if (ok) command = StoreMacroVariation{*stage, rack, name, variation};
                break;
            }
            const int variation = integer("variation");
            if (index == 189) { const auto name = text("name"); if (ok) command = RenameMacroVariation{*stage, rack, variation, name}; }
            else if (ok) command = RemoveMacroVariation{*stage, rack, variation};
            break;
        }
        case 163: case 164: case 165: case 166: {
            const auto stageText = text("stage"); const int rack = integer("rack"), macro = integer("macro");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            if (index == 163) { const double value = number("value"); if (ok) command = SetRackMacro{*stage, rack, macro, value}; break; }
            if (index == 164) { const auto name = text("name"); if (ok) command = RenameRackMacro{*stage, rack, macro, name}; break; }
            std::uint64_t instance{};
            const auto id = object != nullptr ? object->getProperty("instance") : juce::var{};
            if (!parseInstanceId(id, instance)) { ok = false; error = commandName + " needs an \"instance\" of 16 hex digits."; break; }
            const auto parameter = text("parameter");
            if (index == 166) { if (ok) command = UnmapRackMacro{*stage, rack, macro, instance, parameter}; break; }
            const double from = number("from"), to = number("to");
            if (ok) command = MapRackMacro{*stage, rack, macro, instance, parameter, from, to};
            break;
        }
        case 167: {
            const int channel = integer("channel"); const int zone = integer("zone"); const int low = integer("low"); const int high = integer("high");
            const int root = integer("root");
            // The frames are optional, and come as a pair.
            const bool framed = object != nullptr && (object->hasProperty("start") || object->hasProperty("end"));
            const std::int64_t start = framed ? wide("start") : -1;
            const std::int64_t end = framed ? wide("end") : -1;
            command = SetRackChannelKeyZone{channel, zone, low, high, root, start, end}; break;
        }
        case 168: { const int channel = integer("channel"); command = RemoveRackChannelKeyZone{channel, integer("zone")}; break; }
        case 169: { const auto id = marker("section"); command = CopySongSection{id, wide("start")}; break; }
        case 171: { const auto first = marker("first"); command = SwapSongSections{first, marker("second")}; break; }
        case 173: {
            const int channel = integer("channel"); const bool on = boolean("on"); const double position = number("position");
            const double grain = number("grainMs"); const double density = number("density");
            command = SetRackChannelGranular{channel, on, position, grain, density, number("spray")}; break;
        }
        case 180: {
            const int channel = integer("channel"); const bool on = boolean("on"); const double position = number("position");
            const double fundamental = number("fundamental");
            std::vector<double> partials;
            const auto value = object != nullptr ? object->getProperty("partials") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"partials\" list of levels."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64() || item.isDouble())) { error = commandName + " needs \"partials\" to list numbers."; ok = false; break; }
                partials.push_back(static_cast<double>(item));
            }
            command = SetRackChannelResynthesis{channel, on, position, fundamental, std::move(partials)}; break;
        }
        case 174: {
            const int channel = integer("channel");
            std::vector<int> members;
            const auto value = object != nullptr ? object->getProperty("members") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"members\" list of channels."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!item.isInt()) { error = commandName + " needs \"members\" to list whole channel numbers."; ok = false; break; }
                members.push_back(static_cast<int>(item));
            }
            command = SetRackChannelLayers{channel, std::move(members)}; break;
        }
        case 175: {
            const int track = integer("track"); const auto description = text("description");
            const int low = integer("low"), high = integer("high"); const double gain = number("gain");
            const auto velocity = [&](const char* key, int fallback) { return object != nullptr && object->hasProperty(key) ? integer(key) : fallback; };
            const int velocityLow = velocity("velocityLow", 1), velocityHigh = velocity("velocityHigh", 127);
            const int transpose = velocity("transpose", 0);
            if (ok) command = AddInstrumentLayer{track, PluginState(description, {}), low, high, gain, velocityLow, velocityHigh, transpose};
            break;
        }
        case 176: { const int track = integer("track"); command = RemoveInstrumentLayer{track, integer("layer")}; break; }
        case 177: {
            const int track = integer("track"), layer = integer("layer"), low = integer("low"), high = integer("high"); const double gain = number("gain");
            const auto velocity = [&](const char* key, int fallback) { return object != nullptr && object->hasProperty(key) ? integer(key) : fallback; };
            const int velocityLow = velocity("velocityLow", 1), velocityHigh = velocity("velocityHigh", 127);
            const int transpose = velocity("transpose", 0);
            command = SetInstrumentLayer{track, layer, low, high, gain, velocityLow, velocityHigh, transpose}; break;
        }
        case 178: {
            const int track = integer("track"), layer = integer("layer"); const auto description = text("description");
            if (ok) command = AddLayerEffect{track, layer, PluginState(description, {})};
            break;
        }
        case 179: { const int track = integer("track"), layer = integer("layer"); command = RemoveLayerEffect{track, layer, integer("effect")}; break; }
        case 151: { const int track = integer("track"); command = ClearDrumPad{track, integer("pad")}; break; }
        case 152: { const int track = integer("track"); const int pad = integer("pad"); const int start = integer("start"); command = SetDrumPadSlice{track, pad, start, integer("end")}; break; }
        case 154: {
            const int track = integer("track"); const int pad = integer("pad");
            std::vector<std::int64_t> bounds;
            const auto value = object != nullptr ? object->getProperty("bounds") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"bounds\" list of frames."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64())) { error = commandName + " needs \"bounds\" to list whole frame numbers."; ok = false; break; }
                bounds.push_back(static_cast<std::int64_t>(static_cast<juce::int64>(item)));
            }
            command = SliceDrumPad{track, pad, std::move(bounds)}; break;
        }
        case 149: { const int root = integer("root"); command = SetProjectScale{root, integer("type")}; break; }
        case 188: {
            SetProjectTuning t; t.name = text("name");
            const auto value = object != nullptr ? object->getProperty("cents") : juce::var{};
            if (ok && !value.isArray()) { error = commandName + " needs a \"cents\" list."; ok = false; }
            if (ok) for (const auto& item : *value.getArray()) {
                if (!(item.isInt() || item.isInt64() || item.isDouble()) || !std::isfinite(static_cast<double>(item))) {
                    error = commandName + " needs \"cents\" to list numbers."; ok = false; break;
                }
                t.cents.push_back(static_cast<double>(item));
            }
            if (ok && object != nullptr && object->hasProperty("mapping")) {   // MIDI-09 part 3: same fields as a saved project
                const auto mv = object->getProperty("mapping");
                const auto* m = mv.getDynamicObject();
                const auto* keys = m ? m->getProperty("keys").getArray() : nullptr;
                const auto whole = [](const juce::var& v) { return v.isInt() || v.isInt64(); };
                const auto hz = m ? m->getProperty("referenceHz") : juce::var{};
                if (!m || !keys || !(hz.isDouble() || whole(hz))) { error = commandName + " needs \"mapping\" to be a keyboard mapping."; ok = false; }
                if (ok) {
                    t.mapping.name = m->getProperty("name").toString().toStdString();
                    int* fields[] = {&t.mapping.size, &t.mapping.first, &t.mapping.last, &t.mapping.middle, &t.mapping.reference, &t.mapping.octaveDegree};
                    const char* names[] = {"size", "first", "last", "middle", "reference", "octaveDegree"};
                    for (int i = 0; ok && i < 6; ++i) {
                        const auto v = m->getProperty(names[i]);
                        if (!whole(v)) { error = commandName + " needs mapping \"" + names[i] + "\" to be a whole number."; ok = false; }
                        else *fields[i] = static_cast<int>(v);
                    }
                    t.mapping.referenceHz = static_cast<double>(hz);
                    for (const auto& k : *keys) {
                        if (!ok) break;
                        if (!whole(k) || keys->size() > KeyboardMapping::maxSize) { error = commandName + " needs mapping \"keys\" to list degrees (-1 for none)."; ok = false; }
                        else t.mapping.keys.push_back(static_cast<int>(k));
                    }
                }
            }
            command = std::move(t); break;
        }
        case 150: {
            RecordSettings r;
            r.metronome = boolean("metronome"); r.metronomeVolume = static_cast<float>(number("metronomeVolume")); r.countInBars = integer("countInBars");
            r.latencyOffsetMs = integer("latencyOffsetMs"); r.replace = boolean("replace"); r.audioLatencyOffsetMs = integer("audioLatencyOffsetMs"); r.punch = boolean("punch");
            command = SetRecordSettings{r}; break;
        }
        case 147: { const int row = integer("row"); command = NewSongClip{row, wide("start")}; break; }
        case 148: command = MakeSongClipUnique{marker("clip")}; break;
        case 144: { const int track = integer("track"); command = SetTrackArmed{track, boolean("armed")}; break; }
        case 145: { const int track = integer("track"); const int input = integer("input"); command = SetTrackInput{track, input, boolean("stereo")}; break; }
        case 146: { const int track = integer("track"); command = SetTrackMonitor{track, integer("mode")}; break; }
        case 142: { const int track = integer("track"); const int preset = integer("preset"); command = SetTrackSound{track, preset, boolean("drumKit")}; break; }
        case 26: { const int t = integer("track"), r = integer("return"); command = SetTrackSend{t, r, number("level")}; break; }
        case 27: { const int t = integer("track"), r = integer("return"); command = SetTrackSendMode{t, r, boolean("preFader")}; break; }
        case 28: command = CreateReturn{}; break;
        case 29: { const int r = integer("return"); command = RenameReturn{r, text("name")}; break; }
        case 30: command = DeleteReturn{integer("return")}; break;
        case 31: { const int r = integer("return"); command = SetReturnVolume{r, number("gain")}; break; }
        case 32: { const int r = integer("return"); command = SetReturnPan{r, number("pan")}; break; }
        case 33: { const int r = integer("return"); command = SetReturnMute{r, boolean("muted")}; break; }
        case 34: command = CreateBus{}; break;
        case 35: { const int b = integer("bus"); command = RenameBus{b, text("name")}; break; }
        case 36: command = DeleteBus{integer("bus")}; break;
        case 37: { const int b = integer("bus"); command = SetBusVolume{b, number("gain")}; break; }
        case 38: { const int b = integer("bus"); command = SetBusPan{b, number("pan")}; break; }
        case 39: { const int b = integer("bus"); command = SetBusMute{b, boolean("muted")}; break; }
        case 40: { const int b = integer("bus"); command = SetBusSolo{b, boolean("soloed")}; break; }
        case 41: { const int t = integer("track"); command = SetTrackOutput{t, integer("bus")}; break; }
        case 42: {
            const auto stageText = text("stage"); const int rack = integer("rack"), effect = integer("effect");
            const auto fromText = text("from"); const int source = integer("source");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText); const auto from = detail::keySourceNamed(fromText);
            if (!stage) { ok = false; error = "SetSidechain needs a \"stage\" of track, bus, return or master."; break; }
            if (!from) { ok = false; error = "SetSidechain needs a \"from\" of track, post, bus or return."; break; }
            command = SetSidechain{*stage, rack, effect, *from, source}; break;
        }
        case 43: case 44: case 45: case 46: {
            const auto stageText = text("stage"); const int rack = integer("rack"), slot = integer("slot");
            if (!ok) break;
            const auto stage = detail::stageNamed(stageText);
            if (!stage) { ok = false; error = commandName + " needs a \"stage\" of track, bus, return or master."; break; }
            if (index == 43) { const auto description = text("description"); if (ok) command = InsertDevice{*stage, rack, slot, PluginState(description, {})}; }
            else if (index == 44) command = RemoveDevice{*stage, rack, slot};
            else if (index == 45) { const int to = integer("to"); if (ok) command = MoveDevice{*stage, rack, slot, to}; }
            else { const bool bypassed = boolean("bypassed"); if (ok) command = SetDeviceBypass{*stage, rack, slot, bypassed}; }
            break;
        }
        case 23: { const int t = integer("track"), s = integer("scene"); command = RemoveClipAudio{t,s}; break; }
        case 185: {
            const int t = integer("track"), s = integer("scene"); const auto name = text("action"); const int bars = integer("bars");
            const auto action = followActionNamed(name.toStdString());
            if (ok && !action) { error = commandName + " needs an \"action\" of none, next, previous, first, last, other or stop."; ok = false; }
            command = SetClipFollowAction{t, s, action.value_or(FollowAction::none), bars}; break;
        }
        case 184: { const int t = integer("track"), s = integer("scene"); command = SetClipAudioLoop{t, s, boolean("loop")}; break; }
        case 186: { const int pattern = integer("pattern"), channel = integer("channel"); command = SetRackRowLength{pattern, channel, integer("length")}; break; }
        case 187: { const int pattern = integer("pattern"), channel = integer("channel"); command = SetRackRowRate{pattern, channel, integer("rate")}; break; }
        case 21: command = CreateRackPattern{}; break;
        case 22: {
            const int track = integer("track"), scene = integer("scene"); const auto value = text("clip");
            const auto digits = value.toStdString(); std::uint64_t clip{};
            const auto parsed = std::from_chars(digits.data(), digits.data() + digits.size(), clip);
            if (ok && (parsed.ec != std::errc{} || parsed.ptr != digits.data() + digits.size() || !clip
                || value != juce::String(static_cast<juce::uint64>(clip)))) {
                ok = false; error = "AssignRackClip needs a positive canonical decimal-string clip identity.";
            }
            command = AssignRackClip{track, scene, clip}; break;
        }
        case 12: command = CreateScene{}; break;
        case 13: command = DuplicateScene{integer("scene")}; break;
        case 14: { const int s = integer("scene"); command = MoveScene{s, integer("to")}; break; }
        case 15: { const int s = integer("scene"); command = RenameScene{s, text("name")}; break; }
        case 181: {
            const int s = integer("scene"); const auto name = text("action"); const int bars = integer("bars");
            const auto action = followActionNamed(name.toStdString());
            if (ok && !action) { error = commandName + " needs an \"action\" of none, next, previous, first, last, other or stop."; ok = false; }
            command = SetSceneFollowAction{s, action.value_or(FollowAction::none), bars}; break;
        }
        case 16: command = DeleteScene{integer("scene")}; break;
        case 17: { const int t = integer("track"), s = integer("scene"); command = DeleteClip{t, s}; break; }
    }
    if (!ok) return std::nullopt;
    return command;
}

struct Result {
    bool ok{};
    juce::String error;     // why nothing was done (empty when ok)
    int failedCommand{-1};  // index of the command that was refused
    bool changed{};         // the commands changed the document (an undo step was recorded)
};

struct Preview : Result {
    explicit Preview(const ProjectDocument& document) : after(document) {}
    ProjectDocument after;      // the document as the commands would leave it
    juce::StringArray changes;  // one line per command, in order
};

// What a Plugins panel button (1 bypass, 2 remove, 3 move up, 4 move down) does to the rack
// it shows. Nothing, when a move has nowhere to go. Other problems are for the command to refuse.
inline std::optional<Command> pluginPanelCommand(const ProjectDocument& d, RackStage stage, int rack, int op, int slot) {
    if (op == 1) {
        const auto* found = sidechain_edit::rackOf(d, stage, rack);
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

class CommandEngine {
public:
    explicit CommandEngine(ProjectController& projectController) : controller(projectController) {}

    // Applies the commands to a copy of the document. The project, the engine and the undo history are untouched.
    Preview preview(const std::vector<Command>& commands, const clipboard_clip::Clipboard* supplied = nullptr) const {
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
    Preview preview(const Command& command) const { return preview(std::vector<Command>{command}); }

    // One command, one undo step. Repeated wheel edits can use a timed key;
    // a drag uses its own unique key with continuous=true until release.
    Result execute(const Command& command, const juce::String& coalesceKey = {}, bool continuous = false) {
        return batch({command}, label(command), coalesceKey, continuous);
    }

    // Every command, in order, as one undo step named `undoLabel`. If any command
    // would be refused, nothing changes: not the document, the engine or the history.
    Result batch(const std::vector<Command>& commands, const juce::String& undoLabel,
                 const juce::String& coalesceKey = {}, bool continuous = false) {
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

    // For a command that changes plugin racks. Live plugin state is captured only for an edit
    // that will be accepted and changes something, and the racks are rebuilt only if it did.
    template <class Capture, class Rebuild>
    Result executeWithPlugins(const Command& command, Capture&& capture, Rebuild&& rebuild) {
        if (!controller.canEditMidiClips() && sidechainEdit(command)) return refused("Stop recording before changing a sidechain key.");
        if (!controller.canEditMidiClips() && deviceEdit(command)) return refused("Stop recording before changing plugins.");
        const auto predicted = preview(command);
        if (!predicted.ok || !predicted.changed) return predicted;
        capture();
        auto result = execute(command);
        if (result.ok && result.changed) rebuild();
        return result;
    }
    // The same for a batch that changes plugin racks alongside other families (mixer, clips, macros), as one Undo step
    // (T1-02). The whole batch is predicted first, so a late refusal anywhere in it captures nothing, rebuilds nothing
    // and leaves the document, history and Redo as they were; live plugin state is captured once, just before the
    // batch runs, and the racks are rebuilt once, only if it changed something. A plugin that then fails to load is the
    // host's to report: the accepted edit stays, and one Undo still removes it.
    template <class Capture, class Rebuild>
    Result batchWithPlugins(const std::vector<Command>& commands, const juce::String& undoLabel, Capture&& capture, Rebuild&& rebuild) {
        if (controller.isBusy()) return refused("The project is busy; try again when it has finished.");
        const bool plugins = std::any_of(commands.begin(), commands.end(), [](const Command& c) { return deviceEdit(c).has_value() || sidechainEdit(c).has_value(); });
        if (plugins && !controller.canEditMidiClips()) return refused("Stop recording before changing plugins.");
        const auto predicted = preview(commands);
        if (!predicted.ok || !predicted.changed) return predicted;
        capture();
        auto result = batch(commands, undoLabel);
        if (result.ok && result.changed) rebuild();
        return result;
    }
    bool undo() { return controller.undo(); }
    bool redo() { return controller.redo(); }

private:
    static Result refused(const juce::String& why) { Result r; r.error = why; return r; }

    bool run(const Command& command, const clipboard_clip::Clipboard& clipboard) {
        if (const auto* c = std::get_if<SetTrackOutput>(&command)) {
            // An unchanged output is a no-op, not a failure: the rest of a batch still runs.
            return controller.document().tracks[static_cast<std::size_t>(c->track)].settings.output == c->bus || controller.setTrackOutput(c->track, c->bus);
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
        if (const auto edit = drumPadEdit(command)) return controller.applyDrumPadCommand(*edit);
        if (const auto* c = std::get_if<UnfreezeTrack>(&command)) return controller.applyUnfreezeCommand(c->track);
        if (const auto* c = std::get_if<SetProjectScale>(&command)) return controller.applyProjectScale(c->root, static_cast<ScaleType>(c->type));
        if (const auto* c = std::get_if<SetProjectTuning>(&command)) return controller.applyProjectTuning(detail::projectTuning(*c));
        if (const auto* c = std::get_if<SetRecordSettings>(&command)) return controller.applyRecordSettings(c->settings);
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

    ProjectController& controller;
};

// The transport's tempo control. Wheel steps within a moment are one Undo step; a drag calls
// this once, at release. Either way the engine ends on the project's tempo, even if refused.
inline Result setProjectTempo(ProjectController& controller, int bpm) {
    const auto result = CommandEngine(controller).execute(SetTempo{bpm}, "tempo");
    controller.endTempoAudition();
    return result;
}

// A deferred scale request belongs to the project the editor was showing. Refuse a stale
// scope before executing anything; the named command owns validation, notification and history.
inline bool setProjectScale(ProjectController& controller, int root, ScaleType type, std::uint32_t expectedScope) {
    return expectedScope == controller.document().identityScope
        && CommandEngine(controller).execute(SetProjectScale{root, static_cast<int>(type)}).ok;
}

// A successful isolated preparation captures dirty live state before the command
// establishes its Undo baseline. Refused targets never invoke host callbacks.
template <class Capture, class Rebuild>
Result installPluginPreset(ProjectController& controller, const preset_edit::Prepared& prepared,
    Capture&& capture, Rebuild&& rebuild) {
    if (!controller.canEditMidiClips()) {
        Result result; result.error = "Stop recording and wait for the current operation to finish."; return result;
    }
    if (const auto why = preset_edit::refusal(controller.document(), prepared, true); why.isNotEmpty()) {
        Result result; result.error = why; return result;
    }
    capture();
    auto result = CommandEngine(controller).execute(SetPluginPreset{prepared});
    if (result.ok && result.changed) rebuild();
    return result;
}

// Finished audio takes (and loop passes) go through RecordAudioTakes, one Undo step.
inline void routeAudioRecordingEdits(ProjectController& controller) {
    controller.recordAudioTakes = [&controller](const recorded_take::Prepared& prepared) {
        return CommandEngine(controller).execute(RecordAudioTakes{std::make_shared<const recorded_take::Prepared>(prepared)}).error;
    };
}

// Finished MIDI takes use the piano-roll note reducer with their own Undo label.
inline void routeMidiRecordingEdits(ProjectController& controller) {
    controller.recordMidiNotes = [&controller](int track, int scene, const PianoRollPattern& notes) {
        return CommandEngine(controller).batch(
            {SetClipNotes{track, scene, std::make_shared<const PianoRollPattern>(notes)}}, "Record MIDI").error;
    };
}

// T2-05: a recorded audio loop goes into its Session cell, looping, as one Undo step (ProjectController::pollAudioLoop).
inline void routeAudioLoopRecording(ProjectController& controller) {
    controller.recordAudioLoop = [&controller](int track, int scene, const juce::File& file, std::shared_ptr<SessionAudioClip> clip) -> juce::String {
        const auto plan = controller.prepareAudioImport(file, track, scene, true);
        if (!plan) return "That Session cell is no longer free for the loop.";
        const auto prepared = std::make_shared<const session_audio_import::Prepared>(session_audio_import::Prepared{*plan, {std::move(clip), {}}});
        const auto result = CommandEngine(controller).batch({ImportClipAudio{prepared}, SetClipAudioLoop{track, scene, true}}, "Record audio loop");
        controller.audioImportFinished(*prepared, result.error);
        return result.error;
    };
}

// Sends the controller's drum pad edits (the Drums page's load, clear, slice range and slice-to-pads actions, which
// decode and detect off the message thread before they edit) through the command engine. Returns why not, or nothing.
inline void routeDrumPadEdits(ProjectController& controller) {
    controller.drumPadCommands = [&controller](const drum_pad::Edit& e, const juce::String& undoLabel) {
        const Command command = e.kind == drum_pad::Kind::clear ? Command{ClearDrumPad{e.track, e.pad}}
            : e.kind == drum_pad::Kind::range ? Command{SetDrumPadSlice{e.track, e.pad, e.range.start, e.range.end}}
            : e.kind == drum_pad::Kind::load ? Command{LoadDrumSample{e.track, e.pad, e.path, e.clip}}
            : e.kind == drum_pad::Kind::clip ? Command{SliceClipToDrumPads{e.track, e.scene}}
                                             : Command{SliceDrumPad{e.track, e.pad, e.bounds}};
        return CommandEngine(controller).batch({command}, undoLabel).error;
    };
}

// Gives a rack channel a finished decode and tells the person what happened. The same file loaded
// again changes nothing in the project, so it makes no Undo step, but the new decode still plays.
// Record to Song (T2-05): the takes of a Session performance as Song clips of their Session cells, after what the
// Song already holds (from the next whole bar), as one Undo step.
inline std::int64_t performanceStart(const ProjectDocument& d) {
    std::int64_t end = 0;
    for (const auto& r : d.timeline.regions) end = std::max(end, r.start + r.length);
    return (end + timeline::ticksPerBar - 1) / timeline::ticksPerBar * timeline::ticksPerBar;
}
inline std::vector<Command> performanceCommands(const ProjectDocument& d, const std::vector<performance::Take>& takes) {
    std::vector<Command> list;
    const auto at = performanceStart(d);
    for (const auto& take : takes) {
        const auto start = at + static_cast<std::int64_t>(std::llround(take.start * static_cast<double>(timeline::ticksPerBeat)));
        const auto length = static_cast<std::int64_t>(std::llround((take.end - take.start) * static_cast<double>(timeline::ticksPerBeat)));
        if (length > 0) list.emplace_back(PlaceSongClip{take.track, take.scene, start, length});
    }
    return list;
}
inline Result recordPerformanceToSong(ProjectController& controller, const std::vector<performance::Take>& takes) {
    const auto list = performanceCommands(controller.document(), takes);
    if (list.empty()) { Result r; r.ok = true; return r; }
    return CommandEngine(controller).batch(list, "Record performance to Song");
}

inline Result quickSampleToRack(ProjectController& controller, const SessionClip& source, bool granular = false) {
    if (!controller.canEditMidiClips())
        return {false, "Finish the current operation before creating a sampler."};
    const auto name = juce::File::createFileWithoutCheckingPath(source.audioFilePath).getFileNameWithoutExtension();
    const int channel = controller.document().channelRack.channelCount;
    std::vector<Command> commands{AddRackChannel{},
        LoadRackSample{channel, source.audioFilePath, name, source.audio, true}};
    if (granular) commands.emplace_back(SetRackChannelGranular{channel, true});
    return CommandEngine(controller).batch(commands, granular ? "Quick granular sample" : "Quick sample");
}

// Quick resynthesis (T2-01): a new sampler channel sharing the clip's decoded audio, its pitch and harmonics measured
// here and resynthesis turned on, as one Undo step. The pitch is looked for 30% into the audio, then in the middle,
// then near the start; audio with no clear pitch changes nothing. Message thread: the measurement reads at most a
// minute of audio, but only a few thousand frames around each position are analysed.
inline constexpr std::array<double, 3> quickResynthesisPositions{0.3, 0.5, 0.1};
inline Result quickResynthesisToRack(ProjectController& controller, const SessionClip& source) {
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

// Audio to MIDI, melody (CONV-01): the melody of a Session audio clip as a MIDI clip in the next empty cell below it on
// its track (the first empty one above when none is below), at the project tempo, as one Undo step. Message thread:
// at most a minute of audio is read.
struct AudioToMidiResult { Result result; int scene{-1}; int notes{}; bool truncated{}; };
inline AudioToMidiResult audioToMidi(ProjectController& controller, int track, int scene, bool drums = false) {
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
    out.notes = static_cast<int>(pattern->count);
    out.result = CommandEngine(controller).batch({CreateClip{track, out.scene}, SetClipNotes{track, out.scene, pattern}}, drums ? "Drums to MIDI" : "Audio to MIDI");
    return out;
}

// Chords to MIDI (CONV-01 part 3): the harmony of a Session audio clip, named bar by bar (and by half bar) as the chord
// track's detection names it (ChordDetectAudio.h), written as block chords (root position, from the octave of C3) in
// the next empty cell of the track, at the project tempo, as one Undo step. At most 16 bars are read.
inline AudioToMidiResult chordsToMidi(ProjectController& controller, int track, int scene) {
    AudioToMidiResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed()) return refuse("Chords to MIDI needs the clip's audio decoded in memory.");
    for (int n = 1; n < d.sceneCount() && out.scene < 0; ++n) {
        const int s = (scene + n) % d.sceneCount();
        if (!d.cellClip(track, s)) out.scene = s;
    }
    if (out.scene < 0) return refuse("There is no empty cell on this track for the MIDI clip. Add a scene first.");
    // The clip as a region from bar 1 of a song at the project tempo, as long as its audio (at most 16 bars).
    const double seconds = static_cast<double>(clip.audio->frames) / clip.audio->sampleRate;
    const double barSeconds = 4.0 * 60.0 / std::max(1, d.bpm);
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
    out.notes = static_cast<int>(pattern->count);
    out.result = CommandEngine(controller).batch({CreateClip{track, out.scene}, SetClipNotes{track, out.scene, pattern}}, "Chords to MIDI");
    return out;
}

// Pitch-correct to the project scale (PITCH-01, first step): a Session audio clip pulled to the nearest notes of the
// project scale, offline (PitchCorrectRender.h), saved as a WAV in `folder` and placed in the next empty cell of its
// track (the original stays as it was), as one Undo step. Message thread: at most a minute of decoded audio.
// The next empty Session cell after `scene` on `track` (wrapping to the ones above), or -1.
inline int nextEmptyCell(const ProjectDocument& d, int track, int scene) {
    for (int n = 1; n < d.sceneCount(); ++n) {
        const int s = (scene + n) % d.sceneCount();
        if (!d.cellClip(track, s)) return s;
    }
    return -1;
}

// Audio made from a clip: saved as "<name><suffix>.wav" in `folder` (never over an existing file) and placed in the
// empty cell (track, scene) as one Undo step named `label`. Returns why not in `error`; `file` is the WAV written.
struct RenderedClipResult { Result result; juce::File file; };
inline RenderedClipResult saveAndPlaceClip(ProjectController& controller, int track, int scene, const juce::File& folder, const juce::String& sourcePath,
                                           const juce::String& suffix, std::shared_ptr<SessionAudioClip> clip, const juce::String& label) {
    RenderedClipResult out;
    if (!clip || !clip->valid()) { out.result.error = "The new audio could not be made (out of memory?)."; return out; }
    if (!folder.isDirectory() && !folder.createDirectory()) { out.result.error = "Cannot create the folder " + folder.getFullPathName(); return out; }
    auto name = juce::File::createFileWithoutCheckingPath(sourcePath).getFileNameWithoutExtension();
    if (name.isEmpty()) name = "Audio";
    out.file = folder.getNonexistentChildFile(name + suffix, ".wav", false);
    const std::atomic<bool> never{false};
    juce::String writeError;
    if (!writeClipWav(out.file, *clip, never, writeError)) { out.result.error = writeError; return out; }
    const auto plan = controller.prepareAudioImport(out.file, track, scene, true);
    if (!plan) { out.result.error = "That Session cell cannot take audio right now."; return out; }
    const auto prepared = std::make_shared<const session_audio_import::Prepared>(session_audio_import::Prepared{*plan, {std::move(clip), {}}});
    out.result = CommandEngine(controller).batch({ImportClipAudio{prepared}}, label);
    return out;
}

struct PitchCorrectClipResult { Result result; int scene{-1}; juce::File file; };
inline PitchCorrectClipResult pitchCorrectClip(ProjectController& controller, int track, int scene, const juce::File& folder, float speedMs = 0.0f) {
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

// Match to the project tempo (TEMPO-02): a Session audio clip's tempo is detected (ClipTempo.h), and the clip is
// time-stretched with its pitch kept (TempoWarp.h) to the project tempo, saved as a WAV in `folder` and placed in the
// next empty cell of its track as one Undo step; the original stays. Of the detected tempo's half, itself and double,
// the one nearest the project tempo is taken (a steady beat fits all three). A loop fitted to whole bars comes out
// exactly that many bars long at the project tempo. Message thread: at most a minute of decoded audio.
struct TempoMatchResult { Result result; int scene{-1}; juce::File file; double heard{}; int bars{}; };
inline TempoMatchResult matchClipToTempo(ProjectController& controller, int track, int scene, const juce::File& folder) {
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
    const auto placed = saveAndPlaceClip(controller, track, target, folder, clip.audioFilePath, " at " + juce::String(d.bpm) + " BPM",
                                         std::move(warped), "Match clip to tempo");
    if (!placed.result.ok) return refuse(placed.result.error);
    out.result = placed.result; out.file = placed.file;
    return out;
}

// Tempo from a clip (TEMPO-02): the project tempo set to a Session audio clip's detected tempo (ClipTempo.h), rounded
// to a whole BPM, as one Undo step. A steady beat fits half and double its tempo about as well, so the detector takes
// the one nearest 125 BPM; the status says so. Message thread: at most the first minute is read.
struct ClipTempoResult { Result result; std::optional<clip_tempo::Estimate> tempo; int bpm{}; };
inline ClipTempoResult tempoFromClip(ProjectController& controller, int track, int scene) {
    ClipTempoResult out;
    const auto refuse = [&](const juce::String& why) { out.result.error = why; return out; };
    const auto& d = controller.document();
    if (!controller.canEditMidiClips()) return refuse("Finish the current operation first.");
    if (!d.isValidCell(track, scene)) return refuse("Choose a Session audio clip.");
    const auto clip = d.clip(track, scene);
    if (!clip.audio || clip.audio->streamed() || clip.audio->keyZones) return refuse("Tempo detection needs the clip's audio decoded in memory.");
    if (static_cast<double>(clip.audio->frames) / clip.audio->sampleRate < tempodetect::minSeconds)
        return refuse("That clip is too short to find a tempo (it needs at least " + juce::String(tempodetect::minSeconds, 0) + " seconds).");
    out.tempo = clip_tempo::knownOrEstimate(*clip.audio);   // heard on import when it could be
    if (!out.tempo) return refuse("No steady tempo was found in that clip. The project tempo is unchanged.");
    out.bpm = juce::jlimit(static_cast<int>(timeline::minTempo), static_cast<int>(timeline::maxTempo), juce::roundToInt(out.tempo->bpm));
    if (out.bpm == d.bpm) { out.result.ok = true; return out; }
    out.result = CommandEngine(controller).batch({SetTempo{out.bpm}}, "Tempo from clip");
    return out;
}

inline Result loadDecodedRackSample(ProjectController& controller, const juce::File& file, int channel, std::shared_ptr<SessionAudioClip> clip) {
    const auto path = file.getFullPathName();
    auto result = CommandEngine(controller).execute(LoadRackSample{channel, path, file.getFileNameWithoutExtension(), clip});
    if (result.ok && !result.changed && !controller.replaceRackSampleAudio(path.toStdString(), clip)) {
        result.ok = false;
        result.error = "Session audio storage is full (512 MiB limit)";
    }
    controller.rackSampleFinished(file, result.error);
    return result;
}

// Decodes an audio file off the message thread, then runs LoadRackSample on the result.
inline void loadRackSample(ProjectController& controller, const juce::File& file, int channel) {
    if (controller.isBusy()) { controller.reportAudioImportRefusal("The project is busy; try again when it has finished.", file); return; }
    controller.decodeRackSample(file, [&controller, file, channel](const AudioClipImportResult& decoded) {
        if (decoded.clip) loadDecodedRackSample(controller, file, channel, decoded.clip);
        else controller.reportAudioImportRefusal("Could not load sample: " + decoded.error, file);
    });
}

// Gives a rack channel the decoded files of a multisample and tells the person what happened.
inline Result loadDecodedRackMultisample(ProjectController& controller, const std::vector<juce::File>& files, int channel,
                                         std::vector<std::shared_ptr<SessionAudioClip>> clips) {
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

// Decodes a multisample's files off the message thread, then runs LoadRackMultisample on them.
inline void loadRackMultisample(ProjectController& controller, std::vector<juce::File> files, int channel) {
    if (files.empty()) return;
    if (controller.isBusy()) { controller.reportAudioImportRefusal("The project is busy; try again when it has finished.", files.front()); return; }
    if (files.size() < 2 || files.size() > static_cast<std::size_t>(rack::maxKeyZones)) {
        controller.reportAudioImportRefusal("Choose 2 to " + juce::String(rack::maxKeyZones) + " files for a multisample.", files.front()); return;
    }
    controller.decodeRackSamples(files, [&controller, files, channel](const std::vector<AudioClipImportResult>& decoded) {
        std::vector<std::shared_ptr<SessionAudioClip>> clips;
        for (std::size_t k = 0; k < decoded.size(); ++k) {
            if (!decoded[k].clip) { controller.reportAudioImportRefusal("Could not load " + files[k].getFileName() + ": " + decoded[k].error, files[k]); return; }
            clips.push_back(decoded[k].clip);
        }
        loadDecodedRackMultisample(controller, files, channel, std::move(clips));
    });
}

inline void relinkMissingAudio(ProjectController& controller, const juce::File& folder) {
    controller.relinkMissingAudio(folder, [&controller](auto prepared) {
        CommandEngine(controller).execute(RelinkAudio{std::move(prepared)});
    });
}

// The entry points for audio bound for a Session cell. Each ends in ImportClipAudio,
// so there is one set of checks, one reducer and one Undo step.

// Installs a finished decode and tells the person what happened.
inline Result importPreparedAudio(ProjectController& controller, session_audio_import::Prepared prepared) {
    const auto shared = std::make_shared<const session_audio_import::Prepared>(std::move(prepared));
    const auto result = CommandEngine(controller).execute(ImportClipAudio{shared});
    controller.audioImportFinished(*shared, result.error);
    return result;
}

namespace detail {
inline void decodeThenImport(ProjectController& controller, session_audio_import::Plan plan) {
    controller.decodeAudioImport(std::move(plan), [&controller](const session_audio_import::Prepared& prepared) { importPreparedAudio(controller, prepared); });
}
} // namespace detail

// A file for a Session cell, replacing any audio it holds (the Import audio button).
inline void importAudioFile(ProjectController& controller, const juce::File& file, int track, int scene) {
    auto plan = controller.prepareAudioImport(file, track, scene);
    if (!plan) { controller.reportAudioImportRefusal("Choose an editable Session cell and stop recording before importing audio.", file); return; }
    detail::decodeThenImport(controller, std::move(*plan));
}

// A file dropped from the sample browser or Explorer: only an empty cell takes it.
inline void importSampleToCell(ProjectController& controller, const juce::File& file, int track, int scene) {
    if (!controller.canEditMidiClips()) return;
    auto plan = controller.prepareAudioImport(file, track, scene, true);
    if (!plan) { controller.reportAudioImportRefusal("Choose an empty, unfrozen Session cell.", file); return; }
    detail::decodeThenImport(controller, std::move(*plan));
}

// A file from the sample browser or Explorer placed on the Song at a tick: decoded off the message thread, then one
// ImportSongAudio. `keepClips` refuses a sample that would cover Song clips (a drop); without it they give way.
inline void importSampleToSong(ProjectController& controller, const juce::File& file, int track, std::int64_t tick, bool keepClips = false) {
    controller.decodeSongSample(file, track, [&controller, file, track, tick, keepClips](std::shared_ptr<SessionAudioClip> clip) {
        const auto result = CommandEngine(controller).execute(ImportSongAudio{{track, tick, file, std::move(clip), keepClips}});
        controller.songSampleImported(file, result.ok && result.changed ? juce::String{} : result.error);
    });
}

// Audio that was decoded elsewhere: a finished take or a tempo render.
inline Result installDecodedAudio(ProjectController& controller, const juce::File& file, int track, int scene, std::shared_ptr<SessionAudioClip> clip) {
    const auto plan = controller.prepareAudioImport(file, track, scene);
    if (!plan) {
        Result refused; refused.error = "That Session cell cannot take audio right now.";
        controller.reportAudioImportRefusal(refused.error, file);
        return refused;
    }
    return importPreparedAudio(controller, {*plan, {std::move(clip), {}}});
}

} // namespace alien::command
