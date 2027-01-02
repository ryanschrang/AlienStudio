#pragma once
#include "ForeignExport.h"
#include "ProjectPreview.h"
#include <span>
#include "DrumStretch.h"
#include "ProjectImport.h"
#include "SongMidiTake.h"
#include "ProjectDocument.h"
#include "ProjectChanges.h"
#include "PluginVersions.h"
#include "ProjectBackup.h"
#include "PerformanceRecording.h"
#include "Resynthesis.h"
#include "SceneCommands.h"
#include "RecordedTakeCommands.h"
#include "TrackStructureCommands.h"
#include "SessionPlaylistCommands.h"
#include "MidiClipCommands.h"
#include "ClipboardClipCommands.h"
#include "SessionClipCommands.h"
#include "RackCommands.h"
#include "ReturnCommands.h"
#include "BusCommands.h"
#include "SidechainCommands.h"
#include "DeviceCommands.h"
#include "PluginPresetCommands.h"
#include "MacroCommands.h"
#include "TempoCommands.h"
#include "FreezeCommands.h"
#include "SongMarkerCommands.h"
#include "SongClipCommands.h"
#include "ClipNotesCommands.h"
#include "AutomationCommands.h"
#include "AutomationLinkEdit.h"
#include "RackChannelCommands.h"
#include "RackPatternCommands.h"
#include "ViewModes.h"
#include "ToneEngine.h"
#include "AudioClipImport.h"
#include "SoundFontImport.h"
#include "SessionAudioImportPlan.h"
#include "SongAudioImport.h"
#include "StereoSplit.h"
#include "StemTracks.h"
#include "SongPlacementEdit.h"
#include "DrumPadEdit.h"
#include "ArrangementWarp.h"
#include "StreamedClipView.h"
#include "AudioRelink.h"
#include "PortableProject.h"
#include "DocumentHistory.h"
#include "PianoRollProcessing.h"
#include "RackSounds.h"
#include "RackChannelNotes.h"
#include "DrumTransientSlices.h"
#include "DiskRecording.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>
#include <vector>
#include <mutex>
#include <map>
#include <set>

// Owns the ProjectDocument and is the only code that changes it. Every edit
// goes through here so the audio engine is kept in sync. Callers report each
// finished edit with commit(), which feeds undo/redo, the unsaved-changes
// state and autosave. File work and audio decoding run on a worker thread;
// results come back on the message thread. Message thread only.
namespace alien {

// T1-04 D10: what the status bar and an export say about Channel Rack hits that could not be played (D8, D9).
inline juce::String rackDropText(std::uint64_t hits) {
    return juce::String(static_cast<juce::int64>(hits)) + (hits == 1 ? " Channel Rack hit was" : " Channel Rack hits were") + " not played";
}
inline const char* const rackDropTip =
    "The Channel Rack had no room for them: too many notes, ratchets or nudged hits at the same moment for its "
    "plugin instruments, or not enough memory for every channel. Thin out the densest steps or chords and play again.";
// T1-04 D11: the same for MIDI that a Song or Session track's instrument could not be given.
inline juce::String trackMidiDropText(std::uint64_t events) {
    return juce::String(static_cast<juce::int64>(events)) + (events == 1 ? " MIDI event for a track instrument was" : " MIDI events for track instruments were")
        + " not sent, and their notes were stopped";
}
inline const char* const trackMidiDropTip =
    "More than 4,096 notes or controller messages reached one track's instrument at the same moment, so the rest were "
    "dropped and every instrument was told to end its notes. Thin out stacked clips or dense MIDI on that track.";
// T1-04 D12: streamed audio that played with gaps, or could not be read, during playback. `tracks` are 1-based.
inline juce::String trackListText(const juce::Array<int>& tracks) {
    juce::String out = tracks.size() == 1 ? "track " : "tracks ";
    for (int i = 0; i < tracks.size(); ++i)
        out << (i == 0 ? "" : i == tracks.size() - 1 ? " and " : ", ") << tracks[i];
    return out;
}
inline juce::String streamProblemText(const juce::Array<int>& droppedOut, const juce::Array<int>& unreadable) {
    juce::StringArray parts;
    if (!droppedOut.isEmpty()) parts.add("Streamed audio dropped out on " + trackListText(droppedOut) + ": the disk could not keep up");
    if (!unreadable.isEmpty()) parts.add("Streamed audio on " + trackListText(unreadable) + " could not be read, so it stopped");
    return parts.joinIntoString("; ");
}
inline const char* const streamDropoutTip =
    "Long audio clips are read from disk while they play. The disk did not deliver in time, so there were gaps of "
    "silence. Close programs that use the disk heavily, or keep the project's audio on a faster, local drive.";
inline const char* const streamUnreadableTip =
    "The audio file may have been moved, deleted or changed, or its drive disconnected. Check the file, then open the "
    "project again; Search for missing audio finds a moved file.";
// Everything dropped, for a status line or an export summary; empty if nothing was.
inline juce::String droppedNotesText(std::uint64_t rackHits, std::uint64_t trackEvents) {
    juce::StringArray parts;
    if (rackHits > 0) parts.add(rackDropText(rackHits));
    if (trackEvents > 0) parts.add(trackMidiDropText(trackEvents));
    return parts.joinIntoString("; ");
}

class ProjectController {
public:
    static constexpr std::size_t maxSessionAudioBytes = 512u * 1024u * 1024u;

    explicit ProjectController(ToneEngine& toneEngine);

    ~ProjectController();

    std::function<void()> onMusicalScaleChanged;
    // The key cannot change during a take, or while the last one is still finishing.
    bool projectScaleOpen() const { return !busy && !isRecording() && !engine.recording.active(); }
    // Live side of SetProjectScale. CommandEngine owns the history entry.
    bool applyProjectScale(int root, ScaleType type);
    // MIDI-09: live side of SetProjectTuning. CommandEngine owns the history entry.
    bool applyProjectTuning(const ProjectTuning& tuning);
    const ProjectDocument& document() const noexcept { return doc; }
    void setExternalBusy(bool value) { setBusy(value); }
    bool isBusy() const noexcept { return busy; }
    const juce::File& currentFile() const noexcept { return projectFile; }

    // Message-thread notifications.
    std::function<void(const juce::String&, const juce::String&)> onProjectStatus; // text, tooltip
    std::function<void(const juce::String&, const juce::String&)> onImportStatus;
    std::function<void(bool)> onBusyChanged;
    std::function<void()> beforeDocumentReplaced; // e.g. release held notes
    std::function<void()> onDocumentReplaced;     // whole document was opened/replaced
    std::function<void(int, int)> onClipContentChanged;
    std::function<void()> onDocumentRestored;     // undo/redo replaced the document
    std::function<void()> onBeforeSnapshot;
    // Last word on a song before it is published to the engine (the ARA inserts take their regions out of it).
    std::function<void(ArrangementPlayback&)> decorateSong;
    void republishSong() { published.known = false; publishArrangement(); }
    // AI-01: the engine plays `proposed` instead of the project, until endAudition or the next full push. The project, its
    // Undo history and what Save writes stay as they are. False when it cannot be heard this way: busy, recording, or a
    // Song with audio that has to be rendered first.
    bool audition(const ProjectDocument& proposed);
    void endAudition();
    bool auditioning() const noexcept { return auditionActive; }
    // Autosave runs unattended while the user may be playing, so it gets its own
    // hook: the owner can decline to interrupt audio to capture plugin state.
    std::function<void()> onBeforeAutosaveSnapshot;
    // REQ-31: the version of a plugin on this computer. With it, every project file written records the versions of
    // the plugins that are running, and opening one lists those that changed since. Message thread.
    plugin_versions::Lookup installedPluginVersion;
    std::function<void()> onPluginVersionChanges;   // the list below is new
    // What changed since the open project was saved; empty again after it is saved.
    const std::vector<plugin_versions::Change>& pluginVersionChanges() const noexcept { return versionChanges; }
    std::function<void()> beforeStructureEdit;
    std::function<void()> onHistoryChanged;       // undo/redo availability or unsaved state changed

    // Change notifications (UISCALE-07) ----------------------------------
    // What changed, told to the views that show it; see ProjectChanges.h. Every finished edit (commit), undo,
    // redo and project load publishes the kinds it changed, so a view refreshes for those alone. Message
    // thread only: nothing here is touched by the audio thread.
    // The first listener starts from the selection as it stands: nobody was told about an earlier one.
    void addChangeListener(ProjectChangeListener* listener) {
        if (changes.listenerCount() == 0) toldSelection = {doc.selectedTrack, doc.selectedScene, doc.channelRack.selectedPattern};
        changes.add(listener);
    }
    void removeChangeListener(ProjectChangeListener* listener) { changes.remove(listener); }
    // Tell the listeners now. For a change the controller cannot see for itself; edits that end in commit()
    // need no call. A selection that moved since the last notification is added.
    void publishChanges(ChangeSet set);
    // The selected track, scene and rack pattern are set by many paths that make no Undo step. The main
    // window calls this on its timer, so a moved selection is published between edits, never inside one.
    void publishSelectionIfMoved() { publishChanges({}); }
    // Counts the notifications sent. A view that notes it when it rebuilds can tell whether it is already
    // built for the latest change.
    std::uint64_t changeSerial() const noexcept { return changeCount; }
    // "Re-read everything": an edit that replaced parts of the document without going through commit() alone
    // (an import, a drum slice, a flatten). Publishes every kind as restored, then calls onDocumentRestored.
    void notifyDocumentRestored() { publishChanges(ChangeSet::restoredEverything()); if (onDocumentRestored) onDocumentRestored(); }

    // Undo, redo and unsaved changes -------------------------------------
    // Call after every finished edit. focusTrack/focusScene name the clip the
    // edit changed (shown again when it is undone). Edits with the same
    // coalesceKey made in quick succession become one undo step.
    void commit(const juce::String& label, int focusTrack = -1, int focusScene = -1,
                const juce::String& coalesceKey = {}, bool continuous = false, int undoTrack = -1, int undoScene = -1);

