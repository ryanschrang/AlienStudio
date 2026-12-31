#pragma once
#include "SceneFollow.h"
#include "SceneTrigger.h"
#include "ClipLibrary.h"
#include "PianoRollSequence.h"
#include "RackLibrary.h"
#include "SessionAudioClip.h"
#include "SessionPlaylists.h"
#include "SessionProject.h"
#include "TrackMixer.h"
#include "UserSynthPatch.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <set>
#include <vector>

// The in-memory song: everything the user edits, independent of the GUI and of
// the audio engine. It is a value type whose clip contents are shared,
// immutable objects, so copying a whole document is cheap (pointer copies).
// Message thread only.
namespace alien {

// Process-unique identity for tracks and scenes, so restoring an undo state
// can tell a reorder (engine slots must be reset) from a content change.
namespace object_ids {
inline std::uint32_t& counter() { static std::uint32_t next = 0; return next; }
inline thread_local std::uint32_t* previewCounter = nullptr;
// Message-thread command previews allocate only in this local identity stream.
// Nested previews leave their caller's stream unchanged too.
class PreviewScope {
public:
    PreviewScope() : previous(previewCounter), local(previous ? *previous : counter()) { previewCounter = &local; }
    ~PreviewScope() { previewCounter = previous; }
    PreviewScope(const PreviewScope&) = delete;
    PreviewScope& operator=(const PreviewScope&) = delete;
private:
    std::uint32_t* previous; std::uint32_t local;
    timeline::id_stream::Scope songIds;   // Song regions, groups and markers too
};
}
inline std::uint32_t newObjectId() {
    return object_ids::previewCounter ? ++*object_ids::previewCounter : ++object_ids::counter();
}

inline const std::shared_ptr<const PianoRollPattern>& emptyPattern() {
    static const auto empty = std::make_shared<const PianoRollPattern>();
    return empty;
}

// What one Session cell plays: a read-only view of its clip in the document's library
// (ProjectDocument::clip). To change a cell, change a copy and give it to setClip.
struct SessionPitchRender {
    std::shared_ptr<const SessionAudioClip> source, playback;
    SessionClipPitch settings;
};

struct SessionClip {
    std::shared_ptr<const PianoRollPattern> pattern = emptyPattern();
    // Decoded audio is immutable and retained by the ProjectController for the
    // lifetime of the engine, so the engine may hold raw pointers to it.
    std::shared_ptr<const SessionAudioClip> audio;
    juce::String audioFileName, audioFilePath;
    SessionClipPitch audioPitch;
    std::shared_ptr<const SessionPitchRender> audioPitchRender;
    const std::shared_ptr<const SessionAudioClip>& playbackAudio() const noexcept {
        return audioPitchRender && audioPitchRender->source == audio && audioPitchRender->settings == audioPitch
            ? audioPitchRender->playback : audio;
    }
    bool audioLoop{};   // T2-05: an audio clip plays over and over in Session, not once (format 49)
    std::uint64_t rackClip{};
    juce::String rackName;

    SessionClip() = default;
    SessionClip(const SessionClip&) = default;
    SessionClip(SessionClip&&) = default;
    // Only a named copy can be assigned: `doc.clip(t, s) = ...` would change a temporary and nothing else.
    SessionClip& operator=(const SessionClip&) & = default;
    SessionClip& operator=(SessionClip&&) & = default;

    const PianoRollPattern& notes() const noexcept { return *pattern; }
    bool hasAudio() const noexcept { return audio != nullptr; }
    // The project names an audio file that could not be loaded (moved, deleted, or
    // unreadable). The reference is kept so saving does not lose it and the file
    // can be relinked; the clip is silent until then.
    bool audioOffline() const noexcept { return audio == nullptr && audioFilePath.isNotEmpty(); }
    // An audio clip, loaded or offline, as opposed to a MIDI clip.
    bool isAudioClip() const noexcept { return audio != nullptr || audioFilePath.isNotEmpty(); }
    bool isEmpty() const noexcept { return rackClip == 0 && audio == nullptr && audioFilePath.isEmpty() && pattern->empty(); }
};

// An audio file a clip plays: the decoded audio (null when the file is offline) and where it is.
struct SessionMedia {
    std::shared_ptr<const SessionAudioClip> audio;
    juce::String fileName, filePath;
    SessionClipPitch pitch;
    std::shared_ptr<const SessionPitchRender> pitchRender;
    bool operator==(const SessionMedia&) const = default;
};

struct SessionTrack {
    juce::String name;
    TrackSettings settings;
    int colour{}; // Index into the track colour palette.
    PluginRackState plugins;
    DrumPadList<juce::String> drumPaths;   // 128 pads in eight banks of 16; only the part used is stored (format 91)
    DrumPadList<DrumSlice> drumSlices;
    DrumPadList<std::shared_ptr<const SessionAudioClip>> drumAssets;
    std::vector<Articulation> articulations;   // REQ-10
    juce::String notes;   // REQ-13
    DrumPadList<DrumPadSettings> drumPads;   // each pad's own sound and choke group (format 83)
    std::uint32_t id = newObjectId();
};

// A return track slot (see SessionReturn): whether it exists, its name, strip and FX rack.
struct ReturnTrack {
    bool used{};
    juce::String name;
    ReturnSettings settings;
    PluginRackState plugins;
    bool operator==(const ReturnTrack&) const = default;
};
// Returns A-D, as in a new project.
inline std::array<ReturnTrack, maxReturns> defaultReturnTracks() {
    std::array<ReturnTrack, maxReturns> returns{};
    for (int r = 0; r < defaultReturns; ++r) returns[static_cast<std::size_t>(r)] = {true, defaultReturnName(r), {}, {}};
    return returns;
}

// A group bus slot (see SessionBus): whether it exists, its name, strip and FX rack.
struct GroupBus {
    bool used{};
    juce::String name;
    BusSettings settings;
    PluginRackState plugins;
    bool operator==(const GroupBus&) const = default;
};


struct SessionScene {
    juce::String name;
    std::uint32_t id = newObjectId();
    SceneFollow follow;   // T2-05: what plays after this scene (format 47)
    SceneTrigger trigger; // 7.4: the tempo and time signature this scene starts at (format 95)
};

struct StepSequence {
    std::array<bool, 16> on{};
    std::array<int, 16> pitch{};
    std::array<int, 16> velocity{};
    StepSequence() { pitch.fill(57); velocity.fill(102); }
};

struct ProjectDocument {
    std::uint32_t identityScope = newObjectId(); // runtime fence for project-scoped IDs in deferred UI work
    TrackRegistry trackRegistry;
    std::vector<SessionTrack> tracks;
    std::vector<SessionScene> scenes;
    // The Session grid, [scene][track]: each cell names the clip it launches, or none. The clip's
    // musical content lives once, in `library` (T1-03; see docs/SHARED_CLIP_MODEL.md), and the
    // audio it plays in `media`. Change cells only with setClip and clearClip.
    std::vector<std::vector<library::ClipId>> cells;
    library::Library library;
    std::map<std::uint64_t, SessionMedia> media;   // by MediaId
    std::uint64_t nextMedia{1};
    ProjectMusicalScale musicalScale;
    ProjectTuning tuning;   // MIDI-09
    ExportFileSettings exportSettings;   // P0-04: what Export song offers first
    mastering::Settings mastering;       // T2-03: the assistant's settings and the reference track
    scoring::Settings scoring;   // PARITY-43 (format 159)
    std::vector<session_player::Part> playerParts;   // PLAYER-01 (format 160)
    FileNaming fileNaming;               // REQ-24: names and folders of the files the project makes
    SyncSettings sync;                   // P0 WS-2: the external clock the project follows
    automation_links::Links automationLinks;   // T1-07: pooled automation clips and where they were stamped
    TrackFolders trackFolders;           // PARITY-32: collapsible track folders (Session tracks, by stable id)
    std::vector<SessionPlaylist> sessionPlaylists;   // PARITY-32 (format 134): alternative Session columns, see SessionPlaylists.h
    std::vector<controller_map::Mapping> controllerMappings;   // P0-03 (WS-3): MIDI controls bound to targets
    double bpm{120.0};
    bool legacyRackSceneLaunch{};
    int launchQuantizationSteps{16};
    float masterGain{1.0f}; // whole-mix level, 0..maxMasterGain
    float crossfadePosition{}; // Session mixer crossfader (-1 A .. +1 B); format 101
    RecordSettings recording; // metronome, count-in and recording options
    int livePreset{};
    bool liveUsesCustom{};       // format 119: live keyboard / step synth plays liveCustomPatch
    Patch liveCustomPatch{};     // when liveUsesCustom; factory fields outside the editor come from livePreset
    DrumSettings liveDrum;       // how the live synth plays a drum preset (format 60)
    StringSettings liveStrings;  // and a string preset
    int selectedTrack{};
    int selectedScene{};
    StepSequence steps;
    alien::timeline::Timeline timeline;   // the Arrangement view: where clips and rack patterns sit on the song
    PluginRackState masterPlugins;
    // REQ-29: each plugin channel's macros, by the channel's lane. Only `instrument` (which names the channel's plugin)
    // and the macros are used. ensureChannelRacks keeps one for every plugin channel.
    std::map<std::uint64_t, PluginRackState> channelRacks;
    std::array<ReturnTrack, maxReturns> returns = defaultReturnTracks();   // return tracks, by slot
    std::array<GroupBus, maxBuses> buses{};          // group buses, by slot
    std::array<VcaSettings, maxVcas> vcas{};         // VCA faders (format 87)

