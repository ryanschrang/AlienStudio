#pragma once
#include "AudioToMidi.h"
#include "ChordDetectAudio.h"
#include "AudioFileWrite.h"
#include "PitchCorrectRender.h"
#include "DenoiseRender.h"
#include "SampleCleanRender.h"
#include "PitchNotes.h"
#include "MusicalContext.h"
#include "ClipTempo.h"
#include "TempoWarp.h"
#include "ProjectController.h"
#include "ProjectImport.h"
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
#include "AutomationLinkEdit.h"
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
struct SetLiveUserPatch { int base{}; Patch patch{}; }; // PARITY-15: a user patch for the live / step synth
struct SetLaunchQuantization { int steps{16}; };   // Session clips and scenes launch on the next beat (4) or bar (16)
// The 16-step sequencer's row for the live synth. `step` counts from 0.
struct SetStepOn { int step{}; bool on{}; };
struct SetStepPitch { int step{}; int pitch{60}; };          // MIDI note 0..127
struct SetStepVelocity { int step{}; int velocity{100}; };   // 1..127
// A track's built-in sound: a factory synth preset, or the drum kit (which leaves the preset as it is).
struct SetTrackSound { int track{-1}; int preset{}; bool drumKit{}; };
// T1-07: linked automation stamps. A stamp writes a clip from the project's pool onto a track or plugin lane and remembers it;
// editing the pooled clip rewrites every stamp made from it; unlinking forgets the stamps on a lane (its points stay).
struct StampLinkedAutomation { automation_edit::LaneRef lane; automation_clips::Clip clip; std::int64_t start{}, span{1}; int repeats{1}; float low{0.0f}, high{1.0f}; };
struct EditLinkedAutomationClip { automation_clips::Clip clip; };
struct UnlinkAutomationStamps { automation_edit::LaneRef lane; };
struct SetSyncSource { SyncSettings settings; };   // P0 WS-2: the external clock the project follows
// PARITY-32 (format 134): create, switch to, rename or delete one of a Session track's playlists (alternative clip
// columns). `playlist` is its place among the track's playlists (ignored by create); `name` is for create and rename.
struct EditSessionPlaylist { session_playlist::Kind kind{}; int track{-1}; int playlist{-1}; juce::String name; };
// MIDI-05: a groove every MIDI clip on the track plays, notes untouched. REQ-41: with `followChords` set the command
// instead makes the track follow the chord track (from the chords there now) or stop, and leaves the groove alone.
// It shares this alternative because the variant is at the most MSVC compiles (error C1202 at 249).
struct SetTrackGroove { int track{-1}; ClipGroove groove{}; std::optional<bool> followChords{}; };
struct SetTrackUserPatch { int track{-1}; int base{}; Patch patch{}; }; // PARITY-15: a saved user patch on a Session track's synth
// A Session track's drum settings (INST-06) and string settings (INST-05) for its synth preset, relative to the preset
// and in the ranges of SetRackChannelDrum and SetRackChannelStrings. The defaults leave the preset as it is.
struct SetTrackDrum { int track{-1}; double tune{0}, decay{1}, punch{1}, noise{1}, tone{0}; };
struct SetTrackStrings { int track{-1}; double position{1}, brightness{0}, ring{1}, stiffness{0}, pressure{0}, speed{0}; };
// A track's external MIDI output target and transport/controller options.
struct SetTrackMidiOutput { int track{-1}; juce::String device, deviceName; int channel{1}; };
struct SetTrackMidiOutputOptions { int track{-1}; bool clock{}, programChange{true}; double offsetMs{}; bool timecode{}; };
// The live synth's (SetLivePreset's) drum and string settings, in the same ranges.
struct SetLiveDrum { double tune{0}, decay{1}, punch{1}, noise{1}, tone{0}; };
struct SetLiveStrings { double position{1}, brightness{0}, ring{1}, stiffness{0}, pressure{0}, speed{0}; };
// A track's recording setup. `input` is the first device input, counted from 0; a stereo input also takes the next one.
struct SetTrackArmed { int track{-1}; bool armed{}; };
// A frozen Song track gets its original clips and live devices back (the Song track menu's Unfreeze).
struct UnfreezeTrack { int track{-1}; };
struct FlattenTrack { int track{-1}; };
// PARITY-09: replaces a track's MIDI FX chain (the devices, their order, on/off and numbers) as one undoable edit.
struct SetTrackMidiFx { int track{-1}; midifx::ChainSettings chain; };
struct SetTrackArticulations { int track{-1}; std::vector<Articulation> list; };   // REQ-10
struct SetTrackNotes { int track{-1}; juce::String text; };   // REQ-13
// PARITY-28: a sample channel's shape. `start` 0-0.95 of the sample skipped, fine tune in cents (+-100), an AHDSR volume envelope
// (stages in ms, sustain 0-1), and a one-pole filter (0 off, 1 low-pass, 2 high-pass) at `cutoff` Hz. The defaults change nothing.
struct SetRackChannelSampleShape { int channel{-1}; double start{0}; bool reverse{}; double fineCents{0}; bool envelope{}; double attackMs{0}, holdMs{0}, decayMs{200}, sustain{1}, releaseMs{30}; int filter{0}; double cutoff{20000}; bool loop{}, pingPong{}; double loopStart{0}, loopEnd{1}, crossfadeMs{0}; };
using FreezeTrack = freeze_edit::Install;
using SetPluginPreset = preset_edit::Prepared;
struct ImportProjectTracks { std::shared_ptr<const project_import::Request> request; };   // REQ-08
struct RecordAudioTakes { std::shared_ptr<const recorded_take::Prepared> prepared; };
using PlaceHarmonicMidi = song_placement::HarmonicMidi;
using SetConvolutionResponse = device_edit::ConvolutionResponseEdit;
struct RelinkAudio { std::shared_ptr<const ProjectController::PreparedRelink> prepared; };
struct SetTrackInput { int track{-1}; int input{}; bool stereo{}; int record{-1}; };   // record: TrackRecordMode, -1 leaves it
struct SetTrackMonitor { int track{-1}; int mode{}; };   // InputMonitor: 0 automatic (while armed), 1 always, 2 off
struct SetTrackMidiInput { int track{-1}; int source{-1}; int channel{}; }; // source -1 is any enabled port; channel 0 is any channel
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
struct SetMasteringSettings { mastering::Settings settings; };   // T2-03: saved with the project
struct SetScoringSettings { scoring::Settings settings; };   // PARITY-43: timecode and the video track
struct SetFileNaming { FileNaming naming; };   // REQ-24
// PARITY-32: the project's track folders, replaced whole (create, rename, collapse and dissolve are all this one command).
struct SetTrackFolders { TrackFolders folders; };
// A track's drum pads (see DrumPadEdit.h). A slice is in frames of the pad's source file, end exclusive, and {0, 0}
// is the whole sample. SliceDrumPad cuts the pad's sample at `bounds` (N + 1 ascending frames) and gives the slices
// to pads 0 to N - 1, clearing the rest. LoadDrumSample takes decoded audio, so it has no script form.
struct ClearDrumPad { int track{-1}; int pad{-1}; };
struct SetDrumPadSlice { int track{-1}; int pad{-1}; int start{}; int end{}; };
struct LoadDrumSample { int track{-1}; int pad{-1}; juce::String path; std::shared_ptr<SessionAudioClip> clip; };
struct SliceDrumPad { int track{-1}; int pad{-1}; std::vector<std::int64_t> bounds; };
// A Session clip's audio cut into eight equal parts, one to each drum pad of its track. The kit is replaced; the clip stays.
struct SliceClipToDrumPads { int track{-1}; int scene{-1}; };
// One drum pad's own sound (ROADMAP 6.2): level 0 to 2, balance -1 to 1, pitch +-24 semitones, reverse, an attack and a decay to the
// sustain level (0 to 1), a release for when a choke group cuts the pad, a low or high pass filter (0 off, 1 low, 2 high) and a choke group
// (0 none, 1 to 8): pads of one group cut each other off. Pads 3 and 4 start in group 1. layerOf (0 none, 1 to 16) makes the pad a
// velocity layer of that pad, played when its key is hit with a velocity from velMin to velMax (1 to 127); layers that match a hit take turns.
struct SetDrumPadSound { int track{-1}; int pad{-1}; double volume{1}, pan{0}, tune{0}; bool reverse{false}; double attackMs{0}, decayMs{200}, sustain{1}, releaseMs{0}; int filter{0}; double cutoff{20000}; int choke{0}; int layerOf{0}, velMin{1}, velMax{127}; bool gate{false};
                         int output{0}; std::array<double, DrumPadSettings::sendCount> send{};
                         std::optional<DrumPadInsertChain> inserts{}; bool keepLength{false}; double stretch{1}; };
