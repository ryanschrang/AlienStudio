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
#include <type_traits>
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
// A Session track's drum settings (INST-06) and string settings (INST-05) for its synth preset, relative to the preset
// and in the ranges of SetRackChannelDrum and SetRackChannelStrings. The defaults leave the preset as it is.
struct SetTrackDrum { int track{-1}; double tune{0}, decay{1}, punch{1}, noise{1}, tone{0}; };
struct SetTrackStrings { int track{-1}; double position{1}, brightness{0}, ring{1}, stiffness{0}, pressure{0}, speed{0}; };
// A track's external MIDI output target and transport/controller options.
struct SetTrackMidiOutput { int track{-1}; juce::String device, deviceName; int channel{1}; };
struct SetTrackMidiOutputOptions { int track{-1}; bool clock{}, programChange{true}; double offsetMs{}; };
// The live synth's (SetLivePreset's) drum and string settings, in the same ranges.
struct SetLiveDrum { double tune{0}, decay{1}, punch{1}, noise{1}, tone{0}; };
struct SetLiveStrings { double position{1}, brightness{0}, ring{1}, stiffness{0}, pressure{0}, speed{0}; };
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
// P0-04: the format, bit depth, dither and sample rate Export song offers first, saved with the project.
struct SetExportSettings { ExportFileSettings settings; };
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
// A drum-synth channel's drum settings (INST-06), relative to its preset: tune in semitones (-24 to 24), decay, punch
// and noise as multiples (0.25-4, 0-2, 0-2) and tone in octaves (-2 to 2). The defaults leave the preset as it is.
struct SetRackChannelDrum { int channel{-1}; double tune{0}, decay{1}, punch{1}, noise{1}, tone{0}; };
// A string-synth channel's string settings (INST-05 part 6), relative to its preset: position and ring as multiples
// (0.25-2, 0.25-4), brightness moved by -0.5 to 0.5, stiffness added (0-0.01), and the bow's pressure and speed moved by
// -0.5 to 0.5. The defaults leave the preset as it is.
struct SetRackChannelStrings { int channel{-1}; double position{1}, brightness{0}, ring{1}, stiffness{0}, pressure{0}, speed{0}; };