    // Start a fresh history from the current document (e.g. at startup).
    void markAsNewBaseline();

    void runtimePluginEdited() { runtimeDirty = true; historyChanged(); }
    // True when a plugin was edited since its state was last copied into the document.
    bool pluginStateDirty() const noexcept { return runtimeDirty; }
    void setPluginRacks(const std::vector<PluginRackState>& racks, const PluginRackState& master);
    void setPluginRacks(const std::vector<PluginRackState>& racks, const PluginRackState& master, const ReturnRacks& returns);
    void setPluginRacks(const std::vector<PluginRackState>& racks, const PluginRackState& master, const ReturnRacks& returns, const BusRacks& buses);
    // The group buses' FX racks (empty for unused slots), in the shape PluginHost takes them.
    BusRacks busRacks() const;

    // The return tracks' FX racks (empty for unused slots), in the shape PluginHost takes them.
    ReturnRacks returnRacks() const;
    bool canUndo() const noexcept { return history.canUndo(); }
    bool canRedo() const noexcept { return history.canRedo(); }
    juce::String undoLabel() const { return history.undoLabel(); }
    juce::String redoLabel() const { return history.redoLabel(); }
    // REQ-26: every state of the history, going to one, and naming the current one.
    std::vector<DocumentHistory::Row> historyRows() const { return history.rows(); }
    bool jumpToHistory(std::uint64_t node);
    bool nameHistoryState(const juce::String& name) { return history.nameCurrent(name); }
    void dropHistoryBranches() { history.dropSideBranches(); }
    bool isDirty() const noexcept { return runtimeDirty || history.currentId() != savedId; }

    bool undo();

    bool redo();

    // Put back a document captured earlier in the same edit, before it was committed
    // (e.g. a command batch that failed part way). The history is not changed.
    void revertTo(const ProjectDocument& state) { restore(state, {{}, state.selectedTrack, state.selectedScene}); }

    // Replace the song with an empty default project.
    void newProject();
    // A project built by commands on top of newProject(): make it the new session's starting point and redraw it.
    void adoptAsNewProject() {
        history.reset(doc);
        savedId = history.currentId();
        discardRecovery();
        publishChanges(ChangeSet::everything());
        if (onDocumentReplaced) onDocumentReplaced();
        historyChanged();
        status("New session", {});
    }
    // Replace the song with the default template if set, otherwise an empty default project.
    void newProjectFromDefault();
    // Start a fresh unsaved session initialized from `templateFile`.
    void openTemplate(const juce::File& templateFile);
    void saveTemplate(const juce::File& target, bool asDefault = false, std::function<void(bool)> done = {});
    void saveAsDefaultTemplate(std::function<void(bool)> done = {});
    void chooseTemplateToSave(std::function<void(bool)> done = {});

    // Autosave and crash recovery ----------------------------------------
    static juce::File recoveryDirectory();
    // Tests point autosave somewhere temporary so a real autosave is never touched.
    static juce::File& recoveryDirectoryOverride() { static juce::File directory; return directory; }
    static juce::File recoveryFile() { return recoveryDirectory().getChildFile("Autosave.alienstudio"); }
    static juce::File recoveryInfoFile() { return recoveryDirectory().getChildFile("Autosave.json"); }

    // An autosave left behind means the last session did not close normally.
    static bool hasRecoverableSession() { return recoveryFile().existsAsFile(); }

    // The project the autosave belonged to, if it had been saved before.
    static juce::File recoveredOriginalFile();

    // Recent projects list (kept locally beside recovery/version settings) ---
    static constexpr int maxRecentProjects = 10;
    static juce::File recentProjectsFile() { return recoveryDirectory().getChildFile("RecentProjects.json"); }
    static std::vector<juce::File> recentProjects();
    static bool recordRecentProject(const juce::File& project);
    static bool removeRecentProject(const juce::File& project);
    static bool clearRecentProjects();
    static juce::String recentProjectLabel(const juce::File& project, const std::vector<juce::File>& all);

    // Custom project templates and optional default startup template ---------
    static constexpr int maxListedTemplates = 32;
    static juce::File templatesDirectory();
    static juce::File defaultTemplateFile();
    static bool hasDefaultTemplate() { return defaultTemplateFile().existsAsFile(); }
    static std::vector<juce::File> projectTemplates();
    static juce::String templateLabel(const juce::File& file) { return file.getFileNameWithoutExtension(); }
    static juce::String sanitizeTemplateName(const juce::String& name);
    static juce::File templateFileForName(const juce::String& name);
    static bool clearDefaultTemplate();

    // CLOUD-01 local version history (opt-in, off by default) ------------
    // When on, each successful save also keeps a copy in a "<Name> versions" folder next to the project
    // (the newest 20; a save identical to the newest version adds none). Keeping a version can fail
    // without failing the save. The choice is an app setting, kept beside the autosave.
    static constexpr int maxProjectVersions = 20;
    static juce::File versionSettingsFile() { return recoveryDirectory().getChildFile("VersionHistory.json"); }
    static bool keepsVersionHistory();
    static bool setKeepVersionHistory(bool keep);
    static juce::File versionDirectory(const juce::File& project);
    // The project's kept versions, newest first.
    static std::vector<juce::File> projectVersions(const juce::File& project);
    // When a version was saved, as the person reads it ("2026-12-06 14:03:22").
    static juce::String versionLabel(const juce::File& version);
    // Keep `data` as the newest version of `project` and prune the oldest. Any thread; touches only files.
    static bool keepProjectVersion(const juce::File& project, const SessionProjectData& data, juce::String& error);
    // Open a kept version of the open project in its place, unsaved: saving writes it over the project.
    void openVersion(const juce::File& version);
    // CLOUD-01 backup folder (opt-in) -------------------------------------
    // Each successful save is then also copied there by a worker of its own (ProjectBackup.h), so it holds nothing up.
    // A backup that fails or is cut short by quitting never undoes the save; it is remembered and made up for at the
    // next save or start. The folder is an app setting, kept beside the autosave.
    static juce::File backupSettingsFile() { return recoveryDirectory().getChildFile("Backup.json"); }
    static juce::File backupFolder();   // none: off
    static bool setBackupFolder(const juce::File& folder);
    void backUpSaved();     // the open project's file, as it is
    void backUpNow();       // the same, but saves first when there is something to save
    void resumeBackups();   // at start: what the last session left waiting
    bool isBackingUp() const noexcept { return backingUp != juce::File{} || !backupQueue.empty(); }
    void publishSharedSnapshot(const juce::File& folder);
    void openSharedSnapshot(const juce::File& file);

    static void deleteRecoveryFiles();

    // Serialise cleanup with an in-flight writer. A queued writer and its UI
    // completion also carry a generation so neither can revive discarded work.
    void discardRecovery();
    bool isAutosaving() const noexcept { return autosaving; }

    // Write an autosave copy on the worker thread if there are unsaved edits
    // that have not been autosaved yet. Never touches the user's project file.
    void autosaveIfNeeded();

    // Open the autosave. The result keeps the original project path (if any)
    // and counts as unsaved, so the user decides where to keep it.
    void recoverSession();

    // Engine synchronisation ---------------------------------------------
    void pushDocumentToEngine();

    // Track and scene structure --------------------------------------------
    // Appending never disturbs playback. Any other structural edit renumbers
    // tracks or scenes, so Session playback is stopped first; this keeps the
    // engine's per-track slots and clip indices consistent with the document.
    bool applyTrackStructureCommand(const track_structure::Edit& edit);
    bool applySessionPlaylistCommand(const session_playlist::Edit& edit);   // PARITY-32: create, switch, rename, delete a track's playlists
    bool addTrack();

    bool deleteTrack(int track);

    bool moveTrack(int track, int delta);

    bool renameTrack(int track, const juce::String& name);

    // Number of colours in the track palette (ui::trackColour).
    static constexpr int trackColourCount = track_structure::colourCount;
    bool setTrackColour(int track, int colour);

    bool addScene();

    // Shared document reducer; live effects happen only after a complete valid candidate.
    // CommandEngine owns history. The direct scene adapters also use this boundary.
    bool applySceneCommand(const scene_edit::Edit& edit);

    bool duplicateScene(int scene);

    bool deleteScene(int scene);

    bool moveScene(int scene, int delta);

    bool renameScene(int scene, const juce::String& name);

    // Validated noncommitting adapter for the master-volume command.
    bool setMasterVolume(double gain);
    // Legacy engine readback for saving/autosave and remaining direct controls.
    void masterGainEdited() { doc.masterGain = sanitizedMasterGain(engine.masterControls.gain.load()); }
    void returnSettingsEdited(int r);
    void busSettingsEdited(int b);

    // Group buses. A new bus takes the first free slot (its index, or -1 when all are in use);
    // deleting one sends its tracks back to the master and drops its FX. Buses feed only the
    // master, so no edit can make a loop. The caller commits, and rebuilds the plugin racks
    // after a delete.
    int addBus(const juce::String& name = {});
    bool renameBus(int b, const juce::String& name);
    bool deleteBus(int b);
    // Validated noncommitting strip adapters: each writes the document and the engine, and the
    // caller commits. A strip takes the same ranges as a track fader and pan.
    bool setBusVolume(int b, double gain);
    bool setBusPan(int b, double pan);
    bool setBusMute(int b, bool muted);
    bool setVca(int vca, double gain, bool muted);   // a VCA fader's level (0..2) and mute (ROADMAP 7.2)
    bool setMemberVca(bool bus, int index, int vca); // which VCA fader a track or bus follows (-1: none)
    bool setBusSolo(int b, bool soloed);
    bool setBusOutput(int b, int output);   // the master (-1) or another bus; false for a loop (ROADMAP 7.2)
    bool setReturnVolume(int r, double gain);
    bool setReturnPan(int r, double pan);
    bool setReturnMute(int r, bool muted);
    // Return tracks (MIX-05). A new return takes the first free slot (its index, or -1 when all are
    // in use) and that slot's letter: sends and send automation name the slot, so removing a return
    // never moves another's. Removing one turns every track's send to it off, drops its send
    // automation and its FX. The caller commits, and rebuilds the plugin racks after a removal.
    int addReturn(const juce::String& name = {});
    bool renameReturn(int r, const juce::String& name);
    bool deleteReturn(int r);