// output (0 to 32): 0 plays the pad on its own track, 1 to 32 plays it on that track's input instead (never its own). send (8 numbers, 0 to 1)
// is how much of the pad goes to returns A to H, ahead of the track's fader.
inline SetDrumPadSound soundCommand(int track, int pad, const DrumPadSettings& s) {
    SetDrumPadSound c{track, pad, s.volume, s.pan, s.tune, s.reverse, s.attackMs, s.decayMs, s.sustain, s.releaseMs, s.filter, s.cutoff, s.choke, s.layerOf, s.velMin, s.velMax, s.gate};
    c.output = s.output; for (std::size_t k = 0; k < s.send.size(); ++k) c.send[k] = s.send[k];
    c.inserts = s.inserts;
    c.keepLength = s.keepLength; c.stretch = s.stretch;
    return c;
}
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
// A bus's output (ROADMAP 7.2): the master (-1) or another bus slot, so submixes nest. Refused when it would loop.
struct SetBusOutput { int bus{-1}; int output{-1}; };
struct SetVca { int vca{-1}; double gain{1.0}; bool muted{}; };   // a VCA fader's level (0..2, a multiplier on its members' faders) and mute
struct SetMemberVca { bool bus{}; int index{-1}; int vca{-1}; };  // which VCA fader a track (or, with bus, a group bus slot) follows; -1 none

// Routing. A track's bus is also its group: there is no separate membership to set.
struct SetTrackOutput { int track{-1}, bus{-1}; };   // The script key accepts Master, bus slots, and hardware destinations.
// What keys an effect's sidechain input. `rack` is a track, return slot or bus slot (0 for
// the master); `source` is a track, bus slot or return slot, or -1 for no key.
struct SetSidechain { RackStage stage{RackStage::track}; int rack{-1}, effect{-1}; KeySource from{KeySource::track}; int source{-1}; };
// The devices in a rack. A slot of -1 is a track's instrument; other slots are FX slots.
struct InsertDevice { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; PluginState device; };   // an instrument replaces the one there
struct RemoveDevice { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; };
struct MoveDevice { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}, to{-1}; };
struct SetDeviceBypass { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; bool bypassed{}; };
struct SetDeviceLabel { RackStage stage{RackStage::track}; int rack{-1}, slot{-1}; juce::String label; };   // REQ-16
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
// "other" (any other scene), "stop" (every clip) or "again" (the same scene), with an optional second action and split.
struct SetSceneFollowAction { int scene{-1}; FollowAction action{FollowAction::none}; int bars{4}; FollowAction actionB{FollowAction::none}; int chanceA{100}; };
// What a Session clip launches on its own track after playing `bars` bars (T2-05): the same actions as a scene's,
// among the track's clips ("stop" stops the track).
struct SetClipFollowAction { int track{-1}, scene{-1}; FollowAction action{FollowAction::none}; int bars{4}; FollowAction actionB{FollowAction::none}; int chanceA{100}; };
// 7.4: how a Session clip launches. quantization: -1 the project's setting, 0 the next sixteenth, 1/2/4/8 sixteenths, 16..128 bars.
struct SetClipLaunch { int track{-1}, scene{-1}; int quantization{ClipLaunch::projectDefault}; LaunchMode mode{LaunchMode::trigger}; bool legato{}; };
// 7.4 part 3: the tempo (0 keeps it) and time signature (numerator 0 keeps it) a scene starts at.
struct SetSceneTrigger { int scene{-1}; double tempo{}; int numerator{}; int denominator{4}; };
// PARITY-34 part 1: a rack macro's LFO (shape 0 sine, 1 triangle, 2 saw, 3 square, 4 random; division 0 to 7 from 1/16 to 8 bars).
// PARITY-34 part 2: a rack macro's envelope follower: it follows the level of Session track `track` (-1 keeps the one it has).
struct SetMacroFollower { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; bool on{}; int track{-1}; double attackMs{10}, releaseMs{200}, depth{0.5}, gain{1}, curve{0}, threshold{0}; };
struct SetMacroEnvelope { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; bool on{}; int track{-1}; double attackMs{10}, decayMs{200}, sustain{0.5}, releaseMs{300}, depth{0.5}; };
// PARITY-34 (format 155): a rack macro's Shaper (a drawn row of 2 to 16 steps from -1 to 1, as comma-separated text, repeating once per division) and its formula remapper (an expression of x, t, s that bends the macro's value).
struct SetMacroShaper { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; bool on{}; juce::String steps; int division{2}; double depth{0.5}, smooth{0}, phase{0}; };
struct SetMacroFormula { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; bool on{}; juce::String text{"x"}; };
struct SetMacroLfo { RackStage stage{RackStage::track}; int rack{-1}, macro{-1}; bool on{}; int shape{}; bool sync{true}; double rate{1}; int division{2}; double depth{0.5}, phase{}; bool fast{}; };
struct DeleteScene { int scene{-1}; };