    // The Channel Rack: its channels, and its pattern bank as the library holds it. Each pattern slot names a clip
    // (channelRack.clips) whose lanes are the channels' rows (T1-03 increment C). The patterns here are that
    // content as the rack views and the engine read it; change them only with setRack. Decoded samples are held
    // by the ProjectController.
    rack::Project channelRack = rack::Project::createDefault();

    static ProjectDocument createDefault(int trackCount = sessionProjectTrackCount,
                                         int sceneCount = sessionProjectSceneCount) {
        ProjectDocument d;
        for (int t = 0; t < trackCount; ++t) d.tracks.push_back({defaultTrackName(t), {}, t});
        for (int s = 0; s < sceneCount; ++s) d.scenes.push_back({defaultSceneName(s)});
        d.cells.assign(static_cast<std::size_t>(sceneCount),
                       std::vector<library::ClipId>(static_cast<std::size_t>(trackCount)));
        for (const int step : {0, 4, 8, 12}) d.steps.on[static_cast<std::size_t>(step)] = true;
        d.setRack(rack::Project::createDefault());
        return d;
    }

    static juce::String defaultTrackName(int index) { return "Track " + juce::String(index + 1); }
    static juce::String defaultSceneName(int index) { return "Scene " + juce::String(index + 1); }

    // Adapt each existing owner to the shared registry. Rack lane tokens survive
    // row edits; Session runtime tokens survive reorder and undo. Neither is saved
    // as a TrackId. Returns/buses retire their identity when their slot is removed.
    std::vector<TrackBinding> trackOwners() const {
        std::vector<TrackBinding> owners;
        for (const auto& track : tracks) owners.push_back({TrackRole::session, track.id});
        for (int c = 0; c < channelRack.channelCount; ++c) owners.push_back({TrackRole::rack, channelRack.lanes[static_cast<std::size_t>(c)]});
        owners.push_back({TrackRole::master, 1});
        for (std::size_t r = 0; r < returns.size(); ++r) if (returns[r].used) owners.push_back({TrackRole::returnTrack, r + 1});
        for (std::size_t b = 0; b < buses.size(); ++b) if (buses[b].used) owners.push_back({TrackRole::bus, b + 1});
        return owners;
    }
    bool synchronizeTrackRegistry() { return trackRegistry.synchronize(trackOwners()); }
    TrackId trackId(TrackRole role, int slot = 0) const noexcept {
        if (slot < 0) return {};
        std::uint64_t key = static_cast<std::uint64_t>(slot) + 1;
        if (role == TrackRole::session) { if (slot >= trackCount()) return {}; key = tracks[static_cast<std::size_t>(slot)].id; }
        if (role == TrackRole::rack) { if (!channelRack.validChannel(slot)) return {}; key = channelRack.lanes[static_cast<std::size_t>(slot)]; }
        return trackRegistry.idFor({role, key});
    }
    // Views and mixer adapters can address the same owner without retaining an index.
    int trackSlot(TrackId id, TrackRole role) const noexcept {
        const auto binding = trackRegistry.resolve(id);
        if (!binding || binding->role != role) return -1;
        if (role == TrackRole::session) {
            for (int t = 0; t < trackCount(); ++t) if (tracks[static_cast<std::size_t>(t)].id == binding->key) return t;
            return -1;
        }
        if (role == TrackRole::rack) {
            for (int c = 0; c < channelRack.channelCount; ++c) if (channelRack.lanes[static_cast<std::size_t>(c)] == binding->key) return c;
            return -1;
        }
        return static_cast<int>(binding->key - 1);
    }