    // -1 sends the track to the master. The engine hears the change at once; the caller commits.
    bool setTrackOutput(int track, int output);
    bool setTrackMidiOutput(int track, MidiOutputTarget target);
    // PARITY-09: replaces a track's MIDI FX chain and hands it to the engine. False when busy, out of range, invalid or unchanged.
    bool setTrackMidiFx(int track, const midifx::ChainSettings& chain);
    bool setTrackArticulations(int track, const std::vector<Articulation>& list);
    bool setTrackNotes(int track, const juce::String& text);
    bool setTrackMidiOutputOptions(int track, bool clock, bool programChange, double offsetMs, bool timecode = false);
    bool setTrackMidiInput(int track, int source, int channel);

    // Writes the key to the document only. The caller commits, and the host rebuilds the plugin racks.
    bool applySidechainCommand(const sidechain_edit::Edit& edit) { return !busy && sidechain_edit::apply(doc, edit).isEmpty(); }
    bool setInstrumentAuxInput(TrackId destination, InstrumentAuxInput input) {
        const int row = doc.trackSlot(destination, TrackRole::session);
        const int source = doc.trackSlot(input.source, TrackRole::session);
        if (busy || row < 0 || !input.valid() || (input.source && (source < 0 || source == row
            || doc.tracks[source].settings.frozen() || doc.tracks[row].settings.frozen()))) return false;
        auto& stored = doc.tracks[static_cast<std::size_t>(row)].settings.auxInput;
        if (stored == input) return false;
        stored = input;
        commit("Change instrument output routing");
        return true;
    }
    bool applyDeviceCommand(const device_edit::Edit& edit) { return !busy && device_edit::apply(doc, edit).isEmpty(); }
    juce::String setEffectSlotMix(const device_edit::SlotMixTarget& target, float wet) {
        if (busy) return "Wait for the current project operation before changing the effect mix.";
        const auto result = device_edit::applySlotMix(doc, target, wet);
        if (result.isEmpty()) commit("Change effect mix");
        return result;
    }
    // Live side of the macro commands: the document only; the app then sets the mapped plugin parameters.
    bool applyMacroCommand(const macro_edit::Edit& edit) { return !busy && macro_edit::apply(doc, edit).isEmpty(); }
    bool applyPluginPresetCommand(const preset_edit::Prepared& edit);
    bool applyConvolutionResponseCommand(const device_edit::ConvolutionResponseEdit& edit);

    // Message-thread command setters. Only the addressed control changes; the
    // caller commits after the complete command/batch, just like track renaming.
    bool setTrackVolume(int track, double gain);
    bool setTrackSend(int track, int r, double level);
    bool setTrackSendMode(int track, int r, bool preFader);
    bool setTrackPan(int track, double pan);
    bool editTrackStereo(int track, float width, bool invert, const juce::String& gesture = {});
    bool editTrackDelay(int track, float delayMs, const juce::String& gesture = {});   // PARITY-26
    bool editTrackSplitPan(int track, SplitPanSettings splitPan, const juce::String& gesture = {});
    // Session crossfader (T2-05): track A/B assignment and the live blend position, both saved with the project.
    bool editTrackCrossfade(int track, CrossfadeSide side);
    bool editCrossfadePosition(float position, const juce::String& gesture = {});

    bool setTrackMute(int track, bool muted);
    // Live side of SetTrackSound. CommandEngine owns the history entry.
    bool setTrackSound(int track, int preset, bool drumKit);
    // PARITY-15: the track's synth plays a saved user patch on factory base `base` (a factory sound clears it).
    bool setTrackUserPatch(int track, int base, const Patch& patch);
    // MIDI-05: every MIDI clip on the track plays this groove (notes untouched); a clip's own live groove wins.
    bool setTrackGroove(int track, const ClipGroove& groove);
    bool setTrackChordFollow(int track, bool follow);   // REQ-41
    // Live side of SetTrackDrum and SetTrackStrings: the track's drum and string settings, heard from the next block.
    bool setTrackSoundSettings(int track, const DrumSettings& drum, const StringSettings& strings);
    bool setTrackSolo(int track, bool soloed);

    void trackSettingsEdited(int track);

    // Live sides of SetTrackArmed, SetTrackInput and SetTrackMonitor: the engine hears the change at once.
    // CommandEngine owns the history entry.
    bool setTrackArmed(int track, bool armed);
    bool setTrackInput(int track, int input, bool stereo, int recordMode = -1);   // -1 leaves what the track records
    bool setTrackMonitor(int track, int mode);
    bool recordingSetupOpen(int track) const;
    // The loudest input on `track` since the last call (0 when it is neither armed nor monitoring).
    float takeInputLevel(int track) noexcept;

    // Playback --------------------------------------------------------------
    void selectClip(int track, int scene);

    void launchClip(int track, int scene);

    // A Session pad pressed and released (7.4), by the clip's launch mode: trigger and repeat launch on the press, gate
    // also stops the track on the release, toggle stops the track when its clip is the one playing or queued. Mouse
    // clicks and MIDI pads call these instead of launchClip.
    void pressClip(int track, int scene);
    void releaseClip(int track, int scene);
    // Repeat mode: call often while playing (the UI timer does). Each held repeat pad asks for its clip again once per
    // launch period, so it restarts at every boundary for as long as it is held. Returns the launches it asked for.
    int runRepeatingClips();
    // Whether the cell's clip is the one its track plays or has queued.
    bool clipActive(int track, int scene) const;

    // A clip or scene launched from the Session view should be heard at once: while Session clips are what the
    // engine plays (not the Song, not the Channel Rack, not a recording's count-in), a stopped transport starts.
    // Returns whether it started; the launch itself waits for the next Beat/Bar boundary as usual.
    bool startTransportForLaunch();

    void launchScene(int scene);

    void stopAllTracks();

    // Scene follow actions (T2-05): call often while playing (the UI timer does). When the scene playing has a follow
    // action, its next scene (or a stop) is asked for in the last launch window before it is due, so the launch
    // quantization starts it exactly `bars` after the scene began. Launching another scene, or stopping, replaces
    // what is followed. Returns the scene launched, follow::stopAll, or follow::nothing.
    int runFollowActions();
    // Clip follow actions (T2-05): call often while playing, like runFollowActions. For each track playing a clip with
    // a follow action, the clip it names on that track (or a stop) is asked for in the last launch window before it is
    // due. Returns how many launches or stops it asked for.
    int runClipFollowActions();
    // Each Session track's playing clip, as its scene (-1: none): MIDI and audio cells, and rack cells by their clip.
    std::vector<int> playingScenes() const;
    // Launches a cell without selecting it (follow actions launch while the user edits something else).
    void launchCell(int track, int scene);

    // Record to Song (T2-05): while recording, call observePerformance often (the UI timer does) to note what each
    // Session track plays; finishPerformance stops and hands back the takes (CommandEngine's recordPerformanceToSong
    // places them). Recording waits for the Session transport: it begins at the first bar it plays.
    void startPerformance() { performance.begin(); performanceBeat = -1.0; }
    bool performanceRecording() const noexcept { return performance.active(); }
    // Whether the transport has played since recording began (so a stop ends the recording).
    bool performanceHeard() const noexcept { return performanceBeat >= 0.0; }
    void observePerformance();
    std::vector<performance::Take> finishPerformance() { return performance.finish(performanceBeat); }
    // The scene whose follow action is being timed, or -1.
    int followedScene() const noexcept;

    // A launch is transport state, not an edit or a change of the pattern being edited.
    int rackPatternForClip(std::uint64_t clip) const noexcept;
    bool rackPatternInUse(int pattern) const;
    bool canLaunchRackClip(std::uint64_t clip) const;
    bool launchRackClip(std::uint64_t clip, int track = -1);
    bool stopRackClip();

    // Stops one Session track at the next launch boundary; the other tracks keep playing.
    void stopTrack(int track);
    void stopRackOnTrack(int track);

    void publishClip(int track, int scene);

    // Recording ---------------------------------------------------------------
    // What the user is told when a take ends.
    struct RecordingOutcome {
        int track{-1}, scene{-1};
        int notesAdded{};                 // notes now in the clip because of this take
        bool replaced{};                  // the take replaced the clip's earlier notes
        bool refused{};                   // the engine could not start the take
        bool discarded{};                 // the clip changed underneath the take, so nothing was kept
        bool noteLimitReached{};          // the clip is at its note limit
        std::uint64_t droppedEvents{};    // played notes the engine had no room to report
        juce::String error;               // a finished take could not be committed
    };
    struct RecordStart { bool started{}; juce::String reason; };
    std::function<void(const RecordingOutcome&)> onRecordingFinished;