// The project tempo, and the Song's tempo and time signature changes. Tempo edits unfreeze frozen tracks.
struct SetTempo { double bpm{}; };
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
// PARITY-28: one new pattern for each channel that plays in `pattern`, holding only that channel.
struct SplitRackPatternByChannel { int pattern{-1}; };
// Parallel effect chains (ROADMAP 6.3). SetParallelRack turns a rack's parallel chains on (chains 2 to 4) or off (0) and sets the chain selector;
// SetParallelChain sets one chain's level (0 to 4), pan (-1 to 1) and mute; SetEffectChain moves an FX slot to a chain.
struct SetParallelRack { RackStage stage{RackStage::track}; int rack{-1}; int chains{0}; bool selectorOn{false}; double selector{0}; bool midSide{false}; bool freqSplit{false}; };
struct SetParallelChain { RackStage stage{RackStage::track}; int rack{-1}; int chain{0}; double gain{1}; double pan{0}; bool mute{false}; double crossover{0}; };
struct SetEffectChain { RackStage stage{RackStage::track}; int rack{-1}; int slot{0}; int chain{0}; };
// REQ-27: how many of a track's last FX run after its fader.
// SetPatcher (PARITY-37) edits a rack's Patcher graph: op 0 off, 1 on (wired in series), 2 connect `from` to `to` at level `gain` (0 to 4), 3 disconnect. -1 is the rack's input, -2 its output, 0 and up an FX slot.
struct SetPatcher { RackStage stage{RackStage::track}; int rack{-1}; int op{0}; int from{-1}; int to{-2}; double gain{1}; };
struct SetPostFaderInserts { RackStage stage{RackStage::track}; int rack{-1}; int count{0}; };
struct ClearRackPattern { int pattern{-1}; };
struct RenameRackPattern { int pattern{-1}; juce::String name; };
struct DeleteRackPattern { int pattern{-1}; };
// What a rack channel plays. A plugin's identity is carried, so Preview and execute agree. Copied steps exist only as data, so PasteRackSteps has no script form.
struct SetRackChannelSound { int channel{-1}; juce::String sound; };
struct SilenceRackChannel { int channel{-1}; };
struct SetRackChannelSynth { int channel{-1}, preset{-1}; std::optional<Patch> patch; };
struct SetRackChannelPlugin { int channel{-1}; juce::String description, name; std::uint64_t instance{rack_channel::freshInstance()}; };
struct PasteRackSteps { int pattern{-1}, channel{-1}; std::shared_ptr<const rack::Project::StepRow> row; };
// Edits that carry their content as data, so like PasteRackSteps none has a script form.
struct SetRackChannelNotes { int pattern{-1}, channel{-1}; std::shared_ptr<const PianoRollPattern> notes; };
struct ImportRackGroove { std::shared_ptr<const midi_import::ImportedClip> groove; juce::String name; };
struct LoadRackSample { int channel{-1}; juce::String path, name; std::shared_ptr<const SessionAudioClip> clip; bool share{}; };
// A multisample (T2-01): several decoded files on one channel's keys, laid out by rack_channel::multisampleLayout
// (each file on the note its name says, the keys between split halfway; or one key each from C4 when a name says
// none). `clips` are the decoded `paths`, in the same order.
struct LoadRackMultisample { int channel{-1}; std::vector<juce::String> paths; juce::String name; std::vector<std::shared_ptr<const SessionAudioClip>> clips; bool share{}; };   // `share`: the clips are already held (Session or Song audio)
// Song markers and the loop range. A marker is named by its id, which lasts while the project is open
// (a project gives its markers new ids when it opens). AddSongMarker carries its new marker's id, so Preview and execute agree.
struct AddSongMarker { std::int64_t tick{}; juce::String name; int colour{}; std::uint32_t marker{timeline::newId()}; };
struct MoveSongMarker { std::uint32_t marker{}; std::int64_t tick{}; };
struct RenameSongMarker { std::uint32_t marker{}; juce::String name; };
struct ColourSongMarker { std::uint32_t marker{}; int colour{}; };
struct SetSongMarkerNote { std::uint32_t marker{}; juce::String note; };   // REQ-13
struct SetSongMarkerLock { std::uint32_t marker{}; bool locked{true}; };   // PARITY-43: a hit point held at its time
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
struct CopySongSection { std::uint32_t section{}; std::int64_t start{}; };   // a copy of the section and its clips and chords at `start` (T2-04)
struct SwapSongSections { std::uint32_t first{}, second{}; };   // two sections trade places with their clips (T2-04)
struct AddSongChord { std::int64_t start{}, end{}; int root{}; ChordType quality{}; std::uint32_t chord{timeline::newId()}; ChordShape shape{}; };
struct EditSongChord { std::uint32_t chord{}; std::int64_t start{}, end{}; int root{}; ChordType quality{}; ChordShape shape{}; };
struct RemoveSongChord { std::uint32_t chord{}; };
// Clips placed in the Song, named by their region ids (which last while the project is open). A move or slip is a
// distance in ticks; trims, fade handles and crossfades act on one clip (a crossfade on a touching left and right pair).
// GroupSongClips carries its new group's id, so Preview and execute agree.
struct MoveSongClips { timeline::Ids clips; std::int64_t ticks{}; int lanes{}; bool followAutomation{}; };
struct TrimSongClipStart { std::uint32_t clip{}; std::int64_t tick{}; bool followAutomation{}; };
struct TrimSongClipEnd { std::uint32_t clip{}; std::int64_t tick{}; bool followAutomation{}; };
// Moves an audio clip's right edge and time-stretches its audio to fit (PARITY-16).
struct StretchSongClip { std::uint32_t clip{}; std::int64_t tick{}; };
// Track playlists / versions (PARITY-32): alternative arrangements of one track, one of them playing.
enum class TrackVersionAction { add, play, rename, remove };
struct EditTrackVersion { int track{}; TrackVersionAction action{}; int version{}; std::string name; };
// Comp ticks `start`..`end` from an inactive playlist (1-based) into the active arrangement; the playlist is kept.
struct CompTrackPlaylist { int track{}; int playlist{}; std::int64_t start{}, end{}; };
// Replaces an audio clip's volume or pan envelope (PARITY-18); no points removes it.
struct SetSongClipEnvelope { std::uint32_t clip{}; timeline::ClipEnvelopeTarget target{}; std::vector<timeline::EnvelopePoint> points; std::optional<std::int64_t> loop{}; std::optional<int> controller{}; };
struct SlipSongClips { timeline::Ids clips; std::int64_t ticks{}; };
struct DeleteSongClips { timeline::Ids clips; bool followAutomation{}; };
struct SetSongClipsMuted { timeline::Ids clips; bool muted{}; };
struct SetSongClipGain { timeline::Ids clips; double gain{1.0}; };
struct SetSongClipPitch { timeline::Ids clips; int semitones{}, cents{}; };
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
struct DuplicateSongClips { timeline::Ids clips; bool followAutomation{}; };
struct CopySongClips { timeline::Ids clips; std::int64_t ticks{}; int lanes{}; bool followAutomation{}; };
// Recorded takes, by id. CompSongTake plays the take from `start` to `end` (ticks) on its track over what is
// there, as new Song clips; the take is kept. ForgetSongTake removes it from the take list; the comp and its
// audio stay.
struct CompSongTake { std::uint32_t take{}; std::int64_t start{}, end{}; };
struct ForgetSongTake { std::uint32_t take{}; };
// Warp markers pin an audio clip's source seconds to ticks of its content (counted like Region::offset).
// SetSongClipWarp sets the whole list: none turns warp off, two or more turn it on. The first and last markers
// bound the warped audio, so Add puts one between them and Move and Remove leave those two alone.
struct SetSongClipWarp {
    std::uint32_t clip{};
    std::vector<timeline::WarpMarker> markers;
    std::optional<timeline::WarpMode> mode{};
};
struct AddSongWarpMarker { std::uint32_t clip{}; std::int64_t tick{}; };
struct MoveSongWarpMarker { std::uint32_t clip{}; int marker{}; std::int64_t tick{}; };
struct RemoveSongWarpMarker { std::uint32_t clip{}; int marker{}; };
// Automation lanes: a track's volume, pan or send lane, or a plugin parameter's lane (see automation_edit::LaneRef).
// A point is named by its tick; one at a tick that already has a point replaces it. Adding a lane's first point
// makes the lane, and removing its last point leaves the lane empty. A value is the parameter's own (linear gain
// 0 to 2 for volume, -1 to 1 for pan, 0 to 1 for a send or a plugin parameter); curve 0 is linear, 1 is hold.
struct SetAutomationRead { automation_edit::LaneRef lane; bool enabled{true}; };
// A bezier point (P0 WS-5) also carries its two handles; every other point leaves them at the defaults.
struct AddAutomationPoint { automation_edit::LaneRef lane; std::int64_t tick{}; float value{}; automation::Curve curve{};
                            float handle1{automation::defaultHandle1}, handle2{automation::defaultHandle2}; };
