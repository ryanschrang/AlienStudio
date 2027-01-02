#pragma once

#include "Articulations.h"
#include "PianoRollSequence.h"
#include "ClipLaunch.h"
#include "SceneFollow.h"
#include "SceneTrigger.h"
#include "PianoRollScale.h"
#include "MidiRecording.h"
#include "TrackMixer.h"
#include "SynthEngine.h"
#include "Tuning.h"
#include "DrumSampler.h"
#include "Arrangement.h"
#include "SessionCapacity.h"
#include "TrackRegistry.h"
#include "TrackFolders.h"
#include "PluginState.h"
#include "RackProject.h"
#include "ExportSettings.h"
#include "FileNaming.h"
#include "SyncSettings.h"
#include "MasteringSettings.h"
#include "ScoringSettings.h"
#include "SessionPlayer.h"
#include "AutomationLinks.h"
#include "ControllerMapping.h"
#include "MidiFxJson.h"
#include <juce_core/juce_core.h>
#include <map>
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace alien {

// Initial grid size, distinct from the engine capacities in SessionCapacity.h.
// Raising supported limits requires the measured T1-04 storage/scheduler gates.
// Version 1-3 projects always contained exactly this grid.
inline constexpr int sessionProjectTrackCount = 4;
inline constexpr int sessionProjectSceneCount = 4;
inline constexpr int sessionProjectFormatVersion = 171;   // 171: a user device slot may be wired, not only a chain (EXT-01). 170: a track may be set to record notes or audio on the Song timeline (MIDI-02). 169: a Plug Studio device as one rack slot (REQ-21). 168: the Live Slices and Live Cycles warp modes (WARP-04). 167: a Chord MIDI device may play in key or a custom shape (REQ-33). 166: the Complex warp mode (WARP-04). 165: a track can follow the chord track, keeping the chords its part was written against (REQ-41). 164: Song chords keep an inversion, a voicing and a slash bass, and fourteen extended and altered qualities (REQ-43). 163: audio clips in Session playlists (PARITY-32). 162: up to 128 Session scenes and 4,096 notes a clip (LIVE-04). 161: a macro LFO may run at audio rate (REQ-29). 160: kept Session Player parts that follow the chords (PLAYER-01); 159: SMPTE scoring settings, the video reference and hit markers locked to time (PARITY-43); 158: mute, Channel Rack and bypass automation lanes (PARITY-33); 157: operator FM patches of the built-in synth (INST-04); 156: key pressure (polyphonic aftertouch) points in a clip's controller lanes (PARITY-41); 155: a Shaper and a formula remapper on a rack macro (PARITY-34); 154: the Patcher, a signal graph inside a rack (PARITY-37); 153: frequency-split parallel chains and their crossovers (PARITY-37); 152: a mid/side split of a rack into two chains (PARITY-37); 151: Beats and Texture live stretch modes (PARITY-16); 150: per-track delay (PARITY-26); 147: drive, bit crush and chorus in a saved user synth patch (PARITY-15); 146: two LFOs and a modulation matrix in a saved user synth patch (PARITY-15); 145: filter resonance and a filter envelope in a saved user synth patch (PARITY-15); 144: MIDI Time Code output on a track's MIDI output (PARITY-19); 143: file-naming patterns and the takes folder (REQ-24); 142: a loudness target for a normalized export (T2-03); 141: the mastering assistant's settings and reference track (T2-03); 140: the controller a MIDI clip's CC envelope drives (PARITY-18); 139: macros on Channel Rack plugin channels (REQ-29); 138: a note envelope on a rack macro (REQ-29); 137: track FX after the fader (REQ-27); 136: the preset a Channel Rack SoundFont plays (T2-02); 135: linked automation clips and stamps (T1-07); 134: Session playlists, alternative clip columns of a Session track (PARITY-32); 133: master, return and bus automation lanes (PARITY-33, in review); 132: the external sync source a project follows (P0 WS-2); 131: a groove every MIDI clip on a track plays (MIDI-05); 130: a user wavetable inside a saved user synth patch (wtFrames); 129: MIDI source clip modulation; 128: the Live Stretch warp mode on a Song audio clip (warpMode "stretch"); 127: Channel Rack user synth patch; 126: six more Song chord qualities (6ths, diminished 7, half-diminished 7, minor-major 7, 7sus4); 125: a saved user synth patch on a Session track; 124: MIDI clip velocity and CC1 envelopes; 123: track playlists (same model as format-110 versions, saved as playlists); 122: plugin names; 121: track and marker notes; 120: drum pad stretch; 119: live synth custom Patch from a user preset; 118: articulations; 117: MIDI takes on the Song; 116: a track's MIDI effect plugin; 115: track folders that link plugin parameters; 114: channel pressure and program change points in a clip's controller lanes; 113: a repeat length of its own on a clip envelope; 112: a scene tempo trigger with up to two decimals, from 20 to 999; 111: volume and pan envelopes on audio clips; 110: versions of a track's arrangement; 109: a project tempo with up to two decimals; 108: collapsible track folders; 107: a response curve and threshold on a macro envelope follower; 106: a live groove on a MIDI clip; 105: an envelope follower on a rack macro; 104: an LFO on a rack macro; 103: up to 32 FX per rack (8 before); 102: probabilistic A/B scene follow actions; 101: Session crossfader assignments and position; 100: third-party drum pad inserts; 99: drum pad insert FX; 98: pickup and advanced track MIDI mappings; 97: drum pad sends and outputs; 96: scene tempo and time-signature triggers; 95: mixer polarity and stereo width; 94: A/B follow actions with a chance, and Play again; 93: Session clip launch quantization, modes and legato; 91: 128 drum pads in eight banks; 90: drum pad gate mode; 89: VST3 instrument auxiliary tracks; 88: VCA faders scaling the faders of the tracks and buses assigned to them; 87: tracks can record internal audio (Resampling, a track or a bus); 86: group buses can output to other buses; 85: drum pad velocity layers and round robin; 84: host FX slot mix; 83: 16 drum pads, each with its own sound and choke group; 82: sample loop points; 81: parallel effect chains; 80: Channel Rack sample shape (start, reverse, fine tune, envelope, filter); 78: per-track MIDI FX chains; 77: Piano Roll controller points; 76: direct track hardware outputs; 75: plugin MIDI control options; 74: per-track MIDI input port and channel routing; 73: MIDI controls mapped from notes (pads); 72: MIDI controls mapped to Session clips; 71: timestamped MPE expression curves; 70: External Audio Effect; 69: MIDI controls mapped to plugin parameters; 68: MIDI controls mapped to rack macros; 67: MIDI controller mappings; 66: automation lane write modes; 65: bezier automation curves; 64: normalized Song export; 63: exponential automation curves; 62: per-track MIDI output targets; 61: Song export settings; 60: live synth drum and string settings; 59: Session track drum and string settings; 58: Channel Rack string settings; 57: Channel Rack drum settings; 56: MPE expression on piano-roll notes; 55: tuning keyboard mappings; 54: project tuning; 53: Channel Rack trigger conditions; 52: Channel Rack row rates; 51: Channel Rack row lengths; 50: Session clip follow actions; 49: looping Session audio clips; 48: macro variations; 47: scene follow actions; 46: Channel Rack resynthesis; 45: velocity ranges and transpose on instrument layers; 44: instrument layers on a track; 43: Channel Rack layer channels; 42: granular Channel Rack channels; 41: rack macro automation lanes; 40: rack macros; 39: Channel Rack key zones playing files of their own (multisamples); 38: Channel Rack key zones; 37: Channel Rack sample slices; 36: Song chord track; 35: named Song sections; 34: shared project musical scale; 33: shared drum sample slices; 32: Song rack lanes saved apart from track rows (T1-04 C2); 31: VST3 instruments on Channel Rack channels; 30: Song warp anchors; 29: persistent universal track registry and checked document bindings; 18: song tempo changes; 19: group buses; 20: song time signatures; 21: effect sidechains; 22: linked Session clips; 23: return slots; 24: Song placement clips; 25: flexible sidechain keys; 26: saved rack identities and Session/Song bindings; 27: fade shapes; 28: independent rack launch slots per Session row

// A group bus slot. Slots keep their index while other buses come and go, so a track's output
// (TrackSettings::output) and the bus's FX rack never need renumbering.
struct SessionBus {
    bool used{};
    juce::String name;
    BusSettings settings;
    bool operator==(const SessionBus&) const = default;
    bool valid() const { return settings.valid() && (used ? name.isNotEmpty() && name.length() <= 64 : name.isEmpty()); }
};
using SessionBuses = std::array<SessionBus, maxBuses>;

// A return track slot. Like a bus, a return keeps its slot (its letter) while others are added and
// removed, so each track's send to it (TrackSettings::send) and its FX rack never move. A slot not
// in use has no name, no FX and no sends.
inline juce::String defaultReturnName(int r) { return "Return " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + r)); }
struct SessionReturn {
    bool used{};
    juce::String name;
    ReturnSettings settings;
    bool operator==(const SessionReturn&) const = default;
    bool valid() const { return settings.valid() && (used ? name.isNotEmpty() && name.length() <= 64 : name.isEmpty()); }
};
using SessionReturns = std::array<SessionReturn, maxReturns>;
// Returns A-D at unity: a new project, and every project saved before version 23.
SessionReturns defaultSessionReturns();