using CommandVariant = std::variant<CreateTrack, DeleteTrack, MoveTrack, RenameTrack, ColorTrack, SetTrackVolume, SetTrackPan, SetTrackMute, SetTrackSolo, CreateClip, DuplicateClip, MakeClipUnique, CreateScene, DuplicateScene, MoveScene, RenameScene, DeleteScene, DeleteClip, PasteClip, PasteLinkedClip, MoveClip, CreateRackPattern, AssignRackClip, RemoveClipAudio, SetMasterVolume, ImportClipAudio, SetTrackSend, SetTrackSendMode, CreateReturn, RenameReturn, DeleteReturn, SetReturnVolume, SetReturnPan, SetReturnMute, CreateBus, RenameBus, DeleteBus, SetBusVolume, SetBusPan, SetBusMute, SetBusSolo, SetTrackOutput, SetSidechain, InsertDevice, RemoveDevice, MoveDevice, SetDeviceBypass, SetTempo, SetTempoChange, MoveTempoChange, RemoveTempoChange, ClearTempoChanges, SetMeterChange, RemoveMeterChange, ClearMeterChanges, AddRackChannel, AddRackSynthChannel, RemoveRackChannel, MoveRackChannel, DuplicateRackChannel, RenameRackChannel, SetRackChannelVolume, SetRackChannelPan, SetRackChannelMute, SetRackChannelSolo, SetRackChannelOutput, SetRackChannelChoke, SetRackStep, SetRackStepValue, FillRackSteps, RotateRackSteps, ReverseRackSteps, RepeatRackSteps, ClearRackSteps, SetRackPatternLength, SetRackSwing, CloneRackPattern, ClearRackPattern, RenameRackPattern, DeleteRackPattern, SetRackChannelSound, SilenceRackChannel, SetRackChannelSynth, SetRackChannelPlugin, PasteRackSteps, SetRackChannelNotes, ImportRackGroove, LoadRackSample, AddSongMarker, MoveSongMarker, RenameSongMarker, ColourSongMarker, RemoveSongMarker, SetSongLoop, MoveSongClips, TrimSongClipStart, TrimSongClipEnd, SlipSongClips, DeleteSongClips, SetSongClipsMuted, SetSongClipGain, SetSongClipFades, SetSongClipFadeIn, SetSongClipFadeOut, SetSongClipFadeShape, RemoveSongClipFades, CrossfadeSongClips, GroupSongClips, UngroupSongClips, LoopSongClips, ReverseSongClips, SplitSongClips, DuplicateSongClips, CopySongClips, AddSongSection, EditSongSection, RemoveSongSection, AddSongChord, EditSongChord, RemoveSongChord, SetSongLength, CompSongTake, ForgetSongTake, SetSongClipWarp, AddSongWarpMarker, MoveSongWarpMarker, RemoveSongWarpMarker, SetAutomationRead, AddAutomationPoint, MoveAutomationPoint, RemoveAutomationPoint, PlaceSongClip, PasteSongClips, SetClipNotes, SetPlacementClipNotes, SliceRackChannel, SetLivePreset, SetLaunchQuantization, SetRackChannelKeySlices, SetStepOn, SetStepPitch, SetStepVelocity, SetTrackSound, ImportSongAudio, SetTrackArmed, SetTrackInput, SetTrackMonitor, NewSongClip, MakeSongClipUnique, SetProjectScale, SetRecordSettings, ClearDrumPad, SetDrumPadSlice, LoadDrumSample, SliceDrumPad, SliceClipToDrumPads, MoveSongSection, UnfreezeTrack, RelinkAudio, SetConvolutionResponse, PlaceHarmonicMidi, FreezeTrack, LoadRackMultisample, SetRackMacro, RenameRackMacro, MapRackMacro, UnmapRackMacro, SetRackChannelKeyZone, RemoveRackChannelKeyZone, CopySongSection, SetPluginPreset, SwapSongSections, RecordAudioTakes, SetRackChannelGranular, SetRackChannelLayers, AddInstrumentLayer, RemoveInstrumentLayer, SetInstrumentLayer, AddLayerEffect, RemoveLayerEffect, SetRackChannelResynthesis, SetSceneFollowAction, StoreMacroVariation, RemoveMacroVariation, SetClipAudioLoop, SetClipFollowAction, SetRackRowLength, SetRackRowRate, SetProjectTuning, RenameMacroVariation, SetRackChannelDrum, SetRackChannelStrings, SetTrackDrum, SetTrackStrings, SetLiveDrum, SetLiveStrings, SetExportSettings, SetTrackMidiOutput, SetTrackMidiOutputOptions>;
// Command is the variant above. Its copy, move and destructor are compiled once (CommandLifetime.cpp,
// CommandCopyAssign.cpp, CommandMoveAssign.cpp): with about two hundred alternatives each is a large template
// instantiation, and every file that copied or stored a Command used to compile its own (a 4-6 GB compile each).
// It is used exactly like the variant: std::visit, std::get_if, holds_alternative and index() all work on it.
// New commands are added to CommandVariant (and to names and labels below, and to the end of CommandConvert3.cpp). Using the standard variant functions on
// a class derived from std::variant (P2162) sets a deliberate compiler floor: MSVC 19.10+, GCC 11.3+, Clang 12+.
struct Command : CommandVariant {
    Command() = default;
    // Any command converts to a Command, as it would to the variant. (Not inherited constructors: GCC 13
    // fails on those in a braced list of commands.) It hands a copy of the command to the constructor below.
    template <class T, class = std::enable_if_t<!std::is_same_v<std::remove_cvref_t<T>, Command>
                                                && std::is_constructible_v<CommandVariant, T>>>
    Command(T&& command) : Command(std::in_place_type<std::remove_cvref_t<T>>, std::remove_cvref_t<T>(std::forward<T>(command))) {}
    // Holds `command` as the alternative C. Compiled once for every command type, in CommandConvert1-3.cpp:
    // building one alternative of this variant is itself a deep template instantiation.
    template <class C>
    Command(std::in_place_type_t<C>, C&& command);
    using CommandVariant::operator=;
    Command(const Command&);
    Command(Command&&) noexcept(std::is_nothrow_move_constructible_v<CommandVariant>);
    Command& operator=(const Command&);
    Command& operator=(Command&&) noexcept(std::is_nothrow_move_assignable_v<CommandVariant>);
    ~Command();
};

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
inline constexpr std::array<const char*, 197> names{"CreateTrack", "DeleteTrack", "MoveTrack", "RenameTrack", "ColorTrack", "SetTrackVolume", "SetTrackPan", "SetTrackMute", "SetTrackSolo", "CreateClip", "DuplicateClip", "MakeClipUnique", "CreateScene", "DuplicateScene", "MoveScene", "RenameScene", "DeleteScene", "DeleteClip", "PasteClip", "PasteLinkedClip", "MoveClip", "CreateRackPattern", "AssignRackClip", "RemoveClipAudio", "SetMasterVolume", "ImportClipAudio", "SetTrackSend", "SetTrackSendMode", "CreateReturn", "RenameReturn", "DeleteReturn", "SetReturnVolume", "SetReturnPan", "SetReturnMute", "CreateBus", "RenameBus", "DeleteBus", "SetBusVolume", "SetBusPan", "SetBusMute", "SetBusSolo", "SetTrackOutput", "SetSidechain", "InsertDevice", "RemoveDevice", "MoveDevice", "SetDeviceBypass", "SetTempo", "SetTempoChange", "MoveTempoChange", "RemoveTempoChange", "ClearTempoChanges", "SetMeterChange", "RemoveMeterChange", "ClearMeterChanges", "AddRackChannel", "AddRackSynthChannel", "RemoveRackChannel", "MoveRackChannel", "DuplicateRackChannel", "RenameRackChannel", "SetRackChannelVolume", "SetRackChannelPan", "SetRackChannelMute", "SetRackChannelSolo", "SetRackChannelOutput", "SetRackChannelChoke", "SetRackStep", "SetRackStepValue", "FillRackSteps", "RotateRackSteps", "ReverseRackSteps", "RepeatRackSteps", "ClearRackSteps", "SetRackPatternLength", "SetRackSwing", "CloneRackPattern", "ClearRackPattern", "RenameRackPattern", "DeleteRackPattern", "SetRackChannelSound", "SilenceRackChannel", "SetRackChannelSynth", "SetRackChannelPlugin", "PasteRackSteps", "SetRackChannelNotes", "ImportRackGroove", "LoadRackSample", "AddSongMarker", "MoveSongMarker", "RenameSongMarker", "ColourSongMarker", "RemoveSongMarker", "SetSongLoop", "MoveSongClips", "TrimSongClipStart", "TrimSongClipEnd", "SlipSongClips", "DeleteSongClips", "SetSongClipsMuted", "SetSongClipGain", "SetSongClipFades", "SetSongClipFadeIn", "SetSongClipFadeOut", "SetSongClipFadeShape", "RemoveSongClipFades", "CrossfadeSongClips", "GroupSongClips", "UngroupSongClips", "LoopSongClips", "ReverseSongClips", "SplitSongClips", "DuplicateSongClips", "CopySongClips", "AddSongSection", "EditSongSection", "RemoveSongSection", "AddSongChord", "EditSongChord", "RemoveSongChord", "SetSongLength", "CompSongTake", "ForgetSongTake", "SetSongClipWarp", "AddSongWarpMarker", "MoveSongWarpMarker", "RemoveSongWarpMarker", "SetAutomationRead", "AddAutomationPoint", "MoveAutomationPoint", "RemoveAutomationPoint", "PlaceSongClip", "PasteSongClips", "SetClipNotes", "SetPlacementClipNotes", "SliceRackChannel", "SetLivePreset", "SetLaunchQuantization", "SetRackChannelKeySlices", "SetStepOn", "SetStepPitch", "SetStepVelocity", "SetTrackSound", "ImportSongAudio", "SetTrackArmed", "SetTrackInput", "SetTrackMonitor", "NewSongClip", "MakeSongClipUnique", "SetProjectScale", "SetRecordSettings", "ClearDrumPad", "SetDrumPadSlice", "LoadDrumSample", "SliceDrumPad", "SliceClipToDrumPads", "MoveSongSection", "UnfreezeTrack", "RelinkAudio", "SetConvolutionResponse", "PlaceHarmonicMidi", "FreezeTrack", "LoadRackMultisample", "SetRackMacro", "RenameRackMacro", "MapRackMacro", "UnmapRackMacro", "SetRackChannelKeyZone", "RemoveRackChannelKeyZone", "CopySongSection", "SetPluginPreset", "SwapSongSections", "RecordAudioTakes", "SetRackChannelGranular", "SetRackChannelLayers", "AddInstrumentLayer", "RemoveInstrumentLayer", "SetInstrumentLayer", "AddLayerEffect", "RemoveLayerEffect", "SetRackChannelResynthesis", "SetSceneFollowAction", "StoreMacroVariation", "RemoveMacroVariation", "SetClipAudioLoop", "SetClipFollowAction", "SetRackRowLength", "SetRackRowRate", "SetProjectTuning", "RenameMacroVariation", "SetRackChannelDrum", "SetRackChannelStrings", "SetTrackDrum", "SetTrackStrings", "SetLiveDrum", "SetLiveStrings", "SetExportSettings"};
inline constexpr std::array<const char*, 197> labels{"Add track", "Delete track", "Move track", "Rename track", "Colour track", "Set track volume", "Set track pan", "Set track mute", "Set track solo", "Create MIDI clip", "Duplicate clip", "Make clip independent", "Add scene", "Duplicate scene", "Move scene", "Rename scene", "Delete scene", "Clear clip", "Paste clip", "Paste linked clip", "Move clip", "New pattern", "Assign rack clip", "Remove audio", "Set master volume", "Import audio", "Set send level", "Set send mode", "Add return", "Rename return", "Remove return", "Set return volume", "Set return pan", "Set return mute", "Add bus", "Rename bus", "Delete bus", "Set bus volume", "Set bus pan", "Set bus mute", "Set bus solo", "Set track output", "Set sidechain", "Insert device", "Remove device", "Move device", "Set device bypass", "Change tempo", "Tempo change", "Move tempo change", "Remove tempo change", "Remove tempo changes", "Time signature change", "Remove time signature change", "Remove time signature changes", "Add channel", "Add synth channel", "Delete channel", "Move channel", "Duplicate channel", "Rename channel", "Change channel volume", "Change channel pan", "Mute channel", "Solo channel", "Route channel", "Change choke group", "Edit step", "Edit step", "Edit channel steps", "Edit channel steps", "Edit channel steps", "Edit channel steps", "Clear channel", "Change pattern length", "Change swing", "Clone pattern", "Clear pattern", "Rename pattern", "Delete pattern", "Change channel sound", "Silence channel", "Change channel instrument", "Change channel instrument", "Paste steps", "Edit channel notes", "Import drum groove", "Load channel sample", "Add marker", "Move marker", "Rename marker", "Colour marker", "Delete marker", "Set loop", "Move clips", "Trim clip start", "Resize clip", "Slip clips", "Delete clips", "Mute clips", "Set clip gain", "Fade clips", "Fade in", "Fade out", "Fade shape", "Remove fades", "Crossfade clips", "Group clips", "Ungroup clips", "Loop clip source", "Reverse clips", "Split", "Duplicate", "Copy clips", "Add Song section", "Edit Song section", "Delete Song section", "Add Song chord", "Edit Song chord", "Delete Song chord", "Change song length", "Comp recording take", "Forget recording take", "Set warp markers", "Add warp marker", "Move warp marker", "Remove warp marker", "Set automation read", "Add automation point", "Move automation point", "Remove automation point", "Place Song clip", "Paste", "Edit notes", "Edit notes", "Slice channel", "Change live sound", "Change launch timing", "Slices on keys", "Toggle step", "Change step pitch", "Change step velocity", "Change track sound", "Import sample to Song", "Arm track", "Change track input", "Change input monitoring", "New clip", "Make placement unique", "Set project key and scale", "Change recording settings", "Clear drum pad", "Edit drum slice", "Load drum sample", "Slice sample to pads", "Slice sample to 8 pads", "Move section and clips", "Unfreeze track", "Relink audio", "Change convolution response", "Create harmonic MIDI clip", "Freeze track", "Load multisample", "Move macro", "Rename macro", "Map macro", "Unmap macro", "Edit key zone", "Remove key zone", "Copy section and clips", "Load plugin preset", "Swap sections", "Record take", "Change granular", "Change layer", "Add instrument layer", "Remove instrument layer", "Change instrument layer", "Add layer FX", "Remove layer FX", "Change resynthesis", "Set scene follow action", "Store macro variation", "Remove macro variation", "Loop clip audio", "Set clip follow action", "Set row length", "Set row rate", "Set tuning", "Rename macro variation", "Set drum settings", "Set string settings", "Set track drum settings", "Set track string settings", "Set live drum settings", "Set live string settings", "Change export settings"};
inline constexpr std::size_t stableCommandCount = names.size() + 2;
inline constexpr std::array<const char*, 2> appendedNames{"SetTrackMidiOutput", "SetTrackMidiOutputOptions"};
inline constexpr std::array<const char*, 2> appendedLabels{"Set track MIDI output", "Set track MIDI output options"};
inline constexpr const char* stableName(std::size_t index) noexcept {
    return index < names.size() ? names[index] : index < stableCommandCount ? appendedNames[index - names.size()] : "";
}
inline constexpr const char* stableLabel(std::size_t index) noexcept {
    return index < labels.size() ? labels[index] : index < stableCommandCount ? appendedLabels[index - labels.size()] : "";
}
static_assert(names.size() + appendedNames.size() == std::variant_size_v<CommandVariant> && labels.size() == names.size());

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
inline juce::String name(const Command& command) { return detail::stableName(command.index()); }
// What the undo menu shows for the command on its own.
inline juce::String label(const CommandVariant& command) {
    if (const auto* edit = std::get_if<PlaceHarmonicMidi>(&command))
        return std::holds_alternative<timeline::SongChord>(edit->source)
            ? "Create chord MIDI clip" : "Create section progression MIDI";
    return detail::stableLabel(command.index());
}