struct MoveAutomationPoint { automation_edit::LaneRef lane; std::int64_t from{}, tick{}; float value{}; automation::Curve curve{};
                             float handle1{automation::defaultHandle1}, handle2{automation::defaultHandle2}; };
struct RemoveAutomationPoint { automation_edit::LaneRef lane; std::int64_t tick{}; };
// P0 WS-3: binds MIDI channel `channel` (0 to 15) CC `controller` to a target, replacing whatever that control did and
// whatever control the target had. `track` is a track index for volume, pan, mute, solo and send; `slot` is the scene
// for a scene target and the return slot for a send. Neither is used by stopAll, play or stop (-1).
struct MapController { controller_map::Kind target{controller_map::Kind::scene}; int track{-1}, slot{-1}; int channel{}, controller{};
                       std::uint64_t instance{}; std::string parameterId;   // a plugin parameter target (part 3)
                       controller_map::Source source{controller_map::Source::cc}; controller_map::ControlOptions options; };
struct ClearControllerMapping { int channel{}, controller{}; controller_map::Source source{controller_map::Source::cc}; };
// Sets how a lane takes a recorded move (P0 WS-5): read, write, latch or touch. Arming a lane makes it if needed.
struct SetAutomationMode { automation_edit::LaneRef lane; automation::WriteMode mode{automation::WriteMode::read}; };
// Recorded automation (P0 WS-5): the lane's points from tick `from` to tick `to`, both included, become `points`. The
// automation writer issues it when a write, latch or touch pass ends; like PasteSongClips it has no script form.
struct WriteAutomationLane { automation_edit::LaneRef lane; std::int64_t from{}, to{}; std::shared_ptr<const std::vector<automation::Point>> points; };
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
// Chooses which preset (0 is the first in the file) a Channel Rack SoundFont plays (T2-02).
struct SetRackChannelSoundFontPreset { int channel{-1}; int preset{}; };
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