struct SessionClipPitch {
    int semitones{}, cents{};
    bool active() const noexcept { return semitones != 0 || cents != 0; }
    bool valid() const noexcept { return timeline::validClipPitch(semitones, cents); }
    bool operator==(const SessionClipPitch&) const = default;
};

struct SessionProjectClip {
    SharedPianoRoll pattern;   // shared with the document; empty clips share nothing at all
    juce::String audioFilePath;
    bool audioLoop{};   // format 49: the audio plays over and over in Session
    SessionClipPitch audioPitch;
    SceneFollow follow{};   // format 50: what the clip launches on its track after playing
    ClipLaunch launch{};    // format 93: launch quantization, press behaviour and legato
    // Cells with the same nonzero link play one shared clip content: an edit of one is an edit of
    // all. 0: the cell's content is its own. Saved from format 22 (absent before: every cell its own).
    std::uint64_t link{};
    std::uint64_t rackClip{}; // reference to a composite rack source, never inline MIDI/audio
    juce::String name;   // placement clips only: the name the Song view shows
};

// PARITY-32 (format 134): one Session playlist. `column` is one clip per scene for a parked playlist (empty for the
// active one, whose clips are the grid's). A cell with a nonzero link holds a clip (equal links share content within this
// column); a cell with link 0 is empty. Parked clips are MIDI or audio (audio: format 163), never a rack reference.
struct SessionPlaylistData {
    int track{};   // the Session track's slot
    juce::String name;
    bool active{};
    std::vector<SessionProjectClip> column;
};