inline std::optional<midi_clip::Edit> midiEdit(const CommandVariant& command) {
    if(const auto* c=std::get_if<CreateClip>(&command)) return midi_clip::Edit{midi_clip::Kind::create,c->track,c->scene};
    return {};
}

inline std::optional<rack_command::Edit> rackEdit(const CommandVariant& command) {
    if (std::holds_alternative<CreateRackPattern>(command)) return rack_command::Edit{rack_command::Kind::create};
    if (const auto* c = std::get_if<AssignRackClip>(&command)) return rack_command::Edit{rack_command::Kind::assign, c->track, c->scene, c->clip};
    return {};
}

inline std::optional<session_clip::Duplicate> duplicateEdit(const CommandVariant& command) {
    if (const auto* c = std::get_if<DuplicateClip>(&command)) return session_clip::Duplicate{c->track, c->scene, c->toTrack, c->toScene, c->linked};
    return {};
}

inline std::optional<session_clip::Move> moveEdit(const CommandVariant& command) {
    if (const auto* c = std::get_if<MoveClip>(&command)) return session_clip::Move{c->track, c->scene, c->toTrack, c->toScene};
    return {};
}

inline std::optional<clipboard_clip::Edit> clipboardEdit(const CommandVariant& command) {
    using Kind = clipboard_clip::Kind;
    if (const auto* c = std::get_if<PasteClip>(&command)) return clipboard_clip::Edit{Kind::paste, c->track, c->scene};
    if (const auto* c = std::get_if<PasteLinkedClip>(&command)) return clipboard_clip::Edit{Kind::link, c->track, c->scene};
    if (const auto* c = std::get_if<MakeClipUnique>(&command)) return clipboard_clip::Edit{Kind::unique, c->track, c->scene};
    return {};
}