using CommandVariant = std::variant<CreateTrack, DeleteTrack, MoveTrack, RenameTrack, ColorTrack, SetTrackVolume, SetTrackPan, SetTrackMute, SetTrackSolo, CreateClip, DuplicateClip, MakeClipUnique, CreateScene, DuplicateScene, MoveScene, RenameScene, DeleteScene, DeleteClip, PasteClip, PasteLinkedClip, MoveClip, CreateRackPattern, AssignRackClip, RemoveClipAudio, SetMasterVolume, ImportClipAudio, SetTrackSend, SetTrackSendMode, CreateReturn, RenameReturn, DeleteReturn, SetReturnVolume, SetReturnPan, SetReturnMute, CreateBus, RenameBus, DeleteBus, SetBusVolume, SetBusPan, SetBusMute, SetBusSolo, SetTrackOutput, SetSidechain, InsertDevice, RemoveDevice, MoveDevice, SetDeviceBypass, SetTempo, SetTempoChange, MoveTempoChange, RemoveTempoChange, ClearTempoChanges, SetMeterChange, RemoveMeterChange, ClearMeterChanges, AddRackChannel, AddRackSynthChannel, RemoveRackChannel, MoveRackChannel, DuplicateRackChannel, RenameRackChannel, SetRackChannelVolume, SetRackChannelPan, SetRackChannelMute, SetRackChannelSolo, SetRackChannelOutput, SetRackChannelChoke, SetRackStep, SetRackStepValue, FillRackSteps, RotateRackSteps, ReverseRackSteps, RepeatRackSteps, ClearRackSteps, SetRackPatternLength, SetRackSwing, CloneRackPattern, ClearRackPattern, RenameRackPattern, DeleteRackPattern, SetRackChannelSound, SilenceRackChannel, SetRackChannelSynth, SetRackChannelPlugin, PasteRackSteps, SetRackChannelNotes, ImportRackGroove, LoadRackSample, AddSongMarker, MoveSongMarker, RenameSongMarker, ColourSongMarker, RemoveSongMarker, SetSongLoop, MoveSongClips, TrimSongClipStart, TrimSongClipEnd, SlipSongClips, DeleteSongClips, SetSongClipsMuted, SetSongClipGain, SetSongClipFades, SetSongClipFadeIn, SetSongClipFadeOut, SetSongClipFadeShape, RemoveSongClipFades, CrossfadeSongClips, GroupSongClips, UngroupSongClips, LoopSongClips, ReverseSongClips, SplitSongClips, DuplicateSongClips, CopySongClips, AddSongSection, EditSongSection, RemoveSongSection, AddSongChord, EditSongChord, RemoveSongChord, SetSongLength, CompSongTake, ForgetSongTake, SetSongClipWarp, AddSongWarpMarker, MoveSongWarpMarker, RemoveSongWarpMarker, SetAutomationRead, AddAutomationPoint, MoveAutomationPoint, RemoveAutomationPoint, PlaceSongClip, PasteSongClips, SetClipNotes, SetPlacementClipNotes, SliceRackChannel, SetLivePreset, SetLaunchQuantization, SetRackChannelKeySlices, SetStepOn, SetStepPitch, SetStepVelocity, SetTrackSound, ImportSongAudio, SetTrackArmed, SetTrackInput, SetTrackMonitor, NewSongClip, MakeSongClipUnique, SetProjectScale, SetRecordSettings, ClearDrumPad, SetDrumPadSlice, LoadDrumSample, SliceDrumPad, SliceClipToDrumPads, MoveSongSection, UnfreezeTrack, RelinkAudio, SetConvolutionResponse, PlaceHarmonicMidi, FreezeTrack, LoadRackMultisample, SetRackMacro, RenameRackMacro, MapRackMacro, UnmapRackMacro, SetRackChannelKeyZone, RemoveRackChannelKeyZone, CopySongSection, SetPluginPreset, SwapSongSections, RecordAudioTakes, SetRackChannelGranular, SetRackChannelLayers, AddInstrumentLayer, RemoveInstrumentLayer, SetInstrumentLayer, AddLayerEffect, RemoveLayerEffect, SetRackChannelResynthesis, SetSceneFollowAction, StoreMacroVariation, RemoveMacroVariation, SetClipAudioLoop, SetClipFollowAction, SetRackRowLength, SetRackRowRate, SetProjectTuning, RenameMacroVariation, SetRackChannelDrum, SetRackChannelStrings, SetTrackDrum, SetTrackStrings, SetLiveDrum, SetLiveStrings, SetExportSettings, SetTrackMidiOutput, SetTrackMidiOutputOptions, SetAutomationMode, MapController, ClearControllerMapping, WriteAutomationLane, SetTrackMidiInput, SetSongClipPitch, FlattenTrack, SetTrackMidiFx, SetRackChannelSampleShape, SplitRackPatternByChannel, SetParallelRack, SetParallelChain, SetEffectChain, SetDrumPadSound, SetBusOutput, SetVca, SetMemberVca, SetClipLaunch, SetSceneTrigger, SetMacroLfo, SetMacroFollower, SetTrackFolders, StretchSongClip, EditTrackVersion, SetSongClipEnvelope, ImportProjectTracks, SetTrackArticulations, SetLiveUserPatch, SetTrackNotes, SetSongMarkerNote, SetDeviceLabel, CompTrackPlaylist, SetTrackUserPatch, SetTrackGroove, SetSyncSource, EditSessionPlaylist, StampLinkedAutomation, EditLinkedAutomationClip, UnlinkAutomationStamps, SetRackChannelSoundFontPreset, SetPostFaderInserts, SetMacroEnvelope, SetMasteringSettings, SetFileNaming, SetPatcher, SetMacroShaper, SetMacroFormula, SetSongMarkerLock, SetScoringSettings>;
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
inline constexpr std::array<const char*, 197> labels{"Add track", "Delete track", "Move track", "Rename track", "Colour track", "Set track volume", "Set track pan", "Set track mute", "Set track solo", "Create MIDI clip", "Duplicate clip", "Make clip independent", "Add scene", "Duplicate scene", "Move scene", "Rename scene", "Delete scene", "Clear clip", "Paste clip", "Paste linked clip", "Move clip", "New pattern", "Assign rack clip", "Remove audio", "Set master volume", "Import audio", "Set send level", "Set send mode", "Add return", "Rename return", "Remove return", "Set return volume", "Set return pan", "Set return mute", "Add bus", "Rename bus", "Delete bus", "Set bus volume", "Set bus pan", "Set bus mute", "Set bus solo", "Set track output", "Set sidechain", "Insert device", "Remove device", "Move device", "Set device bypass", "Change tempo", "Tempo change", "Move tempo change", "Remove tempo change", "Remove tempo changes", "Time signature change", "Remove time signature change", "Remove time signature changes", "Add channel", "Add synth channel", "Delete channel", "Move channel", "Duplicate channel", "Rename channel", "Change channel volume", "Change channel pan", "Mute channel", "Solo channel", "Route channel", "Change choke group", "Edit step", "Edit step", "Edit channel steps", "Edit channel steps", "Edit channel steps", "Edit channel steps", "Clear channel", "Change pattern length", "Change swing", "Clone pattern", "Clear pattern", "Rename pattern", "Delete pattern", "Change channel sound", "Silence channel", "Change channel instrument", "Change channel instrument", "Paste steps", "Edit channel notes", "Import drum groove", "Load channel sample", "Add marker", "Move marker", "Rename marker", "Colour marker", "Delete marker", "Set loop", "Move clips", "Trim clip start", "Resize clip", "Slip clips", "Delete clips", "Mute clips", "Set clip gain", "Fade clips", "Fade in", "Fade out", "Fade shape", "Remove fades", "Crossfade clips", "Group clips", "Ungroup clips", "Loop clip source", "Reverse clips", "Split", "Duplicate", "Copy clips", "Add Song section", "Edit Song section", "Delete Song section", "Add Song chord", "Edit Song chord", "Delete Song chord", "Change song length", "Comp recording take", "Forget recording take", "Set warp markers", "Add warp marker", "Move warp marker", "Remove warp marker", "Set automation read", "Add automation point", "Move automation point", "Remove automation point", "Place Song clip", "Paste", "Edit notes", "Edit notes", "Slice channel", "Change live sound", "Change launch timing", "Slices on keys", "Toggle step", "Change step pitch", "Change step velocity", "Change track sound", "Import sample to Song", "Arm track", "Change track input", "Change input monitoring", "New clip", "Make placement unique", "Set project key and scale", "Change recording settings", "Clear drum pad", "Edit drum slice", "Load drum sample", "Slice sample to pads", "Slice sample to 8 pads", "Move section, clips and chords", "Unfreeze track", "Relink audio", "Change convolution response", "Create harmonic MIDI clip", "Freeze track", "Load multisample", "Move macro", "Rename macro", "Map macro", "Unmap macro", "Edit key zone", "Remove key zone", "Copy section, clips and chords", "Load plugin preset", "Swap sections", "Record take", "Change granular", "Change layer", "Add instrument layer", "Remove instrument layer", "Change instrument layer", "Add layer FX", "Remove layer FX", "Change resynthesis", "Set scene follow action", "Store macro variation", "Remove macro variation", "Loop clip audio", "Set clip follow action", "Set row length", "Set row rate", "Set tuning", "Rename macro variation", "Set drum settings", "Set string settings", "Set track drum settings", "Set track string settings", "Set live drum settings", "Set live string settings", "Change export settings"};
inline constexpr std::size_t stableCommandCount = names.size() + 51;
inline constexpr std::array<const char*, 51> appendedNames{"SetTrackMidiOutput", "SetTrackMidiOutputOptions", "SetAutomationMode", "MapController", "ClearControllerMapping", "WriteAutomationLane", "SetTrackMidiInput", "SetSongClipPitch", "FlattenTrack", "SetTrackMidiFx", "SetRackChannelSampleShape", "SplitRackPatternByChannel", "SetParallelRack", "SetParallelChain", "SetEffectChain", "SetDrumPadSound", "SetBusOutput", "SetVca", "SetMemberVca", "SetClipLaunch", "SetSceneTrigger", "SetMacroLfo", "SetMacroFollower", "SetTrackFolders", "StretchSongClip", "EditTrackVersion", "SetSongClipEnvelope", "ImportProjectTracks", "SetTrackArticulations", "SetLiveUserPatch", "SetTrackNotes", "SetSongMarkerNote", "SetDeviceLabel", "CompTrackPlaylist", "SetTrackUserPatch", "SetTrackGroove", "SetSyncSource", "EditSessionPlaylist", "StampLinkedAutomation", "EditLinkedAutomationClip", "UnlinkAutomationStamps", "SetRackChannelSoundFontPreset", "SetPostFaderInserts", "SetMacroEnvelope", "SetMasteringSettings", "SetFileNaming", "SetPatcher", "SetMacroShaper", "SetMacroFormula", "SetSongMarkerLock", "SetScoringSettings"};
inline constexpr std::array<const char*, 51> appendedLabels{"Set track MIDI output", "Set track MIDI output options", "Set automation mode", "Map MIDI control", "Unmap MIDI control", "Record automation", "Set track MIDI input", "Change audio clip pitch", "Flatten frozen track", "Edit track MIDI effects", "Change sample shape", "Split pattern by channel", "Set parallel chains", "Set chain mix", "Move effect to chain", "Change pad sound", "Route bus", "Set VCA fader", "Assign to VCA fader", "Set clip launch", "Set scene tempo and meter", "Set macro LFO", "Set macro follower", "Change track folders", "Stretch clip", "Change track playlists", "Edit clip envelope", "Import tracks", "Edit track articulations", "Change live sound", "Edit track notes", "Edit marker note", "Rename plugin", "Comp track playlist", "Change track sound", "Set track groove", "Set sync source", "Edit Session playlist", "Stamp linked automation clip", "Edit linked automation clip", "Unlink automation stamps", "Choose SoundFont preset", "Set post-fader inserts", "Set macro envelope", "Set mastering settings", "Set how files are named", "Edit the Patcher", "Set macro Shaper", "Set macro formula", "Lock marker to timecode", "Change scoring settings"};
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
    return stage == RackStage::channel ? "channel" : stage == RackStage::master ? "master" : stage == RackStage::bus ? "bus" : stage == RackStage::returnTrack ? "return" : "track";
}
inline std::optional<RackStage> stageNamed(const juce::String& name) {
    for (const auto stage : {RackStage::track, RackStage::bus, RackStage::returnTrack, RackStage::master, RackStage::channel}) if (name == stageName(stage)) return stage;
    return {};
}
inline std::optional<KeySource> keySourceNamed(const juce::String& name) {
    for (const auto from : {KeySource::track, KeySource::trackPostFader, KeySource::bus, KeySource::returnTrack}) if (name == keySourceName(from)) return from;
    return {};
}
inline juce::String rackTitle(const ProjectDocument& d, RackStage stage, int rack) {
    if (stage == RackStage::master) return "the master";
    if (stage == RackStage::channel) return "rack channel " + juce::String(rack + 1);
    if (stage == RackStage::track) return trackTitle(d, rack);
    return stage == RackStage::bus ? "bus \"" + d.buses[static_cast<std::size_t>(rack)].name + "\""
                                   : "return \"" + d.returns[static_cast<std::size_t>(rack)].name + "\"";
}
inline juce::String rackTitle(const ProjectDocument& d, const SetSidechain& c) { return rackTitle(d, c.stage, c.rack); }
inline juce::String deviceTitle(const ProjectDocument& d, RackStage stage, int rack, int slot) {
    const auto* found = sidechain_edit::rackOf(d, stage, rack);
    if (slot == device_edit::midiEffectSlot)
        return (found->midiEffect.empty() ? juce::String("The MIDI effect") : pluginDisplayName(found->midiEffect.front()) + " (MIDI effect)") + " on " + rackTitle(d, stage, rack);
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
// INST-08: a SetPluginPreset that names a factory preset. It shares that alternative because the variant is full.
inline bool loadsFactoryPreset(const Command& command) {
    const auto* edit = std::get_if<SetPluginPreset>(&command);
    return edit != nullptr && edit->factory.has_value();
}
// What the undo menu shows for the command on its own.
juce::String label(const Command& command);

std::optional<midi_clip::Edit> midiEdit(const Command& command);

std::optional<rack_command::Edit> rackEdit(const Command& command);

std::optional<session_clip::Duplicate> duplicateEdit(const Command& command);

std::optional<session_clip::Move> moveEdit(const Command& command);

std::optional<clipboard_clip::Edit> clipboardEdit(const Command& command);

std::optional<return_edit::Edit> returnEdit(const Command& command);

std::optional<bus_edit::Edit> busEdit(const Command& command);

std::optional<device_edit::Edit> deviceEdit(const Command& command);

std::optional<macro_edit::Edit> macroEdit(const Command& command);
std::optional<sidechain_edit::Edit> sidechainEdit(const Command& command);

std::optional<tempo_edit::Edit> tempoEdit(const Command& command);

// The drum pad commands as the reducer's edit.
std::optional<drum_pad::Edit> drumPadEdit(const Command& command);
std::optional<rack_channel::Edit> rackChannelEdit(const Command& command);

std::optional<song_clip::Edit> songClipEdit(const Command& command);

std::optional<automation_edit::Edit> automationEdit(const Command& command);
std::optional<automation_link::Edit> linkedAutomationEdit(const Command& command);   // T1-07
std::optional<song_edit::Edit> songEdit(const Command& command);

std::optional<clip_notes::Edit> clipNotesEdit(const Command& command);
std::optional<rack_pattern::Edit> rackPatternEdit(const Command& command);

std::optional<track_structure::Edit> trackStructureEdit(const Command& command);
std::optional<session_playlist::Edit> sessionPlaylistEdit(const Command& command);
std::optional<scene_edit::Edit> sceneEdit(const Command& command);

// Why `command` cannot be applied to `d`, or an empty string when it can.
juce::String refusal(const ProjectDocument& d, const Command& command, const clipboard_clip::Clipboard* clipboard = nullptr);

// One line saying what `command` does to `d` (call before applying it).
juce::String describe(const ProjectDocument& d, const Command& command);

// Applies `command` to a document on its own, exactly as the controller's
// operation changes the document (the engine is not involved). Returns the
// refusal, or an empty string when it was applied.
juce::String applyTo(ProjectDocument& d, const Command& command, const clipboard_clip::Clipboard* clipboard = nullptr);

// The command's arguments as an object, e.g. {"track": 2, "name": "Bass"}.
juce::var arguments(const Command& command);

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
std::optional<Command> pluginPanelCommand(const ProjectDocument& d, RackStage stage, int rack, int op, int slot);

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
        if (!controller.canEditMidiClips() && changesPlugins(command)) return refused("Stop recording before changing plugins.");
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
        const bool plugins = std::any_of(commands.begin(), commands.end(), [](const Command& c) { return changesPlugins(c) || sidechainEdit(c).has_value(); });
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
    static bool changesPlugins(const Command& c) { return deviceEdit(c).has_value() || loadsFactoryPreset(c); }

    bool run(const Command& command, const clipboard_clip::Clipboard& clipboard);

    ProjectController& controller;
};