    int trackCount() const noexcept { return static_cast<int>(tracks.size()); }
    int sceneCount() const noexcept { return static_cast<int>(scenes.size()); }
    bool isValidCell(int track, int scene) const noexcept {
        return track >= 0 && track < trackCount() && scene >= 0 && scene < sceneCount();
    }
    library::ClipId cellClip(int track, int scene) const {
        return cells[static_cast<std::size_t>(scene)][static_cast<std::size_t>(track)];
    }
    // What a cell plays, resolved from the library: an empty clip for an empty cell.
    SessionClip clip(int track, int scene) const { return contentOf(cellClip(track, scene)); }
    int rackPatternForClip(std::uint64_t id) const noexcept {
        if (id != 0) for (int p = 0; p < channelRack.patternCount; ++p)
            if (channelRack.clips[static_cast<std::size_t>(p)] == id) return p;
        return -1;
    }
    bool bindRackClip(int track, int scene, std::uint64_t id) {
        if (!isValidCell(track, scene) || rackPatternForClip(id) < 0) return false;
        for (const auto* list : {&timeline.regions, &timeline.frozenOriginals, &timeline.takes, &timeline.parked})
            for (const auto& r : *list)
                if (r.playsCell() && r.row == track && r.source == scene) return false;
        if (cellClip(track, scene).value == id) return false;
        cells[static_cast<std::size_t>(scene)][static_cast<std::size_t>(track)] = library::ClipId{id};
        prune();
        return true;
    }
    // What a library clip plays (an empty clip for an unknown id).
    SessionClip contentOf(library::ClipId id) const {
        SessionClip view;
        if (const int p = rackPatternForClip(id.value); p >= 0) {
            view.rackClip = id.value; view.rackName = juce::String::fromUTF8(channelRack.patternNames[static_cast<std::size_t>(p)].c_str());
            return view;
        }
        const auto content = library.content(id);
        if (content == nullptr) return view;
        for (const auto& lane : content->lanes) {
            if (const auto* notes = std::get_if<library::NoteLane>(&lane.content)) view.pattern = notes->notes;
            else if (const auto* audio = std::get_if<library::AudioLane>(&lane.content)) {
                const auto found = media.find(audio->media.value);
                if (found != media.end()) {
                    const auto& asset = found->second;
                    view.audio = asset.audio;
                    view.audioFileName = asset.fileName;
                    view.audioFilePath = asset.filePath;
                    view.audioPitch = asset.pitch;
                    view.audioPitchRender = asset.pitchRender;
                }
                view.audioLoop = audio->loop;
            }
        }
        return view;
    }
    SessionClip selectedClip() const { return clip(selectedTrack, selectedScene); }
    // T2-05: a Session clip's follow action (none for an empty cell). It belongs to the cell's clip, so it moves and
    // duplicates with it and survives edits of its notes or audio.
    SceneFollow clipFollow(int track, int scene) const {
        if (!isValidCell(track, scene)) return {};
        const auto* c = library.clip(cellClip(track, scene));
        return c != nullptr ? c->info.follow : SceneFollow{};
    }
    bool setClipFollow(int track, int scene, const SceneFollow& follow) {
        if (!isValidCell(track, scene) || !follow.valid()) return false;
        const auto id = cellClip(track, scene);
        const auto* c = library.clip(id);
        if (c == nullptr) return false;
        auto info = c->info; info.follow = follow;
        library.setClipInfo(id, std::move(info));
        return true;
    }
    // 7.4: how a Session clip launches (default for an empty cell). Like its follow action it belongs to the clip.
    ClipLaunch clipLaunch(int track, int scene) const {
        if (!isValidCell(track, scene)) return {};
        const auto* c = library.clip(cellClip(track, scene));
        return c != nullptr ? c->info.launch : ClipLaunch{};
    }
    bool setClipLaunch(int track, int scene, const ClipLaunch& launch) {
        if (!isValidCell(track, scene) || !launch.valid()) return false;
        const auto id = cellClip(track, scene);
        const auto* c = library.clip(id);
        if (c == nullptr) return false;
        auto info = c->info; info.launch = launch;
        library.setClipInfo(id, std::move(info));
        return true;
    }
    // What a Song region on a track plays: its placement clip, or its cell (empty if that is gone).
    SessionClip placementContent(const alien::timeline::Region& r) const {
        if (r.ownsClip()) return contentOf(library::ClipId{r.clip});
        return isValidCell(r.row, r.source) ? clip(r.row, r.source) : SessionClip{};
    }
    // Every placement clip the song uses (its regions and frozen originals), each once, ascending.
    std::vector<std::uint64_t> placementClips() const {
        std::vector<std::uint64_t> ids;
        for (const auto* list : {&timeline.regions, &timeline.frozenOriginals, &timeline.takes, &timeline.parked})
            for (const auto& r : *list) if (r.ownsClip()) ids.push_back(r.clip);
        std::sort(ids.begin(), ids.end());
        ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        return ids;
    }
    // A new placement clip holding `notes` (MIDI only; placement clips have no audio).
    library::ClipId addPlacementClip(std::shared_ptr<const PianoRollPattern> notes, juce::String name = {}) {
        return addPlacementClipTo(library, std::move(notes), std::move(name));
    }
    // The same, into a library of its own (a Song Paste builds the library it leaves before it is applied).
    static library::ClipId addPlacementClipTo(library::Library& library, std::shared_ptr<const PianoRollPattern> notes, juce::String name = {}) {
        auto data = std::make_shared<library::PatternData>();
        if (notes == nullptr) notes = emptyPattern();
        data->lengthTicks = library::PatternData::loopTicks(*notes);
        data->lanes.push_back({library::LaneId{1}, library::NoteLane{std::move(notes)}});
        return library.addClip(std::shared_ptr<const library::PatternData>(std::move(data)), {name.toStdString(), 0});
    }
    // New notes for a placement clip, as a new revision: every region that names it hears them.
    bool setPlacementNotes(library::ClipId id, std::shared_ptr<const PianoRollPattern> notes) {
        const auto* existing = library.clip(id);
        const auto* pattern = existing != nullptr ? library.pattern(existing->pattern) : nullptr;
        if (pattern == nullptr || notes == nullptr || !notes->valid()) return false;
        auto data = std::make_shared<library::PatternData>(*pattern->data);
        data->lengthTicks = library::PatternData::loopTicks(*notes);
        data->lanes.clear();
        data->lanes.push_back({library::LaneId{1}, library::NoteLane{std::move(notes)}});
        return library.editPattern(existing->pattern, pattern->revision, std::move(data)) == library::EditResult::done;
    }
    // A placement clip's name (the scene it was made from), for the Song view.
    juce::String placementName(std::uint64_t id) const {
        const auto* c = library.clip(library::ClipId{id});
        return c != nullptr ? juce::String::fromUTF8(c->info.name.c_str(), static_cast<int>(c->info.name.size())) : juce::String{};
    }
    // The pattern a cell's clip plays (0 for an empty cell). Cells with the same value are linked.
    std::uint64_t linkOf(int track, int scene) const {
        const auto* c = library.clip(cellClip(track, scene));
        return c != nullptr ? c->pattern.value : 0;
    }
    // How many cells play the same content as this one (1 when it is its own, 0 when empty).
    int linkedCells(int track, int scene) const {
        const auto link = linkOf(track, scene);
        if (link == 0) return 0;
        int n = 0;
        for (int s = 0; s < sceneCount(); ++s) for (int t = 0; t < trackCount(); ++t) n += linkOf(t, s) == link ? 1 : 0;
        return n;
    }
    // Gives a cell new content, as a new revision of the clip it already has (every use of that
    // clip hears it), or as a new clip for an empty cell. Content that is just a new, empty clip (no
    // audio, no notes, the default loop) empties the cell; an empty clip with its own loop is kept.
    // keepEmpty preserves explicit clip presence when loading or pasting a saved/copy identity.
    void setClip(int track, int scene, const SessionClip& content, bool keepEmpty = false) {
        if (content.rackClip != 0) { bindRackClip(track, scene, content.rackClip); return; }
        // Replacing a rack assignment creates ordinary content; it never rewrites the shared rack source.
        if (clip(track, scene).rackClip != 0) cells[static_cast<std::size_t>(scene)][static_cast<std::size_t>(track)] = {};
        const auto& blank = *emptyPattern();
        const bool nothing = !content.isAudioClip() && (content.pattern == nullptr
            || (content.pattern->empty() && content.pattern->loopSteps == blank.loopSteps));
        if (nothing && !keepEmpty) { clearClip(track, scene); return; }
        auto& cell = cells[static_cast<std::size_t>(scene)][static_cast<std::size_t>(track)];
        if (library.clip(cell) != nullptr) { setClipContent(cell, content); return; }
        cell = library.addClip(patternDataFor({}, content));
        prune();
    }
    // New content for a clip that exists, in the grid or in a parked playlist: every use of it changes.
    void setClipContent(library::ClipId id, const SessionClip& content) {
        const auto* existing = library.clip(id);
        if (existing == nullptr || content.rackClip != 0) return;
        const auto* pattern = library.pattern(existing->pattern);
        library.editPattern(existing->pattern, pattern->revision, patternDataFor(id, content));
        prune();
    }
    void clearClip(int track, int scene) {
        auto& cell = cells[static_cast<std::size_t>(scene)][static_cast<std::size_t>(track)];
        if (!cell) return;
        cell = {};
        prune();
    }
    // Drops clips no cell or Song placement uses any more, and audio no clip plays. (Undo keeps its own copies.)
    void prune() {
        std::vector<library::ClipId> roots;
        for (const auto& scene : cells) for (const auto id : scene) if (id) roots.push_back(id);
        for (const auto id : placementClips()) roots.push_back(library::ClipId{id});
        for (const auto& playlist : sessionPlaylists) for (const auto id : playlist.column) if (id) roots.push_back(id);   // a parked column is still in use
        for (int p = 0; p < channelRack.patternCount; ++p)
            if (const auto id = channelRack.clips[static_cast<std::size_t>(p)]) roots.push_back(library::ClipId{id});
        library.prune(roots);
        std::set<std::uint64_t> played;
        const auto note = [&](library::ClipId id) {
            const auto content = library.content(id);
            if (content == nullptr) return;
            for (const auto& lane : content->lanes)
                if (const auto* audio = std::get_if<library::AudioLane>(&lane.content)) played.insert(audio->media.value);
        };
        for (const auto& scene : cells) for (const auto id : scene) note(id);
        for (const auto& playlist : sessionPlaylists) for (const auto id : playlist.column) note(id);
        std::erase_if(media, [&](const auto& entry) { return !played.contains(entry.first); });
    }