// On-disk representation of a session. clips is [scene][track].
struct SessionProjectData {
    TrackRegistry trackRegistry; // Empty only for a newly constructed legacy-style data fixture.
    TrackFolders trackFolders;   // PARITY-32 (format 108); absent: no folders
    std::vector<SessionPlaylistData> sessionPlaylists;   // PARITY-32 (format 134); absent: none
    std::vector<std::vector<SessionProjectClip>> clips;
    // MIDI clips that only Song regions play (Region::clip names them), by saved id. Absent before version 24.
    std::map<std::uint64_t, SessionProjectClip> placementClips;
    std::vector<TrackSettings> trackSettings;
    std::vector<juce::String> trackNames;  // Empty entry: use the default name.
    std::vector<int> trackColours;
    std::vector<std::vector<Articulation>> articulations;   // format 118
    std::vector<juce::String> trackNotes;   // format 121
    std::vector<juce::String> sceneNames;
    std::vector<SceneFollow> sceneFollows;   // format 47
    std::vector<SceneTrigger> sceneTriggers; // format 96
    std::vector<std::array<juce::String, drumPadCount>> drumPaths;
    std::vector<std::array<DrumSlice, drumPadCount>> drumSlices;
    std::vector<DrumPadBank> drumPads;   // format 83: each pad's level, pan, pitch, envelope, filter and choke group
    alien::timeline::Timeline timeline;   // Absent before version 8: the old bar-based arrangement, converted on load.
    std::vector<PluginRackState> plugins;
    PluginRackState masterPlugins;
    std::map<std::uint64_t, PluginRackState> channelRacks;   // REQ-29, format 139: by channel lane
    // Return track slots and their FX. Before version 23 always A-D; absent before version 15: unity,
    // centred, no FX (and every send off).
    SessionReturns returns = defaultSessionReturns();
    ReturnRacks returnPlugins{};
    // Group buses and their FX. Absent before version 19: none, so every track goes to the master.
    SessionBuses buses{};
    BusRacks busPlugins{};
    std::array<VcaSettings, maxVcas> vcas{};   // VCA faders (format 87); absent before: all at unity
    rack::Project channelRack = rack::Project::createDefault(); // Absent before version 7: the starting rack.
    // Imported scenes used one occurrence when several cells named the same rack source.
    // Retain that audible behavior on re-save; new projects launch one occurrence per row.
    bool legacyRackSceneLaunch{};
    int launchQuantizationSteps{16};
    ProjectMusicalScale musicalScale;
    ProjectTuning tuning;   // MIDI-09 (format 54); absent: the standard 12-tone equal tuning
    float masterGain{1.0f}; // Absent in older files: unity.
    float crossfadePosition{}; // Session mixer crossfader (-1 A .. +1 B); format 101, absent: centre
    RecordSettings recording; // Absent in older files: defaults.
    ExportFileSettings exportSettings; // P0-04 (format 61); absent: a 48 kHz 24-bit WAV without dither
    mastering::Settings mastering;     // T2-03 (format 137); absent: the assistant's defaults and no reference
    scoring::Settings scoring;         // PARITY-43 (format 159); absent: 25 fps, no video
    std::vector<session_player::Part> playerParts;   // PLAYER-01 (format 160); absent: no kept parts
    FileNaming fileNaming;             // REQ-24, format 143; absent: the usual names
    SyncSettings sync; // P0 WS-2 (format 134); absent: the internal transport
    automation_links::Links automationLinks; // T1-07 (format 135); absent: no linked clips or stamps
    std::vector<controller_map::Mapping> controllerMappings; // P0-03 (format 67); absent: no MIDI controls mapped
    int selectedTrack{};
    int selectedScene{};
    double bpm{120.0};
    int synthPreset{};
    bool synthUsesCustom{};        // format 119: live synth plays synthPatch instead of the factory preset
    Patch synthPatch{};            // editable fields from a user preset; waveform and the rest follow synthPreset
    DrumSettings synthDrum;        // the live synth's drum and string settings (format 60)
    StringSettings synthStrings;
    std::array<bool, 16> stepPattern{};
    std::array<int, 16> stepPitches = [] {
        std::array<int, 16> values{};
        values.fill(57);
        return values;
    }();
    std::array<int, 16> stepVelocities = [] {
        std::array<int, 16> values{};
        values.fill(102);
        return values;
    }();