// The transport's tempo control. Wheel steps within a moment are one Undo step; a drag calls
// this once, at release. Either way the engine ends on the project's tempo, even if refused.
Result setProjectTempo(ProjectController& controller, double bpm);

// A deferred scale request belongs to the project the editor was showing. Refuse a stale
// scope before executing anything; the named command owns validation, notification and history.
bool setProjectScale(ProjectController& controller, int root, ScaleType type, std::uint32_t expectedScope);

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
void routeAudioRecordingEdits(ProjectController& controller);

// Finished MIDI takes use the piano-roll note reducer with their own Undo label.
void routeMidiRecordingEdits(ProjectController& controller);

// T2-05: a recorded audio loop goes into its Session cell, looping, as one Undo step (ProjectController::pollAudioLoop).
void routeAudioLoopRecording(ProjectController& controller);

// Sends the controller's drum pad edits (the Drums page's load, clear, slice range and slice-to-pads actions, which
// decode and detect off the message thread before they edit) through the command engine. Returns why not, or nothing.
void routeDrumPadEdits(ProjectController& controller);

// Gives a rack channel a finished decode and tells the person what happened. The same file loaded
// again changes nothing in the project, so it makes no Undo step, but the new decode still plays.
// Record to Song (T2-05): the takes of a Session performance as Song clips of their Session cells, after what the
// Song already holds (from the next whole bar), as one Undo step.
std::int64_t performanceStart(const ProjectDocument& d);
std::vector<Command> performanceCommands(const ProjectDocument& d, const std::vector<performance::Take>& takes);
Result recordPerformanceToSong(ProjectController& controller, const std::vector<performance::Take>& takes);