    // ---- Session playlists (PARITY-32, format 132): keep every parked column in step with the grid -----------------
    std::vector<SessionPlaylist*> playlistsOf(std::uint64_t track) {
        std::vector<SessionPlaylist*> list;
        for (auto& p : sessionPlaylists) if (p.track == track) list.push_back(&p);
        return list;
    }
    std::vector<const SessionPlaylist*> playlistsOf(std::uint64_t track) const {
        std::vector<const SessionPlaylist*> list;
        for (const auto& p : sessionPlaylists) if (p.track == track) list.push_back(&p);
        return list;
    }
    void playlistsSceneInserted(int index) {
        for (auto& p : sessionPlaylists) if (!p.active) p.column.insert(p.column.begin() + juce::jlimit(0, static_cast<int>(p.column.size()), index), library::ClipId{});
    }
    void playlistsSceneDeleted(int index) {
        for (auto& p : sessionPlaylists) if (!p.active && index >= 0 && index < static_cast<int>(p.column.size())) p.column.erase(p.column.begin() + index);
    }
    void playlistsScenesSwapped(int a, int b) {
        for (auto& p : sessionPlaylists)
            if (!p.active && a >= 0 && b >= 0 && a < static_cast<int>(p.column.size()) && b < static_cast<int>(p.column.size())) std::swap(p.column[static_cast<std::size_t>(a)], p.column[static_cast<std::size_t>(b)]);
    }
    void playlistsTrackDeleted(std::uint64_t track) {
        std::erase_if(sessionPlaylists, [&](const SessionPlaylist& p) { return p.track == track; });
    }
    // The playlists are well formed: a known Session track, at least two per track and exactly one active, parked
    // columns as long as the grid has scenes and holding no Channel Rack clip.
    bool playlistsValid() const {
        std::map<std::uint64_t, std::pair<int, int>> perTrack;   // total, active
        for (const auto& p : sessionPlaylists) {
            const bool known = std::any_of(tracks.begin(), tracks.end(), [&](const SessionTrack& t) { return t.id == p.track; });
            if (!known || p.name.isEmpty() || p.name.length() > static_cast<int>(maxSessionPlaylistNameChars)) return false;
            auto& [total, active] = perTrack[p.track];
            ++total; active += p.active ? 1 : 0;
            if (p.active) { if (!p.column.empty()) return false; continue; }
            if (p.column.size() != static_cast<std::size_t>(sceneCount())) return false;
            for (const auto id : p.column) {
                if (!id) continue;
                const auto content = contentOf(id);
                if (library.clip(id) == nullptr || content.rackClip != 0) return false;
            }
        }
        for (const auto& [track, counts] : perTrack)
            if (counts.first < 2 || counts.first > static_cast<int>(maxSessionPlaylistsPerTrack) || counts.second != 1) return false;
        return true;
    }

    // The only way to change the Channel Rack's patterns: every slot whose content changed becomes a new revision of
    // its clip (a slot without one, such as a new or copied pattern, gets a clip of its own), pattern names become
    // clip names, and clips of deleted slots are dropped. Each slot must come back exactly from what the library now
    // holds; if one does not, or `next` is invalid, nothing changes and this returns false. Channels, routing and
    // view settings are taken as they are.
    // A plugin channel whose plugin changed starts with fresh macros; a channel without a plugin has none.
    void ensureChannelRacks() {
        std::map<std::uint64_t, PluginRackState> next;
        for (int c = 0; c < channelRack.channelCount; ++c) {
            const auto& info = channelRack.info[static_cast<std::size_t>(c)];
            if (!info.hasPlugin()) continue;
            const auto lane = channelRack.lanes[static_cast<std::size_t>(c)];
            auto& entry = next[lane];
            if (const auto found = channelRacks.find(lane); found != channelRacks.end() && found->second.instrument.instanceId == info.pluginInstance()) entry = found->second;
            entry.instrument.instanceId = info.pluginInstance();
            entry.instrument.descriptionXml = juce::String::fromUTF8(info.pluginDescription().c_str());
        }
        channelRacks = std::move(next);
    }
    bool setRack(rack::Project next) {
        if (!next.valid()) return false;
        auto lib = library;
        std::vector<std::uint64_t> used;
        for (int p = 0; p < next.patternCount; ++p) {
            const auto i = static_cast<std::size_t>(p);
            auto& key = next.clips[i];
            // One clip per slot, and only a clip this rack already owns: an id from another document's library
            // (a rack read from a file, say) could name some other clip here.
            const auto owned = channelRack.clips.begin() + channelRack.patternCount;
            if (std::find(used.begin(), used.end(), key) != used.end() || std::find(channelRack.clips.begin(), owned, key) == owned) key = 0;
            const library::ClipInfo info{next.patternNames[i], 0};
            const auto* clip = key != 0 ? lib.clip(library::ClipId{key}) : nullptr;
            // The same pattern object, in the same slot of the same clip, over the same lanes: nothing to do.
            if (clip != nullptr && next.lanes == channelRack.lanes && next.channelCount == channelRack.channelCount) {
                bool same = false;
                for (int q = 0; q < channelRack.patternCount && !same; ++q)
                    same = channelRack.clips[static_cast<std::size_t>(q)] == key && channelRack.patterns[static_cast<std::size_t>(q)] == next.patterns[i];
                if (same) { lib.setClipInfo(library::ClipId{key}, info); used.push_back(key); continue; }
            }
            const auto data = rack::toPatternData(next, p);
            if (data == nullptr || !data->valid()) return false;
            if (clip != nullptr) {
                const auto* pattern = lib.pattern(clip->pattern);
                if (pattern == nullptr) return false;
                if (!rack::samePatternData(*pattern->data, *data)
                    && lib.editPattern(clip->pattern, pattern->revision, data) != library::EditResult::done) return false;
                lib.setClipInfo(library::ClipId{key}, info);
            } else if ((key = lib.addClip(data, info).value) == 0) return false;
            used.push_back(key);
            const auto rebuilt = rack::fromPatternData(*lib.content(library::ClipId{key}), next, next.patterns[i].get());
            if (rebuilt == nullptr || !(*rebuilt == next.pattern(p))) return false;   // never lose a step or a note
        }
        // Sources with saved uses must remain in the bank. Refuse deletion atomically until their uses are cleared.
        const auto kept = [&](std::uint64_t id) {
            return std::find(next.clips.begin(), next.clips.begin() + next.patternCount, id) != next.clips.begin() + next.patternCount;
        };
        for (const auto& scene : cells) for (auto id : scene)
            if (rackPatternForClip(id.value) >= 0 && !kept(id.value)) return false;
        auto rebound = timeline;
        for (auto& r : rebound.regions) if (r.isPattern()) {
            const auto id = r.rackClip; // Document ownership is always by clip ID; indices are generated caches.
            if (id == 0 || !kept(id)) return false;
            r.rackClip = id;
            r.source = static_cast<int>(std::find(next.clips.begin(), next.clips.begin() + next.patternCount, id) - next.clips.begin());
        }
        auto identities = trackRegistry;
        auto owners = trackOwners();
        std::erase_if(owners, [](const TrackBinding& owner) { return owner.role == TrackRole::rack; });
        // Keep registry enumeration deterministic, following the current view order.
        auto position = owners.begin() + static_cast<std::ptrdiff_t>(tracks.size());
        for (int c = 0; c < next.channelCount; ++c)
            position = owners.insert(position, {TrackRole::rack, next.lanes[static_cast<std::size_t>(c)]}) + 1;
        if (!identities.synchronize(owners)) return false;
        library = std::move(lib);
        channelRack = std::move(next);
        timeline = std::move(rebound);
        trackRegistry = std::move(identities);
        ensureChannelRacks();
        prune();
        return true;
    }
    // The Channel Rack rebuilt from the library alone (what a save writes). Equal to channelRack.
    rack::Project rackFromLibrary() const {
        auto rebuilt = channelRack;
        for (int p = 0; p < channelRack.patternCount; ++p) {
            const auto i = static_cast<std::size_t>(p);
            const auto content = library.content(library::ClipId{channelRack.clips[i]});
            if (content == nullptr) continue;   // not in the library (a document made without createDefault)
            if (auto pattern = rack::fromPatternData(*content, channelRack, channelRack.patterns[i].get())) rebuilt.patterns[i] = std::move(pattern);
        }
        return rebuilt;
    }
    // Whether every rack pattern is in the library and is exactly what it holds.
    bool rackMatchesLibrary() const {
        for (int p = 0; p < channelRack.patternCount; ++p) {
            const auto i = static_cast<std::size_t>(p);
            const auto content = library.content(library::ClipId{channelRack.clips[i]});
            const auto rebuilt = content != nullptr ? rack::fromPatternData(*content, channelRack, nullptr) : nullptr;
            if (rebuilt == nullptr || !(*rebuilt == channelRack.pattern(p))) return false;
        }
        return true;
    }