    // Audio loops (T2-05, live looping part 2): records the track's audio input into an empty Session cell for `bars`
    // bars, from the next launch boundary; the clip then plays on as a loop, and once it is full it is saved as a WAV
    // in `folder` and put in the cell, looping, as one Undo step. The track stops at the boundary recording begins on.
    // Stopping the transport (or cancelAudioLoop) before the loop is full keeps nothing.
    static constexpr std::array<int, 5> audioLoopChoices{1, 2, 4, 8, 16};
    struct AudioLoopOutcome { int track{-1}, scene{-1}; bool recorded{}, cancelled{}, overdub{}; int passes{}; juce::File file; juce::String error; };
    RecordStart startAudioLoop(int track, int scene, int bars, const juce::File& folder, double sampleRate, int deviceInputs);
    bool audioLoopActive() const noexcept { return loopCapture != nullptr; }
    bool audioLoopRecording() const noexcept { return loopCapture && loopCapture->state.load() == SessionLoopCapture::recording; }
    void cancelAudioLoop();
    // Overdub (T2-05, live looping part 3): adds one pass of the track's audio input to the looping audio clip the
    // track is playing in this cell, from the next launch boundary, without stopping or restarting it; the new layer
    // is heard from the next pass. Once the pass is done the clip is saved as a WAV in `folder` and replaces the cell's
    // audio as one Undo step. Stopping the transport (or cancelAudioLoop) before the pass is done keeps nothing.
    // With `continuous` (part 4, Overdub until stopped) it layers pass after pass instead, until finishAudioOverdub
    // keeps every layer so far (the last pass perhaps in part) as one Undo step; cancelling or stopping still keeps nothing.
    RecordStart startAudioOverdub(int track, int scene, const juce::File& folder, double sampleRate, int deviceInputs, bool continuous = false);
    bool audioOverdubContinuous() const noexcept { return loopCapture && loopCapture->overdub() && loopCapture->continuous; }
    // Ends an Overdub until stopped and keeps its layers: the input heard up to now is still written (the device latency
    // later), then the loop is saved and committed as for one pass. Before the first boundary it keeps nothing.
    void finishAudioOverdub();
    juce::String audioOverdubRefusal(int track, int scene) const;   // why this cell cannot be overdubbed now, or nothing
    bool audioOverdubActive() const noexcept { return loopCapture && loopCapture->overdub(); }
    // Message-thread timer: finishes a loop the engine has filled, or forgets one it cancelled.
    void pollAudioLoop();
    std::function<void(const AudioLoopOutcome&)> onAudioLoopFinished;
    // Installed by the command adapter (routeAudioLoopRecording): puts the recorded file and clip in the cell, looping,
    // as one Undo step. Returns why not, or nothing.
    std::function<juce::String(int, int, const juce::File&, std::shared_ptr<SessionAudioClip>)> recordAudioLoop;
    // Installed by the command adapter (routeAudioLoopRecording): replaces the cell's audio with the overdubbed clip
    // as one Undo step, while the engine plays it on. Returns why not, or nothing.
    std::function<juce::String(int, int, const juce::File&, std::shared_ptr<SessionAudioClip>)> overdubAudioLoop;
    // While an overdub is committed: publishClip tells the engine this clip already plays (see SessionClipLaunch).
    const SessionAudioClip* seamlessLoop{};
    // Installed by the command adapter. A completed take is one SetClipNotes transaction.
    std::function<juce::String(int, int, const PianoRollPattern&)> recordMidiNotes;

    // Message thread only. Records into the selected clip, which must be empty
    // or hold MIDI. The count-in, metronome and monitoring are done by the
    // engine; the take becomes one undo step when it ends.
    RecordStart startRecording();

    // Loop recording (T2-05, kept for the session): with a length of 1 to 16 bars, a MIDI take into a Session clip
    // ends by itself after that long and the clip plays on. Into an empty clip, the clip's loop becomes that length
    // (saved with the take, as one Undo step); into a clip with notes, the take lasts as many passes of its loop as
    // make up the length. 0 records until stopped, as before.
    static constexpr std::array<int, 5> loopRecordChoices{1, 2, 4, 8, 16};
    void setLoopRecordBars(int bars) noexcept { loopRecordBars = std::find(loopRecordChoices.begin(), loopRecordChoices.end(), bars) != loopRecordChoices.end() ? bars : 0; }
    int loopRecordLength() const noexcept { return loopRecordBars; }

    // Ask the engine to end the take; its notes arrive through pollRecording().
    void stopRecording();

    bool isRecording() const noexcept { return take.active || songTake.active; }
    int recordingTrack() const noexcept { return take.active ? take.track : -1; }
    int recordingScene() const noexcept { return take.active ? take.scene : -1; }

    // Drops a take without keeping it (the document is being replaced).
    void abandonRecording();

    // Message-thread timer: turns what the engine captured into notes, lets the
    // looping clip play back what has been recorded so far, and finishes the take.
    void pollRecording();

    // Song-view takes -----------------------------------------------------------
    // What the user is told when a take ends.
    struct SongTakeOutcome {
        int placed{};                // takes now on the timeline
        int recorded{};              // tracks that captured audio
        bool refused{}, abandoned{};
        int ended{};                 // SongTakeCapture::Ended
        int passes{};                // loop passes recorded (0 or 1: not a loop recording)
        std::vector<juce::File> kept; // files of the takes that could not be placed (abandoned, or failed to load)
        juce::String problems;       // disk or loading problems
        // REQ-01: what the tracks that record notes got.
        int noteTracks{};            // tracks that asked to record notes
        int notes{};                 // notes now on the timeline
        bool noteLimitReached{};
        std::uint64_t droppedEvents{};
    };
    std::function<void(const SongTakeOutcome&)> onSongTakeFinished;

    // Message thread only. Records every armed track while the song plays: notes on the tracks for which
    // recordsSongNotes is true, and audio into a new WAV in `folder` on the others whose input the device has
    // (`deviceInputs` enabled channels). The engine counts in and starts the song, and with punch on records
    // audio only in the loop range. The take is placed as one undo step when it ends (a note take longer
    // than one clip holds adds a step for each further 16 bars).
    RecordStart startSongTake(const juce::File& folder, double sampleRate, int deviceInputs);
    bool isSongTakeActive() const noexcept { return songTake.active; }
    // The tracks recording audio and the tracks recording notes, for the view.
    std::vector<int> songTakeTracks() const;
    std::vector<int> songNoteTracks() const;
    // Whether an armed track records notes on the Song rather than audio. Every track has a built-in instrument,
    // so this goes by how the track is set up and what is on it.
    bool recordsSongNotes(int track, int deviceInputs) const;

    // Live side of SetRecordSettings. CommandEngine owns the history entry.
    bool applyRecordSettings(const RecordSettings& settings);
    // REQ-24: live side of SetFileNaming (the document only; the next file made reads it).
    bool applyFileNaming(const FileNaming& naming) { if (doc.fileNaming == naming) return false; doc.fileNaming = naming; return true; }
    // The values naming patterns are filled from.
    file_naming::Values namingValues() const {
        file_naming::Values v;
        v.project = projectFile == juce::File{} ? juce::String("Untitled") : projectFile.getFileNameWithoutExtension();
        v.bpm = doc.bpm;
        return v;
    }
    // P0-04: live side of SetExportSettings (the document only; an export reads it when it starts).
    bool applyExportSettings(const ExportFileSettings& settings);
    // T2-03: live side of SetMasteringSettings (the document only; the app shows it and reads the reference).
    bool applyMasteringSettings(const mastering::Settings& settings);
    bool applyScoringSettings(const scoring::Settings& settings);   // PARITY-43: the live side of SetScoringSettings
    // P0 WS-2: the document side of SetSyncSource; the app switches the live clock.
    bool applySyncSettings(const SyncSettings& settings);
    bool applyTrackFolders(const TrackFolders& folders);
    // P0 WS-3: the project's MIDI controller mappings (the engine follows through ControllerDispatcher::sync).
    bool applyControllerMappings(std::vector<controller_map::Mapping> table);

    // Republish only when the clip is playing or queued, so content changes
    // are heard without launching anything new.
    // Republishes every other cell that shares this cell's content, where it is playing or queued.
    void republishLinked(int track, int scene);

    // ---- linked clips (T1-03): Session cells that share one clip's content ----------------------
    bool applyRackCommand(const rack_command::Edit& edit);
    // Copy remembers a cell's clip. Paste puts an independent copy of it in a cell; Paste linked puts a
    // clip that shares its content (an edit of either is an edit of both). Make unique gives a linked
    // cell its own copy again. Each is one undo step; a pasted cell's old content is replaced, not edited.
    bool copyCell(int track, int scene);
    bool hasCopiedCell() const noexcept { return copiedContent.has_value(); }
    bool canPasteLinked() const { return copiedCell && doc.library.clip(copiedCell) != nullptr; }
    clipboard_clip::Clipboard clipClipboard() const { return {copiedCell, copiedContent}; }
    bool applyClipboardClipCommand(const clipboard_clip::Edit& edit, const clipboard_clip::Clipboard& clipboard);
    // Non-committing command boundary. Only the addressed live cell is
    // republished; queued launches, transport and unrelated voices keep running.
    bool canEditMidiClips() const { return !busy && !isRecording() && engine.recording.phase.load()==RecordControls::idle; }
    bool applyMidiClipCommand(const midi_clip::Edit& edit);
    bool applyDuplicateClipCommand(const session_clip::Duplicate& edit);
    bool applyMoveClipCommand(const session_clip::Move& edit);
    // Validated noncommitting adapter for the named command. Publish only a
    // changed cell; unrelated voices, launches and transport keep running.
    bool applyDeleteClipCommand(int track, int scene);
    // Whether a Song placement shares what it plays with something else: another placement of the same
    // cell or placement clip, or a linked cell.
    bool placementShared(std::uint32_t regionId) const { return song_placement::shared(doc, regionId); }
    // Live side of MakeSongClipUnique (see SongPlacementEdit.h). CommandEngine owns the history entry.
    bool applyMakePlacementUnique(std::uint32_t regionId);
    void republishIfLive(int track, int scene);