    explicit SessionProjectData(int tracks = sessionProjectTrackCount, int scenes = sessionProjectSceneCount) {
        resize(tracks, scenes);
    }

    void resize(int tracks, int scenes);

    int trackCount() const noexcept { return static_cast<int>(trackSettings.size()); }
    int sceneCount() const noexcept { return static_cast<int>(clips.size()); }

    std::vector<TrackBinding> trackOwners() const;
    bool validTrackRegistry() const;
    bool valid() const noexcept;
};

// MIDI-08 part 2: a note's saved expression, three lists of NoteExpression::points whole numbers.
bool parseNoteExpression(const juce::var& value, NoteExpression& out);

// PARITY-09 (format 78): a track's MIDI FX chain as saved, a list of {kind, on, params}. midiFxFromVar refuses an
// unknown kind, the wrong number of params, a number out of range or too many devices, and leaves `out` alone then.
// (MidiFxJson.h: midiFxToVar and midiFxFromVar.)

// One clip as saved: its loop, audio path, link and notes.
juce::var projectClipToVar(const SessionProjectClip& clip);

// Format 29 adapters. These are document references checked against the current
// slot caches. Playback still consumes bounded slots; C will retire those caches.
inline juce::String trackIdText(TrackId id) { return juce::String(library::toHex(id.value)); }
juce::var trackRegistryToVar(const TrackRegistry& registry);
bool trackRegistryFromVar(const juce::var& value, TrackRegistry& registry);
juce::var trackFoldersToVar(const TrackFolders& folders);
bool trackFoldersFromVar(const juce::var& value, TrackFolders& folders);
bool sameTrackReferences(const juce::var& a, const juce::var& b);
juce::var trackReferencesToVar(const SessionProjectData& p);

juce::String serializeSessionProject(const SessionProjectData& source);

// Reads one saved clip (a Session cell's, or a placement clip's): its loop, audio path, link and notes.
bool parseProjectClip(const juce::DynamicObject* clipObject, SessionProjectClip& clip, juce::String& error);

// Reads the "timeline" object of a version 8 project. Region and marker ids are made up
// fresh (they only identify things while the program runs); saved group numbers become groups.
bool parseTimeline(const juce::var& value, timeline::Timeline& out, juce::String& error,
                   bool requireAudioEdits = true, bool requireAutomation = false, bool legacyRows = false, bool requireSections = false, bool requireChords = false);

// `rebuildTrackReferences` skips the check of the saved "trackReferences" (the project merge puts tracks in new places
// and then writes the references afresh); every other check still applies.
bool parseSessionProject(const juce::String& json, SessionProjectData& destination,
                         juce::String& error, bool rebuildTrackReferences = false);

} // namespace alien