Result quickSampleToRack(ProjectController& controller, const SessionClip& source, bool granular = false);
// T2-01: the clip's decoded audio shared with a new sampler channel, plus `count` (2 to 16) equal slices of it as the channels
// after it (the whole sample stays on the first), all in one Undo step. Audio that is not decoded, or too short to cut, changes nothing and says why.
Result quickSliceToRack(ProjectController& controller, const SessionClip& source, int count);
// T2-01: 2 to 16 decoded audio clips as one multisample on a new sampler channel's keys, sharing their audio (each clip's file name
// gives its note, as for files). Clips that are not decoded, share a file, or a rack without room change nothing and say why.
Result quickMultisampleToRack(ProjectController& controller, const std::vector<SessionClip>& sources);
// T2-01: Quick sample of the clip (one Undo step), then its attacks are found on a worker and the sample is cut into a channel per
// attack (a second Undo step; up to 16, or the rack's room). With no useful attacks the sampler stays whole and the status says so.
Result quickSliceAtAttacks(ProjectController& controller, const SessionClip& source);

// PARITY-28: "Split by channel and place on Song". The commands that split rack pattern `pattern` into one pattern for each
// channel that plays and put each, together, on its own rack lane from the next whole bar after what the Song already holds.
// The Song has rack::timeline::rackLanes lanes, so a pattern with more playing channels than that is not placed: `error` says
// why, and the plain split is still open to the user. Run as one batch it is one Undo step.
struct SplitPlacement { std::vector<Command> commands; juce::String error; };
SplitPlacement splitPatternToSong(const ProjectDocument& d, int pattern);

// Quick resynthesis (T2-01): a new sampler channel sharing the clip's decoded audio, its pitch and harmonics measured
// here and resynthesis turned on, as one Undo step. The pitch is looked for 30% into the audio, then in the middle,
// then near the start; audio with no clear pitch changes nothing. Message thread: the measurement reads at most a
// minute of audio, but only a few thousand frames around each position are analysed.
inline constexpr std::array<double, 3> quickResynthesisPositions{0.3, 0.5, 0.1};
Result quickResynthesisToRack(ProjectController& controller, const SessionClip& source);

// Audio to MIDI, melody (CONV-01): the melody of a Session audio clip as a MIDI clip in the next empty cell below it on
// its track (the first empty one above when none is below), at the project tempo, as one Undo step. Message thread:
// at most a minute of audio is read.
struct AudioToMidiResult { Result result; int scene{-1}; int notes{}; bool truncated{}; };
AudioToMidiResult audioToMidi(ProjectController& controller, int track, int scene, bool drums = false);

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
AudioToMidiResult chordsToMidi(ProjectController& controller, int track, int scene);

// Pitch-correct to the project scale (PITCH-01, first step): a Session audio clip pulled to the nearest notes of the
// project scale, offline (PitchCorrectRender.h), saved as a WAV in `folder` and placed in the next empty cell of its
// track (the original stays as it was), as one Undo step. Message thread: at most a minute of decoded audio.
// The next empty Session cell after `scene` on `track` (wrapping to the ones above), or -1.
int nextEmptyCell(const ProjectDocument& d, int track, int scene);