    bool canAddTrack() const noexcept { return trackCount() < maxSessionTracks; }
    bool canAddScene() const noexcept { return sceneCount() < maxSessionScenes; }

    // Next "Track N" / "Scene N" whose number is not already used.
    juce::String nextTrackName() const {
        for (int n = 1;; ++n) {
            bool used = false;
            for (const auto& t : tracks) used = used || t.name == defaultTrackName(n - 1);
            if (!used) return defaultTrackName(n - 1);
        }
    }
    juce::String nextSceneName() const {
        for (int n = 1;; ++n) {
            bool used = false;
            for (const auto& s : scenes) used = used || s.name == defaultSceneName(n - 1);
            if (!used) return defaultSceneName(n - 1);
        }
    }
    int nextTrackColour() const {
        for (int c = 0; c < 64; ++c) {
            bool used = false;
            for (const auto& t : tracks) used = used || t.colour % 8 == c % 8;
            if (!used) return c % 8;
        }
        return trackCount() % 8;
    }

    // Rewrites every sidechain key of kind `from` with `map` (old index -> new index, or -1 for none), after
    // tracks moved or a track, bus or return went away, so a key never lands on whatever takes its place.
    template <class Map>
    void remapSidechains(Map&& map, KeySource from = KeySource::track) {
        const auto rack = [&](PluginRackState& r) {
            for (auto& effect : r.effects) {
                const bool trackKey = effect.sidechainFrom == KeySource::track || effect.sidechainFrom == KeySource::trackPostFader;
                const bool matches = from == KeySource::track ? trackKey : effect.sidechainFrom == from;
                if (effect.sidechain < 0 || !matches) continue;
                effect.sidechain = map(effect.sidechain);
                if (effect.sidechain < 0) effect.sidechainFrom = KeySource::track;
            }
        };
        for (auto& track : tracks) rack(track.plugins);
        rack(masterPlugins);
        for (auto& r : returns) rack(r.plugins);
        for (auto& bus : buses) rack(bus.plugins);
    }
    void sidechainTracksSwapped(int a, int b) { remapSidechains([=](int t) { return t == a ? b : t == b ? a : t; }); }
    void sidechainTrackDeleted(int track) { remapSidechains([=](int t) { return t == track ? -1 : t > track ? t - 1 : t; }); }
    // Buses and returns are slots: removing one leaves the others where they are, and drops keys from it.
    void sidechainBusDeleted(int bus) { remapSidechains([=](int b) { return b == bus ? -1 : b; }, KeySource::bus); }
    void sidechainReturnDeleted(int r) { remapSidechains([=](int k) { return k == r ? -1 : k; }, KeySource::returnTrack); }