    // Edits -----------------------------------------------------------------
    // Live side of SetStepOn, SetStepPitch and SetStepVelocity. CommandEngine owns the history entry.
    bool setStepOn(int step, bool on);
    bool setStepPitch(int step, int pitch);
    bool setStepVelocity(int step, int velocity);
    bool hasWarpedAudio() const;
    bool hasCachedWarpAudio() const;
    // Warped audio is prepared for one tempo, so nothing may change it while a take is being captured.
    bool tempoLocked() const;
    // Why the project's state, as opposed to the edit's arguments, refuses a tempo or time signature command.
    juce::String tempoEditRefusal(const tempo_edit::Edit& e) const;
    // Why the project's state, as opposed to the edit's arguments, refuses a Song marker, loop or length command.
    // Markers never change playback; the loop and the length do, so they wait like the tempo while warped audio records.
    juce::String songEditRefusal(const song_edit::Edit& e) const;
    // Why the project's state refuses a Song clip command: while warped audio records, nothing that plays may change.
    // The take list is the recorder's while it records, so comping and forgetting takes wait for it.
    juce::String songClipRefusal(const song_clip::Edit& e) const;
    // Why the project's state refuses an automation lane command: automation plays, so like the loop it waits while
    // warped audio records.
    juce::String automationRefusal(const automation_edit::Edit& e) const;
    // Live side of the automation lane commands. CommandEngine owns the history entry, and its commit plays the result.
    bool applyAutomationCommand(const automation_edit::Edit& e);
    // T1-07: linked automation stamps (the document only; playback reads the lane points it wrote).
    juce::String linkedAutomationRefusal(const automation_link::Edit& e) const;
    bool applyLinkedAutomation(const automation_link::Edit& e);
    // Live side of the Song clip commands. CommandEngine owns the history entry, and its commit plays the result.
    bool applySongClipCommand(const song_clip::Edit& e);
    // Live side of the Song marker and loop commands. CommandEngine owns the history entry, and its commit plays the new loop.
    bool applySongCommand(const song_edit::Edit& e);
    // Live side of the tempo and time signature commands. CommandEngine owns the history entry.
    bool applyTempoCommand(const tempo_edit::Edit& e);
    // While the tempo control is dragged the engine follows it and the project does not change.
    // The drag ends in SetTempo, so frozen tracks are unfrozen and the Undo step made only then.
    void auditionTempo(double bpm);
    // Back to the project's tempo, and transport released if a drag returned to its start.
    void endTempoAudition();
    // The song's tempo map: its tempo changes after the project tempo.
    timeline::TempoMap songTempo() const noexcept { return {doc.timeline.tempoChanges, static_cast<double>(doc.bpm)}; }
    // Live side of SetLivePreset and SetLaunchQuantization. CommandEngine owns the history entry.
    bool setLivePreset(int preset);
    // Live side of SetLiveUserPatch: a saved user patch for the live keyboard and step synth (PARITY-15).
    bool setLiveUserPatch(int base, const Patch& patch);
    // Live side of SetLiveDrum and SetLiveStrings: the live synth's drum and string settings, heard from the next block.
    bool setLiveSoundSettings(const DrumSettings& drum, const StringSettings& strings);
    bool setLaunchQuantization(int steps);

    // Startup only, before markAsNewBaseline: gives an empty Session cell the notes a new project starts with. It is
    // not an edit and records no history; every user edit of a clip's notes is SetClipNotes. Refuses a cell that
    // already holds anything, so it cannot replace content.
    bool initializeStartupClip(int track, int scene, const PianoRollPattern& pattern);

    // Why the project's state refuses a clip notes command: the take recording into a clip owns it until it ends.
    juce::String clipNotesRefusal(const clip_notes::Edit& e) const;
    // Live side of SetClipNotes and SetPlacementClipNotes. CommandEngine owns the history entry. A Session clip that is
    // not playing is queued to launch, so an edit is heard straight away; Song clips playing a placement clip follow it.
    bool applyClipNotesCommand(const clip_notes::Edit& e);
    // The track whose Song regions play placement clip `clip` (-1 when none does).
    int placementTrack(std::uint64_t clip) const;

    void prepareSessionAudioPitch(int track, int scene, SessionClipPitch settings);
    bool applyClipAudioLoopCommand(int track, int scene, bool loop);   // T2-05: SetClipAudioLoop
    bool applyClipFollowCommand(int track, int scene, const SceneFollow& follow) { return !busy && canEditMidiClips() && doc.setClipFollow(track, scene, follow); }
    bool applyClipLaunchCommand(int track, int scene, const ClipLaunch& launch) { return !busy && canEditMidiClips() && doc.setClipLaunch(track, scene, launch); }
    bool applyRemoveClipAudioCommand(int track, int scene);

    // Files -----------------------------------------------------------------
    // done(true) once the project is safely on disk; done(false) if the user
    // cancelled or the save failed.
    void save(std::function<void(bool)> done = {});

    void chooseSavePath(bool portable, std::function<void(bool)> done = {});

    void chooseProjectToOpen();

    void chooseAudioFile(std::function<void(const juce::File&)> chosen);

    void writeProject(juce::File file, bool portable, std::function<void(bool)> done = {});

    void openProject(const juce::File& file, bool recovered = false);

    // Session audio arrives through command::ImportClipAudio: capture the
    // destination, decode off the message thread, then run the command on the result.
    std::optional<session_audio_import::Plan> prepareAudioImport(const juce::File& file,int track,int scene,bool emptyOnly=false) const;
    // The command's live half: no history entry, and refused before any live change.
    bool applyImportAudioCommand(const session_audio_import::Prepared& prepared);
    void decodeAudioImport(session_audio_import::Plan plan,std::function<void(const session_audio_import::Prepared&)> done);
    // What the person sees once the command has run or been refused.
    void audioImportFinished(const session_audio_import::Prepared& prepared,const juce::String& refused);
    void reportAudioImportRefusal(const juce::String& why,const juce::File& file) { importStatus(why,file.getFullPathName()); }

    // Browser import captures the destination before decoding. Busy state prevents
    // structural edits while the worker runs; recheck the destination before install.
    bool canImportBrowserSample(int track, int scene, bool song) const;
    // A sample bound for the Song (command::importSampleToSong): decodes the file off the message thread and hands
    // the audio to `done`, which runs ImportSongAudio. A sample for a Session cell takes command::importSampleToCell.
    // REQ-03: writes the clip's channels to two mono WAVs in `folder` on a worker, then adds two tracks in one Undo step.
    void splitStereoClip(std::uint32_t region, const juce::File& folder, std::function<void(const juce::String&)> done);
    // PARITY-35: `separate` runs on a worker, writes the four stem WAVs of `source` (Drums, Bass, Other, Vocals) and
    // returns them, or says why not (an empty reason means it was cancelled). They go on four new tracks in one Undo step.
    struct StemFiles { std::array<juce::File, 4> files; juce::String error; bool cancelled{}; };
    void separateStemsClip(std::uint32_t region, std::function<StemFiles(const juce::File& source)> separate,
                           std::function<void(const juce::String&)> done);
    void decodeSongSample(const juce::File& file, int track, std::function<void(std::shared_ptr<SessionAudioClip>)> done);
    // Live side of ImportSongAudio. CommandEngine owns the history entry.
    bool applySongAudioImport(const song_audio_import::Request& request);
    // What the import said: the refusal, or that the sample is on the Song.
    void songSampleImported(const juce::File& file, const juce::String& error);

    std::shared_ptr<ArrangementPlayback> captureArrangement() const;
    // What the engine currently holds. Commits that do not touch the song (mixer,
    // tempo, names, plugin state) must not rebuild, validate and re-send a snapshot.
    // Shared pointers keep every compared clip alive, so an address can never be
    // reused by a different clip while it is being compared.
    struct PublishedSong {
        bool known{};
        double bpm{};
        alien::timeline::Timeline timeline;
        int tracks{}, scenes{};
        std::vector<std::shared_ptr<const PianoRollPattern>> patterns;
        std::vector<std::shared_ptr<const SessionAudioClip>> audio;
        std::vector<std::shared_ptr<const PianoRollPattern>> placements;   // by doc.placementClips()
        std::vector<automation::MacroPlayback> macros;   // a macro mapping change republishes the Song
        std::vector<automation::ChannelPlayback> channelLanes;   // and a channel moving row
        std::vector<automation::MacroLfoPlayback> lfos;   // so does a macro LFO change
        std::vector<chord_follow::Written> follow;   // REQ-41: by track; chord edits republish while a track follows
    };
    bool songDiffersFromPublished() const;
    bool auditionActive{};
    void rememberPublishedSong();
    void publishArrangement();
    // Finds transients in a warped clip's audio in the background. `found` gets the new marker list on the
    // message thread (the caller runs SetSongClipWarp with it); nothing is edited here.
    using WarpFound=std::function<void(std::uint32_t,std::vector<timeline::WarpMarker>)>;
    void detectRegionTransients(std::uint32_t id,WarpFound found);
    bool retryWarpPreparation() { if (busy) return false; published.known=false; publishArrangement(); return true; }
    bool cancelWarpPreparation() { if (!warpWorkActive) return false; warpCancelled.store(true); status("Cancelling warp preparation...",{}); return true; }
    // The two markers that fit an unwarped audio clip's source, from where it starts playing to the file's end,
    // to the clip; none when it has no audio left to fit. SetSongClipWarp with them turns warp on.
    std::optional<std::vector<timeline::WarpMarker>> fittedWarp(std::uint32_t id) const;
    // The Arrangement timeline ------------------------------------------------------
    const alien::timeline::Timeline& timeline() const noexcept { return doc.timeline; }