inline std::optional<return_edit::Edit> returnEdit(const CommandVariant& command) {
    using Kind = return_edit::Kind;
    if (std::holds_alternative<CreateReturn>(command)) return return_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameReturn>(&command)) return return_edit::Edit{Kind::rename, c->returnSlot, c->name};
    if (const auto* c = std::get_if<DeleteReturn>(&command)) return return_edit::Edit{Kind::remove, c->returnSlot};
    return {};
}

inline std::optional<bus_edit::Edit> busEdit(const CommandVariant& command) {
    using Kind = bus_edit::Kind;
    if (std::holds_alternative<CreateBus>(command)) return bus_edit::Edit{Kind::create};
    if (const auto* c = std::get_if<RenameBus>(&command)) return bus_edit::Edit{Kind::rename, c->bus, c->name};
    if (const auto* c = std::get_if<DeleteBus>(&command)) return bus_edit::Edit{Kind::remove, c->bus};
    return {};
}

inline std::optional<device_edit::Edit> deviceEdit(const CommandVariant& command) {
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

inline std::optional<macro_edit::Edit> macroEdit(const CommandVariant& command) {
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
inline std::optional<sidechain_edit::Edit> sidechainEdit(const CommandVariant& command) {
    if (const auto* c = std::get_if<SetSidechain>(&command)) return sidechain_edit::Edit{c->stage, c->rack, c->effect, c->from, c->source};
    return {};
}

inline std::optional<tempo_edit::Edit> tempoEdit(const CommandVariant& command) {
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
inline std::optional<drum_pad::Edit> drumPadEdit(const CommandVariant& command) {
    drum_pad::Edit e;
    if (const auto* c = std::get_if<ClearDrumPad>(&command)) { e.kind = drum_pad::Kind::clear; e.track = c->track; e.pad = c->pad; return e; }
    if (const auto* c = std::get_if<SetDrumPadSlice>(&command)) { e.kind = drum_pad::Kind::range; e.track = c->track; e.pad = c->pad; e.range = {c->start, c->end}; return e; }
    if (const auto* c = std::get_if<LoadDrumSample>(&command)) { e.kind = drum_pad::Kind::load; e.track = c->track; e.pad = c->pad; e.path = c->path; e.clip = c->clip; return e; }
    if (const auto* c = std::get_if<SliceDrumPad>(&command)) { e.kind = drum_pad::Kind::slice; e.track = c->track; e.pad = c->pad; e.bounds = c->bounds; return e; }
    if (const auto* c = std::get_if<SliceClipToDrumPads>(&command)) { e.kind = drum_pad::Kind::clip; e.track = c->track; e.scene = c->scene; return e; }
    return std::nullopt;
}
inline std::optional<rack_channel::Edit> rackChannelEdit(const CommandVariant& command) {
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

inline std::optional<song_clip::Edit> songClipEdit(const CommandVariant& command) {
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

inline std::optional<automation_edit::Edit> automationEdit(const CommandVariant& command) {
    using Kind = automation_edit::Kind;
    automation_edit::Edit e;
    if (const auto* c = std::get_if<SetAutomationRead>(&command)) { e.kind = Kind::setRead; e.lane = c->lane; e.enabled = c->enabled; return e; }
    if (const auto* c = std::get_if<AddAutomationPoint>(&command)) { e.kind = Kind::addPoint; e.lane = c->lane; e.point = {c->tick, c->value, c->curve}; return e; }
    if (const auto* c = std::get_if<MoveAutomationPoint>(&command)) { e.kind = Kind::movePoint; e.lane = c->lane; e.from = c->from; e.point = {c->tick, c->value, c->curve}; return e; }
    if (const auto* c = std::get_if<RemoveAutomationPoint>(&command)) { e.kind = Kind::removePoint; e.lane = c->lane; e.from = c->tick; return e; }
    return std::nullopt;
}
inline std::optional<song_edit::Edit> songEdit(const CommandVariant& command) {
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

inline std::optional<clip_notes::Edit> clipNotesEdit(const CommandVariant& command) {
    clip_notes::Edit e;
    if (const auto* c = std::get_if<SetClipNotes>(&command)) { e.kind = clip_notes::Kind::cell; e.track = c->track; e.scene = c->scene; e.notes = c->notes; return e; }
    if (const auto* c = std::get_if<SetPlacementClipNotes>(&command)) { e.kind = clip_notes::Kind::placement; e.placement = c->placement; e.notes = c->notes; return e; }
    return std::nullopt;
}
inline std::optional<rack_pattern::Edit> rackPatternEdit(const CommandVariant& command) {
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

inline std::optional<track_structure::Edit> trackStructureEdit(const CommandVariant& command) {
    using Kind = track_structure::Kind;
    if (std::holds_alternative<CreateTrack>(command)) return track_structure::Edit{Kind::create};
    if (const auto* c = std::get_if<DeleteTrack>(&command)) return track_structure::Edit{Kind::remove,c->track};
    if (const auto* c = std::get_if<MoveTrack>(&command)) return track_structure::Edit{Kind::move,c->track,c->to};
    if (const auto* c = std::get_if<RenameTrack>(&command)) return track_structure::Edit{Kind::rename,c->track,-1,c->name};
    if (const auto* c = std::get_if<ColorTrack>(&command)) return track_structure::Edit{Kind::colour,c->track,-1,{},c->colour};
    return std::nullopt;
}
inline std::optional<scene_edit::Edit> sceneEdit(const CommandVariant& command) {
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
juce::String refusal(const ProjectDocument& d, const CommandVariant& command, const clipboard_clip::Clipboard* clipboard = nullptr);

// One line saying what `command` does to `d` (call before applying it).
juce::String describe(const ProjectDocument& d, const CommandVariant& command);

// Applies `command` to a document on its own, exactly as the controller's
// operation changes the document (the engine is not involved). Returns the
// refusal, or an empty string when it was applied.
juce::String applyTo(ProjectDocument& d, const CommandVariant& command, const clipboard_clip::Clipboard* clipboard = nullptr);

// The command's arguments as an object, e.g. {"track": 2, "name": "Bass"}.
juce::var arguments(const CommandVariant& command);

// Builds a command from its stable name and arguments (as arguments() gives
// them). Unknown names, missing or mistyped arguments and unknown argument
// names are refused with a reason in `error`. Ranges are checked when the
// command is applied, against the document it is applied to.
std::optional<Command> parse(const juce::String& commandName, const juce::var& args, juce::String& error);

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
    Preview preview(const std::vector<Command>& commands, const clipboard_clip::Clipboard* supplied = nullptr) const;
    Preview preview(const Command& command) const;

    // One command, one undo step. Repeated wheel edits can use a timed key;
    // a drag uses its own unique key with continuous=true until release.
    Result execute(const Command& command, const juce::String& coalesceKey = {}, bool continuous = false);

    // Every command, in order, as one undo step named `undoLabel`. If any command
    // would be refused, nothing changes: not the document, the engine or the history.
    Result batch(const std::vector<Command>& commands, const juce::String& undoLabel,
                 const juce::String& coalesceKey = {}, bool continuous = false);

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

    bool run(const CommandVariant& command, const clipboard_clip::Clipboard& clipboard);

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
    out.notes = static_cast<int>(pattern->notes.size());
    out.result = CommandEngine(controller).batch({CreateClip{track, out.scene}, SetClipNotes{track, out.scene, pattern}}, drums ? "Drums to MIDI" : "Audio to MIDI");
    return out;
}

// CONV-01: feed detected drum hits to the existing Rack groove importer at the project tempo.
inline Result drumsToRackGroove(ProjectController& controller, const SessionClip& source) {
    if (!controller.canEditMidiClips()) return {false, "Finish the current operation first."};
    if (!source.audio || source.audio->streamed() || !(source.audio->sampleRate > 0.0))
        return {false, "Drums to Channel Rack needs the clip's audio decoded in memory."};

    const double stepsPerSecond = controller.document().bpm / 60.0 * 4.0;
    const double sourceSteps = static_cast<double>(source.audio->frames) / source.audio->sampleRate * stepsPerSecond;
    if (sourceSteps > rack::maxSteps)
        return {false, "The audio is longer than a Channel Rack pattern at the project tempo."};

    const auto hits = audio_to_midi::detectDrums(*source.audio);
    if (hits.empty()) return {false, "No drum hits were found in that audio."};
    auto groove = std::make_shared<midi_import::ImportedClip>();
    groove->lengthTicks = std::max(1, PianoRollPattern::toTicks(sourceSteps));
    groove->notes.reserve(hits.size());
    for (const auto& hit : hits) {
        groove->notes.push_back({midi_import::gmDrumChannel, hit.pitch,
            PianoRollPattern::toTicks(hit.start * stepsPerSecond),
            std::max(1, PianoRollPattern::toTicks(hit.length * stepsPerSecond)), hit.velocity});
    }

    const auto name = juce::File::createFileWithoutCheckingPath(source.audioFilePath).getFileNameWithoutExtension();
    return CommandEngine(controller).batch({ImportRackGroove{groove, name.isEmpty() ? juce::String("Audio groove") : name}},
                                          "Drums to Channel Rack");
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
    out.notes = static_cast<int>(pattern->notes.size());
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