    void clampSelection() noexcept {
        selectedTrack = juce::jlimit(0, juce::jmax(0, trackCount() - 1), selectedTrack);
        selectedScene = juce::jlimit(0, juce::jmax(0, sceneCount() - 1), selectedScene);
    }
private:
    // `content` as library data, for the clip `current` (or a new clip when there is none).
    std::shared_ptr<const library::PatternData> patternDataFor(library::ClipId current, const SessionClip& content) {
        auto data = std::make_shared<library::PatternData>();
        const auto& notes = content.pattern != nullptr ? content.pattern : emptyPattern();
        data->lengthTicks = library::PatternData::loopTicks(*notes);
        data->lanes.push_back({library::LaneId{1}, library::NoteLane{notes}});
        if (content.isAudioClip()) data->lanes.push_back({library::LaneId{2}, library::AudioLane{mediaFor(current, content), content.audioLoop}});
        return data;
    }
    // The media entry for `content`'s audio: the clip's own entry when it already plays that audio
    // from that file, otherwise a new one.
    library::MediaId mediaFor(library::ClipId current, const SessionClip& content) {
        auto render = content.audioPitchRender;
        auto pitch = content.audioPitch;
        // Replacing a source must never reuse the previous source's rendered samples.
        if (render && (render->source != content.audio || render->settings != pitch)) {
            render.reset();
            pitch = {};
        }
        const SessionMedia wanted{content.audio, content.audioFileName, content.audioFilePath, pitch, std::move(render)};
        if (const auto existing = library.content(current))
            for (const auto& lane : existing->lanes)
                if (const auto* audio = std::get_if<library::AudioLane>(&lane.content)) {
                    const auto found = media.find(audio->media.value);
                    if (found != media.end() && found->second == wanted) return audio->media;
                }
        const library::MediaId id{nextMedia++};
        media.emplace(id.value, wanted);
        return id;
    }
};

// True when two documents have the same content (selection is ignored).
// Clip contents are compared by identity, which is exact because they are
// immutable and replaced on every edit.
inline bool sameContent(const ProjectDocument& a, const ProjectDocument& b) {
    auto sameSettings = [](const TrackSettings& x, const TrackSettings& y) {
        return x.preset == y.preset && x.gain == y.gain && x.pan == y.pan
            && x.stereoWidth == y.stereoWidth && x.invertPolarity == y.invertPolarity && x.splitPan == y.splitPan && x.delayMs == y.delayMs
            && x.crossfade == y.crossfade
            && x.mute == y.mute && x.solo == y.solo && x.instrument == y.instrument
            && x.armed == y.armed && x.input == y.input && x.stereoInput == y.stereoInput && x.monitor == y.monitor
            && x.midiInputSource == y.midiInputSource && x.midiInputChannel == y.midiInputChannel
            && x.send == y.send && x.sendPre == y.sendPre && x.freezeScene == y.freezeScene && x.output == y.output
            && x.auxInput == y.auxInput && x.midiOut == y.midiOut && x.drum == y.drum && x.strings == y.strings && x.midiFx == y.midiFx && x.vca == y.vca && x.sameGroove(y) && x.sameFollow(y)
            && x.usesCustomPatch == y.usesCustomPatch && (!x.usesCustomPatch || user_synth::sameEditable(x.customPatch, y.customPatch));
    };
    if (!a.trackRegistry.sameOwners(b.trackRegistry)) return false;
    if (a.channelRacks != b.channelRacks) return false;
    if (a.masterPlugins != b.masterPlugins || a.masterGain != b.masterGain || a.crossfadePosition != b.crossfadePosition
        || !(a.recording == b.recording) || a.returns != b.returns
        || a.buses != b.buses || a.vcas != b.vcas) return false;

    if (!a.channelRack.sameContent(b.channelRack)) return false; // which pattern is selected is not an edit
    if (!(a.timeline == b.timeline)) return false;
    if (a.musicalScale != b.musicalScale || !(a.tuning == b.tuning) || !(a.exportSettings == b.exportSettings) || !(a.mastering == b.mastering) || !(a.scoring == b.scoring) || a.playerParts != b.playerParts || !(a.fileNaming == b.fileNaming) || !(a.sync == b.sync) || !(a.automationLinks == b.automationLinks) || !(a.trackFolders == b.trackFolders) || a.controllerMappings != b.controllerMappings || a.legacyRackSceneLaunch != b.legacyRackSceneLaunch || a.bpm != b.bpm || a.launchQuantizationSteps != b.launchQuantizationSteps || a.livePreset != b.livePreset || a.liveUsesCustom != b.liveUsesCustom
        || (a.liveUsesCustom && !user_synth::sameEditable(a.liveCustomPatch, b.liveCustomPatch))
        || !(a.liveDrum == b.liveDrum) || !(a.liveStrings == b.liveStrings)
        || a.steps.on != b.steps.on || a.steps.pitch != b.steps.pitch || a.steps.velocity != b.steps.velocity
        || a.tracks.size() != b.tracks.size() || a.scenes.size() != b.scenes.size())
        return false;
    for (std::size_t t = 0; t < a.tracks.size(); ++t)
        if (a.tracks[t].id != b.tracks[t].id || a.tracks[t].name != b.tracks[t].name
            || a.tracks[t].plugins != b.tracks[t].plugins || a.tracks[t].drumAssets != b.tracks[t].drumAssets || a.tracks[t].drumSlices != b.tracks[t].drumSlices || a.tracks[t].articulations != b.tracks[t].articulations || a.tracks[t].notes != b.tracks[t].notes || a.tracks[t].drumPaths != b.tracks[t].drumPaths || a.tracks[t].drumPads != b.tracks[t].drumPads || a.tracks[t].colour != b.tracks[t].colour || !sameSettings(a.tracks[t].settings, b.tracks[t].settings))
            return false;
    for (std::size_t s = 0; s < a.scenes.size(); ++s)
        if (a.scenes[s].id != b.scenes[s].id || a.scenes[s].name != b.scenes[s].name || a.scenes[s].follow != b.scenes[s].follow || a.scenes[s].trigger != b.scenes[s].trigger) return false;
    for (int s = 0; s < a.sceneCount(); ++s)
        for (int t = 0; t < a.trackCount(); ++t) {
            const auto x = a.clip(t, s);
            const auto y = b.clip(t, s);
            // Audio paths are excluded: they only change with the audio itself, or
            // when a portable save re-points them at collected copies.
            if (x.pattern != y.pattern || x.audio != y.audio || x.audioLoop != y.audioLoop || x.audioPitch != y.audioPitch) return false;
            if (a.clipFollow(t, s) != b.clipFollow(t, s) || a.clipLaunch(t, s) != b.clipLaunch(t, s)) return false;
            // Which cells share content is part of the song: linking two equal cells is an edit.
            if (a.linkOf(t, s) != b.linkOf(t, s)) return false;
        }
    if (a.sessionPlaylists.size() != b.sessionPlaylists.size()) return false;
    for (std::size_t i = 0; i < a.sessionPlaylists.size(); ++i) {   // a parked column is compared by what its clips hold
        const auto& x = a.sessionPlaylists[i]; const auto& y = b.sessionPlaylists[i];
        if (x.track != y.track || x.name != y.name || x.active != y.active || x.column.size() != y.column.size()) return false;
        for (std::size_t s = 0; s < x.column.size(); ++s) {
            if (static_cast<bool>(x.column[s]) != static_cast<bool>(y.column[s])) return false;
            if (!x.column[s]) continue;
            const auto cx = a.contentOf(x.column[s]), cy = b.contentOf(y.column[s]);
            const auto* ix = a.library.clip(x.column[s]); const auto* iy = b.library.clip(y.column[s]);
            if (cx.pattern != cy.pattern || cx.audio != cy.audio || cx.audioLoop != cy.audioLoop || cx.audioPitch != cy.audioPitch || ix == nullptr || iy == nullptr
                || ix->info.follow != iy->info.follow || ix->info.launch != iy->info.launch) return false;
        }
    }
    // The timelines are equal, so both name the same placement clips.
    for (const auto id : a.placementClips())
        if (a.contentOf(library::ClipId{id}).pattern != b.contentOf(library::ClipId{id}).pattern) return false;
    return true;
}

// Conversion to and from the on-disk session format. Audio paths are copied as
// strings; decoding is done separately by the loader.
inline SessionProjectData toProjectData(const ProjectDocument& doc) {
    SessionProjectData data(doc.trackCount(), doc.sceneCount());
    {
        std::vector<TrackEntry> entries;
        for (auto role : {TrackRole::session, TrackRole::rack, TrackRole::master, TrackRole::returnTrack, TrackRole::bus}) {
            const int count = role == TrackRole::session ? doc.trackCount() : role == TrackRole::rack ? doc.channelRack.channelCount
                : role == TrackRole::master ? 1 : role == TrackRole::returnTrack ? maxReturns : maxBuses;
            for (int slot = 0; slot < count; ++slot) if (auto id = doc.trackId(role, slot)) entries.push_back({id, {role, static_cast<std::uint64_t>(slot + 1)}});
        }
        if (!data.trackRegistry.restore(std::move(entries), doc.trackRegistry.nextId())) { data.selectedTrack = -1; return data; }
    }
    data.timeline = doc.timeline;
    data.masterPlugins = doc.masterPlugins;
    data.channelRacks = doc.channelRacks;
    for (std::size_t r = 0; r < doc.returns.size(); ++r) {
        const auto& ret = doc.returns[r];
        data.returns[r] = {ret.used, ret.used ? ret.name : juce::String{}, ret.settings};
        data.returnPlugins[r] = ret.used ? ret.plugins : PluginRackState{};
    }
    for (std::size_t b = 0; b < doc.buses.size(); ++b) {
        const auto& bus = doc.buses[b];
        data.buses[b] = {bus.used, bus.used ? bus.name : juce::String{}, bus.settings};
        data.busPlugins[b] = bus.used ? bus.plugins : PluginRackState{};
    }
    data.vcas = doc.vcas;

    data.channelRack = doc.rackFromLibrary();
    data.legacyRackSceneLaunch = doc.legacyRackSceneLaunch;
    data.launchQuantizationSteps = doc.launchQuantizationSteps;
    data.masterGain = doc.masterGain;
    data.crossfadePosition = doc.crossfadePosition;
    data.recording = doc.recording;
    data.selectedTrack = doc.selectedTrack;
    data.selectedScene = doc.selectedScene;
    data.bpm = doc.bpm;
    data.musicalScale = doc.musicalScale;
    data.tuning = doc.tuning;
    data.exportSettings = doc.exportSettings;
    data.mastering = doc.mastering;
    data.scoring = doc.scoring;
    data.playerParts = doc.playerParts;
    data.fileNaming = doc.fileNaming;
    data.sync = doc.sync;
    data.automationLinks = doc.automationLinks;
    data.trackFolders = doc.trackFolders;
    data.controllerMappings = doc.controllerMappings;
    data.synthPreset = doc.livePreset;
    data.synthUsesCustom = doc.liveUsesCustom;
    data.synthPatch = doc.liveUsesCustom ? doc.liveCustomPatch : presets[static_cast<std::size_t>(juce::jlimit(0, presetCount - 1, doc.livePreset))];
    data.synthDrum = doc.liveDrum; data.synthStrings = doc.liveStrings;
    for (int t = 0; t < doc.trackCount(); ++t) {
        const auto& track = doc.tracks[static_cast<std::size_t>(t)];
        data.plugins[t] = track.plugins;
        data.drumPaths[static_cast<std::size_t>(t)] = track.drumPaths;
        data.drumSlices[static_cast<std::size_t>(t)] = track.drumSlices;
        data.drumPads[static_cast<std::size_t>(t)] = track.drumPads;
        data.trackSettings[static_cast<std::size_t>(t)] = track.settings;
        data.trackNames[static_cast<std::size_t>(t)] = track.name;
        data.trackColours[static_cast<std::size_t>(t)] = track.colour;
        if (data.articulations.size() < static_cast<std::size_t>(t) + 1) data.articulations.resize(static_cast<std::size_t>(t) + 1);
        data.articulations[static_cast<std::size_t>(t)] = track.articulations;
        if (data.trackNotes.size() < static_cast<std::size_t>(t) + 1) data.trackNotes.resize(static_cast<std::size_t>(t) + 1);
        data.trackNotes[static_cast<std::size_t>(t)] = track.notes;
    }
    for (int s = 0; s < doc.sceneCount(); ++s) {
        data.sceneNames[static_cast<std::size_t>(s)] = doc.scenes[static_cast<std::size_t>(s)].name;
        data.sceneFollows[static_cast<std::size_t>(s)] = doc.scenes[static_cast<std::size_t>(s)].follow;
        data.sceneTriggers[static_cast<std::size_t>(s)] = doc.scenes[static_cast<std::size_t>(s)].trigger;
    }
    data.stepPattern = doc.steps.on;
    data.stepPitches = doc.steps.pitch;
    data.stepVelocities = doc.steps.velocity;
    std::map<std::uint64_t, int> uses;   // how many cells play each pattern
    for (int s = 0; s < doc.sceneCount(); ++s)
        for (int t = 0; t < doc.trackCount(); ++t) if (const auto link = doc.linkOf(t, s)) ++uses[link];
    for (int s = 0; s < doc.sceneCount(); ++s)
        for (int t = 0; t < doc.trackCount(); ++t) {
            auto& destination = data.clips[static_cast<std::size_t>(s)][static_cast<std::size_t>(t)];
            destination.pattern = doc.clip(t, s).pattern;   // shared, not copied
            destination.audioFilePath = doc.clip(t, s).audioFilePath;
            destination.audioLoop = doc.clip(t, s).isAudioClip() && doc.clip(t, s).audioLoop;
            destination.audioPitch = doc.clip(t, s).audioPitch;
            destination.follow = doc.clipFollow(t, s);
            destination.launch = doc.clipLaunch(t, s);
            destination.rackClip = doc.clip(t, s).rackClip;
            if (const auto link = doc.linkOf(t, s); destination.rackClip == 0 && link != 0
                && (uses[link] > 1 || (doc.cellClip(t,s) && !doc.clip(t,s).isAudioClip() && destination.pattern->notes.size()==0
                    && destination.pattern->loopSteps==emptyPattern()->loopSteps))) destination.link = link;
        }
    for (const auto& playlist : doc.sessionPlaylists) {   // PARITY-32 (format 134)
        int slot = -1;
        for (int t = 0; t < doc.trackCount(); ++t) if (doc.tracks[static_cast<std::size_t>(t)].id == playlist.track) slot = t;
        if (slot < 0) continue;
        SessionPlaylistData saved{slot, playlist.name, playlist.active, {}};
        for (const auto id : playlist.column) {
            SessionProjectClip clip;
            if (const auto* held = doc.library.clip(id)) {
                const auto content = doc.contentOf(id);
                clip.pattern = content.pattern;
                clip.audioFilePath = content.audioFilePath;   // format 163
                clip.audioLoop = content.isAudioClip() && content.audioLoop;
                clip.audioPitch = content.audioPitch;
                clip.follow = held->info.follow;
                clip.launch = held->info.launch;
                clip.link = held->pattern.value;   // nonzero: the cell holds a clip; equal values share content
            }
            saved.column.push_back(std::move(clip));
        }
        data.sessionPlaylists.push_back(std::move(saved));
    }
    for (const auto id : doc.placementClips()) {
        auto& destination = data.placementClips[id];
        destination.pattern = doc.contentOf(library::ClipId{id}).pattern;
        destination.name = doc.placementName(id);
    }
    return data;
}

inline ProjectDocument fromProjectData(const SessionProjectData& source) {
    auto data = source;
    if (data.trackRegistry.entries().empty()) data.trackRegistry.synchronize(data.trackOwners());
    auto doc = ProjectDocument::createDefault(data.trackCount(), data.sceneCount());
    // Rack ids belong to the saved document's namespace. Rebind all uses together after importing its bank.
    doc.timeline = {};
    doc.timeline.tempo = data.bpm;
    doc.masterPlugins = data.masterPlugins;
    for (std::size_t r = 0; r < doc.returns.size(); ++r)
        doc.returns[r] = {data.returns[r].used, data.returns[r].name, data.returns[r].settings, data.returnPlugins[r]};
    for (std::size_t b = 0; b < doc.buses.size(); ++b)
        doc.buses[b] = {data.buses[b].used, data.buses[b].name, data.buses[b].settings, data.busPlugins[b]};
    doc.vcas = data.vcas;

    // Each saved pattern becomes a clip of its own (copies made with addPattern stay independent).
    doc.channelRacks = data.channelRacks;
    if (!doc.setRack(data.channelRack)) doc.channelRack = data.channelRack;   // only for data that failed validation
    doc.ensureChannelRacks();
    std::map<std::uint64_t, std::uint64_t> rackIds;
    for (int p = 0; p < data.channelRack.patternCount; ++p)
        rackIds[data.channelRack.clips[static_cast<std::size_t>(p)]] = doc.channelRack.clips[static_cast<std::size_t>(p)];
    doc.timeline = data.timeline;
    doc.timeline.tempo = data.bpm;
    for (auto& r : doc.timeline.regions) if (r.isPattern())
        r.rackClip = r.rackClip != 0 ? rackIds.at(r.rackClip) : doc.channelRack.clips[static_cast<std::size_t>(r.source)];
    doc.legacyRackSceneLaunch = data.legacyRackSceneLaunch;
    doc.launchQuantizationSteps = data.launchQuantizationSteps;
    doc.masterGain = data.masterGain;
    doc.crossfadePosition = data.crossfadePosition;
    doc.recording = data.recording;
    doc.selectedTrack = data.selectedTrack;
    doc.selectedScene = data.selectedScene;
    doc.bpm = data.bpm;
    doc.musicalScale = data.musicalScale;
    doc.tuning = data.tuning;
    doc.exportSettings = data.exportSettings;
    doc.mastering = data.mastering;
    doc.scoring = data.scoring;
    doc.playerParts = data.playerParts;
    doc.fileNaming = data.fileNaming;
    doc.sync = data.sync;
    doc.automationLinks = data.automationLinks;
    doc.trackFolders = data.trackFolders;
    doc.controllerMappings = data.controllerMappings;
    doc.livePreset = data.synthPreset;
    doc.liveUsesCustom = data.synthUsesCustom;
    doc.liveCustomPatch = data.synthUsesCustom ? data.synthPatch
        : presets[static_cast<std::size_t>(juce::jlimit(0, presetCount - 1, data.synthPreset))];
    doc.liveDrum = data.synthDrum; doc.liveStrings = data.synthStrings;
    for (int t = 0; t < data.trackCount(); ++t) {
        auto& track = doc.tracks[static_cast<std::size_t>(t)];
        track.plugins = data.plugins[t];
        track.drumPaths = data.drumPaths[static_cast<std::size_t>(t)];
        track.drumSlices = data.drumSlices[static_cast<std::size_t>(t)];
        track.drumPads = data.drumPads[static_cast<std::size_t>(t)];
        track.settings = data.trackSettings[static_cast<std::size_t>(t)];
        if (data.trackNames[static_cast<std::size_t>(t)].isNotEmpty()) track.name = data.trackNames[static_cast<std::size_t>(t)];
        track.colour = data.trackColours[static_cast<std::size_t>(t)];
        if (static_cast<std::size_t>(t) < data.articulations.size()) track.articulations = data.articulations[static_cast<std::size_t>(t)];
        if (static_cast<std::size_t>(t) < data.trackNotes.size()) track.notes = data.trackNotes[static_cast<std::size_t>(t)];
    }
    for (int s = 0; s < data.sceneCount(); ++s) {
        if (data.sceneNames[static_cast<std::size_t>(s)].isNotEmpty())
            doc.scenes[static_cast<std::size_t>(s)].name = data.sceneNames[static_cast<std::size_t>(s)];
        doc.scenes[static_cast<std::size_t>(s)].follow = data.sceneFollows[static_cast<std::size_t>(s)];
        doc.scenes[static_cast<std::size_t>(s)].trigger = data.sceneTriggers[static_cast<std::size_t>(s)];
    }
    doc.steps.on = data.stepPattern;
    doc.steps.pitch = data.stepPitches;
    doc.steps.velocity = data.stepVelocities;
    std::map<std::uint64_t, library::ClipId> links;   // saved link -> the first clip with it
    for (int s = 0; s < data.sceneCount(); ++s)
        for (int t = 0; t < data.trackCount(); ++t) {
            const auto& source = data.clips[static_cast<std::size_t>(s)][static_cast<std::size_t>(t)];
            // A linked cell after the first of its link shares that cell's content; every other cell is its own.
            if (source.rackClip != 0) {
                doc.bindRackClip(t, s, rackIds.at(source.rackClip));
                continue;
            }
            if (source.link != 0) {
                const auto first = links.find(source.link);
                if (first != links.end() && doc.library.clip(first->second) != nullptr) {
                    doc.cells[static_cast<std::size_t>(s)][static_cast<std::size_t>(t)] = doc.library.linkClip(first->second);
                    continue;
                }
            }
            SessionClip clip;
            clip.pattern = source.pattern.shared() != nullptr ? source.pattern.shared() : emptyPattern();
            clip.audioFilePath = source.audioFilePath;
            clip.audioLoop = source.audioLoop;
            clip.audioPitch = source.audioPitch;
            // Nonzero saved identity distinguishes an explicit empty clip.
            doc.setClip(t, s, clip, source.link != 0);
            if (!source.follow.isDefault()) doc.setClipFollow(t, s, source.follow);
            if (!source.launch.isDefault()) doc.setClipLaunch(t, s, source.launch);
            if (source.link != 0 && doc.cellClip(t, s)) links[source.link] = doc.cellClip(t, s);
        }
    // PARITY-32 (format 134): playlists. A parked column is built in the track's grid column, so it goes through the
    // same setClip path as every cell. The grid's own column waits in a placeholder entry (so prune() keeps it) and the
    // column being built is kept in the entry that will hold it; both are in sessionPlaylists while building.
    for (const auto& saved : data.sessionPlaylists) {
        if (saved.track < 0 || saved.track >= doc.trackCount()) continue;
        const auto trackId = doc.tracks[static_cast<std::size_t>(saved.track)].id;
        const auto column = static_cast<std::size_t>(saved.track);
        if (saved.active) { doc.sessionPlaylists.push_back({trackId, saved.name, true, {}}); continue; }
        std::vector<library::ClipId> gridColumn;
        for (int s = 0; s < doc.sceneCount(); ++s) gridColumn.push_back(doc.cells[static_cast<std::size_t>(s)][column]);
        doc.sessionPlaylists.push_back({trackId, {}, false, gridColumn});   // the placeholder
        const auto held = doc.sessionPlaylists.size() - 1;
        doc.sessionPlaylists.push_back({trackId, saved.name, false, std::vector<library::ClipId>(static_cast<std::size_t>(doc.sceneCount()))});
        const auto built = doc.sessionPlaylists.size() - 1;
        std::map<std::uint64_t, library::ClipId> columnLinks;
        for (int s = 0; s < doc.sceneCount() && s < static_cast<int>(saved.column.size()); ++s) {
            const auto& source = saved.column[static_cast<std::size_t>(s)];
            auto& cell = doc.cells[static_cast<std::size_t>(s)][column];
            cell = {};
            if (source.link != 0) {
                const auto first = columnLinks.find(source.link);
                if (first != columnLinks.end() && doc.library.clip(first->second) != nullptr) cell = doc.library.linkClip(first->second);
                else {
                    SessionClip clip;
                    clip.pattern = source.pattern.shared() != nullptr ? source.pattern.shared() : emptyPattern();
                    clip.audioFilePath = source.audioFilePath;
                    clip.audioLoop = source.audioLoop;
                    clip.audioPitch = source.audioPitch;
                    doc.setClip(saved.track, s, clip, true);
                    if (!source.follow.isDefault()) doc.setClipFollow(saved.track, s, source.follow);
                    if (!source.launch.isDefault()) doc.setClipLaunch(saved.track, s, source.launch);
                    if (doc.cells[static_cast<std::size_t>(s)][column]) columnLinks[source.link] = doc.cells[static_cast<std::size_t>(s)][column];
                }
            }
            doc.sessionPlaylists[built].column[static_cast<std::size_t>(s)] = doc.cells[static_cast<std::size_t>(s)][column];
            doc.cells[static_cast<std::size_t>(s)][column] = {};
        }
        for (int s = 0; s < doc.sceneCount(); ++s) doc.cells[static_cast<std::size_t>(s)][column] = doc.sessionPlaylists[held].column[static_cast<std::size_t>(s)];
        doc.sessionPlaylists.erase(doc.sessionPlaylists.begin() + static_cast<std::ptrdiff_t>(held));   // the placeholder
    }
    // Placement clips get new ids in this library; the regions follow.
    std::map<std::uint64_t, std::uint64_t> placed;
    for (const auto& [saved, source] : data.placementClips)
        placed[saved] = doc.addPlacementClip(source.pattern.shared() != nullptr ? source.pattern.shared() : emptyPattern(), source.name).value;
    for (auto* list : {&doc.timeline.regions, &doc.timeline.frozenOriginals, &doc.timeline.takes, &doc.timeline.parked})
        for (auto& r : *list) if (r.ownsClip()) { const auto found = placed.find(r.clip); r.clip = found != placed.end() ? found->second : 0; }
    {
        std::vector<TrackEntry> entries;
        for (auto owner : doc.trackOwners()) {
            int slot = 0;
            if (owner.role == TrackRole::session) {
                while (doc.tracks[static_cast<std::size_t>(slot)].id != owner.key) ++slot;
            } else if (owner.role == TrackRole::rack) {
                while (doc.channelRack.lanes[static_cast<std::size_t>(slot)] != owner.key) ++slot;
            } else slot = static_cast<int>(owner.key - 1);
            entries.push_back({data.trackRegistry.idFor({owner.role, static_cast<std::uint64_t>(slot + 1)}), owner});
        }
        doc.trackRegistry.restore(std::move(entries), data.trackRegistry.nextId());
    }
    doc.prune();
    doc.clampSelection();
    return doc;
}

// Why `folders` cannot be this document's: every member must be one of its Session tracks.
inline juce::String trackFoldersRefusal(const ProjectDocument& d, const TrackFolders& folders) {
    if (!folders.valid()) return "Track folders hold one to many tracks each, a track in only one folder.";
    for (const auto& folder : folders.all())
        for (const auto id : folder.members)
            if (d.trackSlot(id, TrackRole::session) < 0) return "A track folder names a track the project does not have.";
    return {};
}

} // namespace alien