    // How long a clip or pattern naturally lasts on the timeline, in ticks: its loop
    // for MIDI and rack patterns, its running time at the current tempo for audio
    // (rounded up to a sixteenth so it ends on the grid).
    std::int64_t naturalLength(int row, int source, std::int64_t start = 0) const;
    // Live side of NewSongClip (see SongPlacementEdit.h): a new, empty MIDI clip for a track on the timeline, in a free
    // Session cell of that track, which is selected. CommandEngine owns the history entry.
    bool applyNewSongClip(int row, std::int64_t start, std::uint32_t* idOut = nullptr);
    bool applyHarmonicMidiCommand(const song_placement::HarmonicMidi& edit);
    // Prepared, noncommitting live side. CommandEngine owns validation/history.
    bool applyRecordedTakesCommand(const recorded_take::Prepared& prepared);
    // Installed by the command adapter. No direct installation/commit fallback.
    std::function<juce::String(const recorded_take::Prepared&)> recordAudioTakes;
    bool isTrackFrozen(int track) const noexcept;
    bool anyFrozenTrack() const noexcept;
    std::int64_t freezeEndTick(int track) const noexcept { return freeze_edit::endTick(doc, track); }
    juce::String freezeRefusal(int track) const;

    bool applyFreezeTrackCommand(const freeze_edit::Install& edit);
    // Live side of UnfreezeTrack (the Song track menu's Unfreeze). CommandEngine owns the history entry.
    bool applyUnfreezeCommand(int track);
    bool applyFlattenCommand(int track);

    DrumSliceTarget drumSliceTarget(int track, int pad) const;
    // Drum pad edits (see DrumPadEdit.h) -------------------------------------
    // A sample cannot be sliced during a take, or while the last one is still finishing.
    bool drumSliceOpen() const { return projectScaleOpen(); }
    // Live side of the drum pad commands. CommandEngine owns the history entry.
    bool applyDrumPadCommand(const drum_pad::Edit& e);
    // Set by the app (command::routeDrumPadEdits) so the edits below run as commands. Returns why not, or nothing.
    std::function<juce::String(const drum_pad::Edit&, const juce::String&)> drumPadCommands;
    std::function<juce::String(const std::vector<drum_pad::Edit>&, const juce::String&)> drumKitCommands;   // the same, one batch
    // Prepared edits must use the command engine for validation, publication and history.
    juce::String commitDrumPad(const drum_pad::Edit& e, const juce::String& label);
    // The track a deferred drum pad action was aimed at, if the project, the track and the pad's sample are still
    // the ones it saw; -1 otherwise.
    int drumTargetTrack(const DrumSliceTarget& target) const;
    bool editDrumSlice(const DrumSliceTarget& target, DrumSlice range);
    bool autoSliceDrum(const DrumSliceTarget& target);
    bool sliceDrum(int track, int pad);
    bool canSliceSessionAudio(int track, int scene) const;
    // What the person sees once a Session clip has become a kit (SliceClipToDrumPads).
    void sessionAudioSliced();
    // The same edit as its own undo step, for callers that are not a view (the Session view runs the command).
    bool sliceSessionAudio(int track, int scene);

private:
    static bool canSliceDrumSource(const std::shared_ptr<const SessionAudioClip>& audio, const juce::String& path);
public:
    void loadDrum(const juce::File& file, int track, int pad);
    // Pads 1 to 16 of the track take factory kit `kit` (drum_kits::kits) from the Starter Pack at `root`, as one Undo step.
    void loadDrumKit(int kit, int track, const juce::File& root);
    // Channel Rack ------------------------------------------------------------
    const rack::Project& channelRack() const noexcept { return doc.channelRack; }
    // Sample assets for a render on another thread (null for synth channels, silent channels or missing files).
    // Synth presets travel in the rack snapshot. Loaded files in `keepAlive` must outlive the render.
    std::array<const SessionAudioClip*, rack::maxChannels> rackClipsForExport(std::vector<std::shared_ptr<const SessionAudioClip>>& keepAlive) const;

    // Live side of the rack channel commands. CommandEngine owns the history entry.
    // Why the loaded audio refuses slicing a channel: the file must be decoded here, and the slices inside it.
    juce::String rackSliceRefusal(const rack_channel::Edit& e) const;
    // Finds the attacks in a sample channel's audio (its slice, when it plays one) on a worker, then hands `found`
    // the slices' edges in the file's frames, ready for SliceRackChannel (T2-01). As many slices as the rack has room
    // for, 16 at most. Nothing is handed over when there are no useful attacks, or when the project, the channel or
    // the recording state changed meanwhile; the status line says which.
    // `addsChannels` false is for slices that stay on the channel's keys: sixteen at most, whatever room the rack has.
    bool findRackAttacks(int channel, std::function<void(const std::vector<std::int64_t>&)> found, bool addsChannels = true);
    // Measures a sample channel's pitch and harmonics at `position` (0-1) on a worker (T2-01 resynthesis); `found` runs
    // later on the message thread with what was found, if the channel is still what was measured and a pitch was.
    bool measureRackResynthesis(int channel, double position, std::function<void(const resynthesis::Analysis&)> found);
    bool applyRackChannelCommand(const rack_channel::Edit& e);
    // Live side of the rack step and pattern commands. CommandEngine owns the history entry.
    bool applyRackPatternCommand(const rack_pattern::Edit& e);
    // Live side of LoadRackSample. The file's decoded audio becomes available as the channel starts naming it.
    juce::String sharedRackSampleRefusal(const juce::String& path, const std::shared_ptr<const SessionAudioClip>& clip) const;
    bool applyRackSampleCommand(const rack_channel::Edit& e, const std::shared_ptr<const SessionAudioClip>& clip, bool share = false);
    // Live side of LoadRackMultisample (T2-01): `clips` are the decoded `e.files`, in the same order.
    bool applyRackMultisampleCommand(const rack_channel::Edit& e, const std::vector<std::shared_ptr<const SessionAudioClip>>& clips, bool share = false);
    // A new decode of a file the channel already names: no edit and no Undo step, but it is what plays from now on.
    bool replaceRackSampleAudio(const std::string& path, const std::shared_ptr<SessionAudioClip>& clip);
    // After a commit: the host rebuilds if which channel holds which plugin has changed.
    void rackChannelsCommitted() { notifyRackPlugins(); }
    // The owner hosts the rack's plugin instruments: told when which channel holds which one has changed
    // (a plugin chosen or replaced, a channel added, removed, moved or duplicated, undo and redo).
    std::function<void()> onRackPluginsChanged;
    // Keeps each rack plugin instrument's current state (from the host, by instance). Like capturing a track's
    // plugins before a save, it is not an undo step of its own.
    void setRackPluginStates(const std::vector<std::pair<std::uint64_t, juce::String>>& states);
    // The rack's plugin instruments in channel order (an empty state where a channel has none).
    std::vector<PluginState> rackPlugins() const;
    bool selectRackPattern(int index);
    // Resizes the Channel Rack's name column (clamped). Like choosing a pattern it is saved with the project but is
    // not an undo step, and the engine does not need to hear about it.
    bool setRackNameColumnWidth(int width) { return doc.channelRack.setNameColumnWidth(width); }
    // Sounds a channel now, whatever the transport is doing (clicking its name).
    void previewRackChannel(int channel, float velocity = 1.0f, int pitch = 0, bool held = false);
    // Rack samples arrive through command::loadRackSample: decode off the message
    // thread, then run LoadRackSample on the result. The project is busy until then.
    void decodeRackSample(const juce::File& file, std::function<void(const AudioClipImportResult&)> done);
    // The same for several files, in order, on one worker job (a multisample).
    void decodeRackSamples(std::vector<juce::File> files, std::function<void(const std::vector<AudioClipImportResult>&)> done);
    // What the person sees once the command has run or been refused.
    void rackSampleFinished(const juce::File& file, const juce::String& refused);
    // True when the channel names a file that is not loaded (moved or deleted).
    // The decoded audio a rack channel plays (its slice of a file, for a sliced channel), or null.
    const SessionAudioClip* rackChannelAudio(int channel) const;
    // How many frames the loaded rack file at `path` has, or 0 when it is not loaded (the key zone editor's range check).
    std::int64_t rackFileFrames(const std::string& path) const {
        const auto found = rackAudio.find(path);
        return found != rackAudio.end() && found->second != nullptr ? static_cast<std::int64_t>(found->second->frames) : 0;
    }
    bool rackChannelOffline(int channel) const;
    // The SoundFont a channel plays (T2-02), or null when it plays anything else or its file is not loaded.
    std::shared_ptr<const sf2::File> rackSoundFont(const rack::ChannelInfo& info) const {
        const auto found = info.isFile() ? rackAudio.find(info.sample) : rackAudio.end();   // the file itself: a preset it lacks still shows the picker
        return found != rackAudio.end() ? found->second->soundFont : nullptr;
    }

    std::size_t availableAudioBytes() const noexcept { return maxSessionAudioBytes - retainedBytes; }

    // Audio the project refers to that is not loaded (see MissingMedia), clips
    // first in scene order, then drum pads.
    std::vector<MissingMedia> missingMedia() const;

    struct RelinkTarget {
        MissingMedia item;
        std::uint32_t trackId{}, sceneId{};
        library::ClipId cell;
        RelinkedAudio found;
        SessionClipPitch pitch;
        std::shared_ptr<const SessionPitchRender> pitchRender;
    };
    struct PreparedRelink {
        std::uint32_t scope{};
        juce::File folder;
        std::vector<RelinkTarget> targets;
        bool truncated{};
    };
    using RelinkCompletion = std::function<void(std::shared_ptr<const PreparedRelink>)>;