// Audio made from a clip: saved as "<name><suffix>.wav" in `folder` (never over an existing file) and placed in the
// empty cell (track, scene) as one Undo step named `label`. Returns why not in `error`; `file` is the WAV written.
struct RenderedClipResult { Result result; juce::File file; };
RenderedClipResult saveAndPlaceClip(ProjectController& controller, int track, int scene, const juce::File& folder, const juce::String& sourcePath,
                                    const juce::String& suffix, std::shared_ptr<SessionAudioClip> clip, const juce::String& label);

struct PitchCorrectClipResult { Result result; int scene{-1}; juce::File file; };
// Note-level pitch editing (PITCH-01 part 2): the notes found in a Session audio clip (PitchNotes.h) moved by the
// given semitones, their vibrato scaled and their formants kept or moved on their own, rendered offline into a new clip in the next empty cell (the original stays), as one Undo step.
PitchCorrectClipResult editNotePitch(ProjectController& controller, int track, int scene, const juce::File& folder, const std::vector<pitch_notes::Edit>& edits);
// Note timing editing (PARITY-39): the same notes moved earlier or later by up to a second, or made half to twice as long,
// instead of changing pitch. A note cannot land on another note it was not asked to edit. Same placement and Undo as editNotePitch.
PitchCorrectClipResult editNoteTiming(ProjectController& controller, int track, int scene, const juce::File& folder, const std::vector<pitch_notes::TimingEdit>& edits);
// The audio clip editor (PARITY-39): what ClipEditorView rendered from the clip at (track, scene), saved in `folder`
// and placed in the next empty cell (the original stays), as one Undo step.
PitchCorrectClipResult saveEditedClip(ProjectController& controller, int track, int scene, const juce::File& folder, std::shared_ptr<SessionAudioClip> edited);
PitchCorrectClipResult pitchCorrectClip(ProjectController& controller, int track, int scene, const juce::File& folder, float speedMs = 0.0f);
// Denoise (REQ-20 slice 2): the clip rendered offline with the noise heard between `noiseFromSec` and `noiseToSec` taken out
// (DenoiseRender.h), by `amount` 0 to 1, saved in `folder` and placed in the next empty cell (the original stays), as one Undo step.
PitchCorrectClipResult denoiseClip(ProjectController& controller, int track, int scene, const juce::File& folder, double noiseFromSec, double noiseToSec, double amount);
// Clean sample (REQ-20 slice 1): a Session audio clip rendered offline through a fixed chain of stock processors chosen by
// `preset` (SampleCleanRender.h), saved as a WAV in `folder` and placed in the next empty cell of its track (the original
// stays), as one Undo step. At most two minutes of decoded audio; no model, no network.
PitchCorrectClipResult cleanSampleClip(ProjectController& controller, int track, int scene, const juce::File& folder, sample_clean::Preset preset);

// Match to the project tempo (TEMPO-02): a Session audio clip's tempo is detected (ClipTempo.h), and the clip is
// time-stretched with its pitch kept (TempoWarp.h) to the project tempo, saved as a WAV in `folder` and placed in the
// next empty cell of its track as one Undo step; the original stays. Of the detected tempo's half, itself and double,
// the one nearest the project tempo is taken (a steady beat fits all three). A loop fitted to whole bars comes out
// exactly that many bars long at the project tempo. Message thread: at most a minute of decoded audio.
struct TempoMatchResult { Result result; int scene{-1}; juce::File file; double heard{}; int bars{}; };
TempoMatchResult matchClipToTempo(ProjectController& controller, int track, int scene, const juce::File& folder);

// Tempo from a clip (TEMPO-02): the project tempo set to a Session audio clip's detected tempo (ClipTempo.h), rounded
// to a whole BPM, as one Undo step. A steady beat fits half and double its tempo about as well, so the detector takes
// the one nearest 125 BPM; the status says so. Message thread: at most the first minute is read.
struct ClipTempoResult { Result result; std::optional<clip_tempo::Estimate> tempo; int bpm{}; };
ClipTempoResult tempoFromClip(ProjectController& controller, int track, int scene);

Result loadDecodedRackSample(ProjectController& controller, const juce::File& file, int channel, std::shared_ptr<SessionAudioClip> clip);

// Decodes an audio file off the message thread, then runs LoadRackSample on the result.
void loadRackSample(ProjectController& controller, const juce::File& file, int channel);

// Gives a rack channel the decoded files of a multisample and tells the person what happened.
Result loadDecodedRackMultisample(ProjectController& controller, const std::vector<juce::File>& files, int channel,
                                  std::vector<std::shared_ptr<const SessionAudioClip>> clips);

// Decodes a multisample's files off the message thread, then runs LoadRackMultisample on them.
void loadRackMultisample(ProjectController& controller, std::vector<juce::File> files, int channel);

void relinkMissingAudio(ProjectController& controller, const juce::File& folder);

// The entry points for audio bound for a Session cell. Each ends in ImportClipAudio,
// so there is one set of checks, one reducer and one Undo step.

// Installs a finished decode and tells the person what happened.
Result importPreparedAudio(ProjectController& controller, session_audio_import::Prepared prepared);

namespace detail {
inline void decodeThenImport(ProjectController& controller, session_audio_import::Plan plan) {
    controller.decodeAudioImport(std::move(plan), [&controller](const session_audio_import::Prepared& prepared) { importPreparedAudio(controller, prepared); });
}
} // namespace detail

// A file for a Session cell, replacing any audio it holds (the Import audio button).
void importAudioFile(ProjectController& controller, const juce::File& file, int track, int scene);

// A file dropped from the sample browser or Explorer: only an empty cell takes it.
void importSampleToCell(ProjectController& controller, const juce::File& file, int track, int scene);

// A file from the sample browser or Explorer placed on the Song at a tick: decoded off the message thread, then one
// ImportSongAudio. `keepClips` refuses a sample that would cover Song clips (a drop); without it they give way.
// `imported` runs after the clip is in the Song.
void importSampleToSong(ProjectController& controller, const juce::File& file, int track, std::int64_t tick, bool keepClips = false,
                        std::function<void()> imported = {});
// Several samples, one after another: the controller decodes one file at a time and ignores a request made meanwhile.
// Each goes on its track at `tick`, keeping the clips there; a file that cannot be loaded stops the rest.
void importSamplesToSong(ProjectController& controller, std::vector<std::pair<juce::File, int>> samples, std::int64_t tick,
                         std::size_t next = 0);

// Audio that was decoded elsewhere: a finished take or a tempo render.
Result installDecodedAudio(ProjectController& controller, const juce::File& file, int track, int scene, std::shared_ptr<SessionAudioClip> clip);

} // namespace alien::command