    // Looks for every missing file by name inside `folder` and its subfolders,
    // loads what it finds off the message thread, and installs it all as one
    // undoable step. Files that are not found stay offline and keep their saved
    // reference, so nothing is lost by trying.
    void relinkMissingAudio(const juce::File& folder, RelinkCompletion complete);

private:
    // The sound a channel plays: a built-in drum sound (generated once and kept
    // for the life of the program), a loaded file, or nothing (silent or offline).
    const SessionAudioClip* rackClip(const rack::ChannelInfo& info) const { return rackAsset(info).get(); }
    // The same, owned. A sliced channel plays a view of its file's decoded audio (T2-01): the views are kept while the
    // open project's samples are (an open lets go of the rest once the engine has, D14), and shared by every channel playing that slice. A slice
    // past the end of its file, or of audio that is streamed, plays nothing.
    // A channel with key zones (T2-01) plays a key map: a clip with no audio of its own that names the slice for each
    // key. Maps are kept like the slice views, one for each file, range and set of zones. A zone may play a file of its
    // own (a multisample, format 39); a zone whose file is not loaded is left out, so the rest still play.
    std::shared_ptr<const SessionAudioClip> rackAsset(const rack::ChannelInfo& info) const;
    // The audio a channel's sample gives before any key zones: the whole file, or the channel's slice of it.
    std::shared_ptr<const SessionAudioClip> rackRangeAsset(const rack::ChannelInfo& info) const;
    void notifyRackPlugins();
    std::uint64_t notifiedRackPlugins{1469598103934665603ull};
    // Hands the engine the rack and sound for each channel only when they changed.
    void pushRackToEngine();
    bool retain(const std::shared_ptr<const SessionAudioClip>& clip);
    std::shared_ptr<const SessionAudioClip> stretchedPad(const std::shared_ptr<const SessionAudioClip>& input, const DrumPadSettings& sound);
    drum_stretch::Cache stretchedPads;
    juce::String commitStereoSplit(const stereo_split::Request& request);
    juce::String commitStemTracks(const stem_tracks::Request& request);
    // T1-04 D5. Opening a project used to keep the audio of the one it replaced for the controller's
    // lifetime, so every open over an open project grew memory until maxSessionAudioBytes refused the next.
    // Called once the new project, its history and its published Song are in place: a clip that only
    // `retained` still owns belongs to nothing that could hand it out again (not the document, history,
    // clipboard, rack caches or a running job), so the engine's raw pointers are the only other way to reach
    // it. Those clips are set aside until the engine confirms it has let go. Anything else stays, as before.
    //
    // D14: `dropped` holds what the rack caches let go of (forgetUnusedRackAudio): slice views, key maps and
    // decoded files the new project does not use. A clip is set aside when every reference to it comes from
    // `retained`, `dropped` or another clip being set aside (a slice view's source, a key map's zones), so a
    // chain of views and maps goes together with the file under it. A dropped clip something else still
    // owns simply loses the cache's reference, once the engine has let go.
    struct ReplacedAudio { std::vector<std::shared_ptr<const SessionAudioClip>> clips; std::size_t bytes{}; };
    ReplacedAudio setAsideRetainedAudio(std::vector<std::shared_ptr<const SessionAudioClip>> dropped = {});
    // T1-04 D14. Message thread, when a project replaces the open one (after the new one is published and its
    // history reset): the Channel Rack caches keep only what the new project's channels use. Decoded rack
    // files, slice views and key maps used to be kept for the controller's lifetime, so each project opened
    // with different rack samples left the last one's decoded audio behind, counted against
    // maxSessionAudioBytes. Answers what the caches let go of, for setAsideRetainedAudio.
    //
    // D17: also run by the stopped-transport sweep (releaseUnreachableAudio), with `used` holding every file a
    // channel names in an undo or redo step, so a file the channel was switched away from stays while undo can
    // bring it back and goes once that step is gone.
    static void addRackFiles(const rack::Project& rackProject, std::set<std::string>& files);
    std::vector<std::shared_ptr<const SessionAudioClip>> forgetUnusedRackAudio(std::set<std::string> used = {});
    // Message thread, after the new project has been published to the engine: asks the callback to let go.
    void awaitAudioRelease(ReplacedAudio replaced);
public:
    // Message thread (the app's timer calls it): says in the status bar how many Channel Rack hits (T1-04 D10)
    // and track-instrument MIDI events (D11) the engine has not been able to play since the last report, at most
    // once a second so a long run of them does not flood it. Returns whether it reported.
    bool reportDroppedNotes(std::uint32_t nowMs = juce::Time::getMillisecondCounter());
    // Message thread (the app's timer calls it): says in the status bar which tracks' streamed audio dropped out or
    // could not be read since the last report (T1-04 D12), at most once a second. Returns whether it reported.
    bool reportStreamProblems(std::uint32_t nowMs = juce::Time::getMillisecondCounter());
    // Message thread (the app's timer calls it). Frees the audio of replaced projects once the engine has
    // answered the request made after the last of them; until then (or with no device running) it waits.
    // Returns the bytes freed.
    std::size_t releaseReplacedAudio();
    // Audio of replaced projects still waiting for the engine (T1-04 D5).
    std::size_t replacedAudioBytes() const noexcept { return replacedBytes; }
    // T1-04 D16. Message thread (the app's timer calls it). D5 frees audio only when a project replaces the open
    // one, so within a session every clip ever loaded stayed counted against maxSessionAudioBytes: a replaced
    // sample after its redo step was overwritten, a freeze render after Unfreeze and a new edit, a recording
    // take that was undone and replaced, audio whose undo step fell off the 200-step history. At most once a
    // second, while the transport is stopped and nothing is loading, recording or warping, the clips nothing
    // but `retained` can reach (not the document, history, clipboard, rack caches, a Song snapshot or a running
    // job) are set aside; the engine is asked to let go (editedAudioRequest), and the next call after it
    // answers frees them. Returns the bytes freed.
    std::size_t releaseUnreachableAudio(std::uint32_t nowMs = juce::Time::getMillisecondCounter());
    // Audio an edit left unreachable, waiting for the engine (T1-04 D16).
    std::size_t unreachableAudioBytes() const noexcept { return unreachableBytes; }
private:
    void registerStream(const std::shared_ptr<SessionAudioClip>& clip);
public:
    struct RelinkPlan {
        explicit RelinkPlan(const ProjectDocument& document) : after(document) {}
        ProjectDocument after;
        juce::String error;
        juce::StringArray stillOffline;
        std::vector<std::shared_ptr<const SessionAudioClip>> sources, drumViews, parkedRenders;
        std::map<std::string, std::shared_ptr<const SessionAudioClip>> rackAssets;
        std::vector<std::pair<int, int>> cells;
        int relinked{};
        bool memoryFull{};
    };

    RelinkPlan planRelink(const PreparedRelink& prepared) const;

    void installRelink(RelinkPlan& plan);

    void reportRelink(const PreparedRelink& prepared, const RelinkPlan& plan);

private:
    static juce::String describeOffline(const std::vector<MissingMedia>& missing);

    struct LoadResult {
        SessionProjectData project;
        std::vector<std::shared_ptr<SessionAudioClip>> audio; // [scene * tracks + track]
        std::map<std::size_t, std::shared_ptr<const SessionPitchRender>> pitchRenders;
        std::vector<std::array<std::shared_ptr<const SessionAudioClip>, drumPadCount>> drums;
        std::vector<std::pair<std::string, std::shared_ptr<SessionAudioClip>>> rackClips; // by resolved path
        struct ParkedAudio { std::shared_ptr<SessionAudioClip> audio; std::shared_ptr<const SessionPitchRender> render; };
        std::map<std::pair<std::size_t, std::size_t>, ParkedAudio> parkedAudio;
        // One owner per resolved Session source across the grid and parked playlists.
        std::vector<std::shared_ptr<SessionAudioClip>> sessionSources;
        std::size_t decodedBytes{};
        std::vector<MissingMedia> missing; // referenced audio that could not be loaded; the project still opens
        juce::String error;
        bool imported{};                // REQ-30: from another DAW's file, so it opens unsaved
        juce::StringArray importNotes;  // what did not come across
    };

    static juce::String ui8(const char* bytes) { return juce::String(juce::CharPointer_UTF8(bytes)); }
    static bool validStep(int step) noexcept { return step >= 0 && step < 16; }

    // Worker thread.
    static LoadResult loadProjectFile(const juce::File& file, bool shared);
    static void loadProjectMedia(const juce::File& file, LoadResult& result);
public:
    // REQ-08: another project, loaded off the message thread with its audio, to import tracks from. `done` gets
    // nullptr and the reason when it cannot be read. `notes` of the import are those project_import::apply gives.
    using ImportSourceReady = std::function<void(std::shared_ptr<const project_import::Request>, const juce::String& error)>;
    void chooseProjectToImportFrom(ImportSourceReady done);
    void loadImportSource(const juce::File& file, ImportSourceReady done);
    bool applyImportTracksCommand(const project_import::Request& request);
    // REQ-30: another DAW's project, opened as a new unsaved session. `known` are the scanned plugins to match against.
    // onImportReport then gets what did not come across (empty: everything did).
    void chooseForeignProject(juce::Array<juce::PluginDescription> known);
    void openForeignProject(const juce::File& file, juce::Array<juce::PluginDescription> known);
    std::function<void(const juce::File&, const juce::StringArray& notes)> onImportReport;
    // REQ-30: the session as a save would write it, then written as another DAW's project on a worker.
    // `snapshot` says why in the status line when it cannot; `done` gets what was left out, or the error.
    bool snapshotSession(SessionProjectData& out);
    void writeForeignProject(const juce::File& file, SessionProjectData data, foreign_export::PluginIdentities plugins,
                             std::function<void(const juce::StringArray& notes, const juce::String& error)> done);
private:

    void beginProjectOpen(const juce::File& file, bool recovered, bool shared);
    void finishLoad(const juce::File& file, const LoadResult& result, bool recovered, bool shared);

    // Apply an undo/redo state and bring the engine in line with it.
    void restore(const ProjectDocument& state, const DocumentHistory::Step& step);

    // Human-readable cause when the document cannot be serialised.
    static juce::String describeInvalidSession(const ProjectDocument& d);

    void historyChanged() { if (onHistoryChanged) onHistoryChanged(); }

    // Change notifications: the listeners, and the selection as they were last told it.
    ProjectChanges changes;
    std::uint64_t changeCount{};
    struct ToldSelection { int track{-1}, scene{-1}, pattern{-1}; bool operator==(const ToldSelection&) const = default; } toldSelection;
    ChangeSet takeMovedSelection();

    // Recording helpers -----------------------------------------------------
    // Makes the target clip the one looping on its track. Overdub leaves a clip
    // that is already playing untouched; replace plays it silent so only the
    // new notes are heard while recording.
    void prepareClipForTake(int track, int scene, bool replace);

    // Make the engine play what the document holds for this clip.
    void syncLiveClip(int track, int scene);

    // The clip loops with everything recorded so far, so a take can be heard
    // layering up while it is made.
    void previewTake();

    void finishTake();

    // T1-04 D7: prepares the engine's slots for `tracks` tracks before an edit or open commits them. When
    // memory runs out it says so and answers false; the caller then changes nothing.
    bool prepareEngineTracks(int tracks, const juce::String& action);

    bool prepareRackChannels(int channels, const juce::String& action);

    void publishStop(std::size_t track);

    void stopEverySlot();

    void setBusy(bool b) { busy = b; if (onBusyChanged) onBusyChanged(b); }
    void status(const juce::String& text, const juce::String& tip) { if (onProjectStatus) onProjectStatus(text, tip); }
    void importStatus(const juce::String& text, const juce::String& tip) { if (onImportStatus) onImportStatus(text, tip); }

    struct Take {
        bool active{}, replace{}, refused{}, cancelled{};
        int track{-1}, scene{-1};
        std::uint32_t id{};
        std::uint64_t droppedAtStart{};
        std::size_t previewedNotes{};
        int fixedSteps{};   // loop recording into an empty clip: its loop for the take, in steps (0: the clip's own)
        RecordingAssembler assembler;
        recorded_take::Target target;
    };
    int loopRecordBars{};
    // The clip as the take records over it: its notes, with the loop recording length when it sets one.
    PianoRollPattern takeBase() const {
        auto base = doc.clip(take.track, take.scene).notes();
        if (take.fixedSteps > 0) {
            base.loopSteps = take.fixedSteps;
            const auto length = static_cast<std::int64_t>(base.loopSteps) * PianoRollPattern::ticksPerStep;
            base.velocityEnvelope.trim(length); base.ccEnvelope.trim(length);
        }
        return base;
    }
    Take take;
    struct SongTake {
        bool active{}, abandoned{};
        std::uint32_t id{};
        recorded_take::Target target;
        std::vector<std::pair<int, std::shared_ptr<DiskRecording>>> recordings; // track, its take
        double sampleRate{44100.0};
        double bpm{120.0}; int offsetMs{};
        std::array<double, maxSessionTracks> internalLatency = [] { std::array<double, maxSessionTracks> a{}; a.fill(-1.0); return a; }();   // samples an internal source is late by; -1: a hardware input
        std::vector<timeline::TempoChange> tempoChanges;   // the song's tempo map when the take began
        bool punch{};
        std::int64_t punchIn{}, punchOut{};
        std::int64_t loopStart{}, loopEnd{};   // where each pass of a loop recording begins and ends
        std::vector<std::pair<int, SongMidiAssembler>> notes;   // track, what was played onto it
        std::uint64_t droppedAtStart{};
    };
    SongTake songTake;

    void stopSongTake();
    void pollSongTake();
    // The engine has ended the take (or never started it) and no longer touches the sinks. The files are
    // finished and loaded off the message thread; then every take is placed in one undo step.
    void finishSongTake(bool refused);
    std::uint32_t lastTakeId{};
    library::ClipId copiedCell{};                  // what Copy remembered, for Paste linked
    std::optional<SessionClip> copiedContent;      // and its content, for Paste (kept if the cell changes)

    ToneEngine& engine;
    std::uint64_t reportedRackDrops{engine.droppedRackHits()};   // D10: hits already reported
    std::uint64_t reportedTrackDrops{engine.droppedTrackMidi()};  // D11: track MIDI events already reported
    std::uint32_t dropReportedAt{};
    bool dropReported{};
    // D12: stream underruns and failures already reported, per engine track slot.
    void markStreamProblemsReported() noexcept;
    std::array<std::uint64_t, ToneEngine::sessionTracks> reportedUnderruns{}, reportedStreamFailures{};
    std::uint32_t streamReportedAt{};
    bool streamReported{};
    ProjectDocument doc;
    juce::File projectFile;
    bool busy{};
    // Every decoded clip stays alive while the engine might reference it.
    std::vector<std::shared_ptr<const SessionAudioClip>> retained;
    std::size_t retainedBytes{};   // includes replacedAudio until it is freed
    std::vector<std::shared_ptr<const SessionAudioClip>> replacedAudio;   // T1-04 D5: waits for audioReleaseDone
    std::size_t replacedBytes{};
    std::uint64_t replacedFence{};
    std::vector<std::shared_ptr<const SessionAudioClip>> unreachableAudio;   // T1-04 D16: waits for editedAudioDone
    std::size_t unreachableBytes{};
    std::uint64_t unreachableFence{};
    std::uint32_t unreachableSweptAt{};
    bool unreachableSwept{};
    enum class BackupSays { afterSave, alone, onlyProblems };   // what the status line gets
    void queueBackup(const juce::File& project, BackupSays says);
    void startNextBackup();
    void finishBackup(const juce::File& project, const project_backup::Result& result);
    struct WaitingBackup { juce::File project; BackupSays says{}; };
    std::vector<WaitingBackup> backupQueue;   // CLOUD-01, each project once
    juce::File backingUp;
    BackupSays backupSays{};
    std::atomic<bool> backupCancelled{};
    juce::ThreadPool backupPool{1};
    juce::ThreadPool pool{1};
    std::unique_ptr<project_preview::OpenDialogPreview> openPreview;   // REQ-25: outlives the chooser that shows it
    std::unique_ptr<juce::FileChooser> audioFileChooser, projectFileChooser;
    DocumentHistory history;
    std::uint64_t savedId{}, autosavedId{};
    bool runtimeDirty{};
    bool autosaveWarned{};
    PublishedSong published;
    std::atomic<bool> warpCancelled{};
    bool warpWorkActive{}; // message thread only
    StreamedClipViews streamedClipViews;   // reversed and looped disk clips, as the last published song plays them
    // Decoded Channel Rack samples by path, kept (with `retained`) while the open project uses them, so the
    // engine can hold raw pointers to them. An open or New lets go of the rest (forgetUnusedRackAudio, D14).
    std::map<std::string, std::shared_ptr<const SessionAudioClip>> rackAudio;
    // Views of rack files for sliced channels, by file and frame range, and every one ever handed to the engine.
    mutable std::map<std::tuple<std::string, std::int64_t, std::int64_t>, std::shared_ptr<const SessionAudioClip>> rackSliceViews;
    // A SoundFont channel's chosen preset (T2-02): the file's clip again, naming that preset. One per file and preset.
    mutable std::map<std::pair<std::string, int>, std::shared_ptr<const SessionAudioClip>> rackSoundFontViews;
    mutable std::vector<std::shared_ptr<const SessionAudioClip>> retainedSliceViews;
    struct RackKeyMap {
        std::shared_ptr<const SessionAudioClip> file, base;
        std::vector<rack::KeyZone> zones;
        std::vector<std::shared_ptr<const SessionAudioClip>> views;   // each zone's audio, null where its file is not loaded
        std::vector<const SessionAudioClip*> sources;                 // the decoded files under them
        std::shared_ptr<const SessionAudioClip> map;
    };
    mutable std::vector<RackKeyMap> rackKeyMaps;   // kept, as the engine may still be playing one, until an open (D14)
    struct PublishedRack {
        bool known{};
        rack::Project project;
        std::array<const SessionAudioClip*, rack::maxChannels> clips{};
    } rackPublished;
    bool autosaving{};
    std::mutex recoveryMutex;
    std::atomic<std::uint64_t> recoveryGeneration{};
    juce::File recoveringFrom;
    std::vector<plugin_versions::Change> versionChanges;   // REQ-31
    SessionProjectData projectToWrite() const;
    void setVersionChanges(std::vector<plugin_versions::Change> changes);
    juce::File openingVersionOf;   // the project whose kept version is opening (CLOUD-01)
    bool openingTemplate{};        // opening a template as a fresh untitled session
    std::shared_ptr<int> alive = std::make_shared<int>(0);
    // Scene follow actions: the scene launch waiting to start (by scene identity; 0 a stop), the scene being timed
    // from where the engine says it started, and the engine's count of scene starts last seen.
    bool followPending{};
    // 7.4 part 3: a scene's tempo and time signature, live until the Session stops.
    bool triggerApplied{};
    double sessionBeatsPerBar{4.0};
    void applySceneTrigger(const SceneTrigger& trigger);
    void restoreSessionTrigger();
    std::uint32_t followPendingId{}, followSceneId{}, followRandom{0x2545F491u};
    double followStart{};
    bool followRequested{};
    std::uint64_t seenSceneStarts{};
    struct HeldClip { int scene{-1}; double slot{-1.0}; };   // a pad held down on the track (7.4): its scene, and the launch period it last asked in
    std::array<HeldClip, maxSessionTracks> heldClips{};
    struct ClipFollowState { int scene{-1}; double start{}; bool requested{}; };
    std::array<ClipFollowState, maxSessionTracks> clipFollow{};
    performance::Recorder performance;
    std::unique_ptr<SessionLoopCapture> loopCapture;
    juce::File loopFolder;
    // Recorded loops the engine may still be playing, kept for as long as the controller lives.
    std::vector<std::shared_ptr<SessionAudioClip>> recordedLoops;
    double performanceBeat{-1.0};
};

} // namespace alien
