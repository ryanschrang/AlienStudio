#pragma once
#include "EditorNumber.h"
#include <array>
#include "FlLook.h"
#include "UserSynthPatchControls.h"
#include "AudioImportFormats.h"
#include "ProjectController.h"
#include "CommandEngine.h"
#include "ClipEditorView.h"
#include "ParameterAutomation.h"
#include "ExternalFileDrop.h"
#include "SampleDrag.h"
#include "SessionClipButton.h"
#include "SessionTrackStrip.h"
#include "TrackColourNames.h"
#include "NoteBox.h"
#include "SoundSettingsMenu.h"
#include "AudioClipWaveform.h"
#include "AudioGrooveExtract.h"
#include "StudioWidgets.h"
#include "SynthEngine.h"
#include <functional>
#include <memory>
#include <set>
#include <vector>

namespace alien {

// GlyphButton drawn as a raised, bevelled button, as FL Studio draws its buttons.
class RaisedGlyphButton : public ui::GlyphButton {
public:
    using ui::GlyphButton::GlyphButton;

protected:
    void paintFace(juce::Graphics& g, juce::Colour colour, bool over, bool down) override {
        if (down) colour = colour.darker(0.15f);
        else if (over) colour = colour.brighter(0.08f);
        ui::fl::paintRaised(g, getLocalBounds().toFloat().reduced(0.5f), colour, 4.0f, down ? 0.10f : 0.22f, down ? 0.36f : 0.30f);
    }
};

// A raised button that also reports right-clicks (used for scene buttons).
class ContextGlyphButton final : public RaisedGlyphButton {
public:
    using RaisedGlyphButton::RaisedGlyphButton;
    std::function<void()> onRightClick;
    void mouseUp(const juce::MouseEvent& event) override {
        if (event.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
        ui::GlyphButton::mouseUp(event);
    }
};

// Session (clip launcher) page, laid out like FL Studio's Performance Mode: one row per track, with the
// track's controls (light, pan, volume, name, solo, stop) at its left end, and one column per scene with the
// scene's launch button on top. The track column stays pinned at the left and the scene row stays pinned at
// the top while the clip grid scrolls in both directions, so any number of tracks and scenes fits the window.
class SessionView final : public juce::Component, public juce::DragAndDropTarget, public juce::FileDragAndDropTarget,
                          public ProjectChangeListener, private juce::Timer {
public:
    // Scene menu ids for follow actions (T2-05): an action each, a bar count, a second action and a chance.
    static constexpr int followActionBase = 100, followBarsBase = 200, followActionBBase = 300, followChanceBase = 400;
    static constexpr std::array<std::array<int, 2>, 12> sceneMeters{{{2, 4}, {3, 4}, {4, 4}, {5, 4}, {6, 4}, {7, 4}, {3, 8}, {5, 8}, {6, 8}, {7, 8}, {9, 8}, {12, 8}}};
    static constexpr std::array<int, 12> followBarChoices{1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, SceneFollow::maxBars};

    static juce::String clipFollowTitle(FollowAction action) {
        return action == FollowAction::stop ? juce::String("Stop the track")
            : action == FollowAction::again ? juce::String("Play this clip again")
            : juce::String(followActionTitle(action)).replace("scene", "clip on this track");
    }
    static juce::String followSummary(const SceneFollow& follow, bool clip) {
        if (!follow.follows()) return "Follow action";
        const auto name = [clip](FollowAction a) {
            return a == FollowAction::none ? juce::String("play on") : clip ? clipFollowTitle(a) : juce::String(followActionTitle(a));
        };
        const auto bars = juce::String(follow.bars) + (follow.bars == 1 ? " bar" : " bars");
        if (follow.chanceA < 100 && follow.actionB != follow.action)
            return "Follow action: " + juce::String(follow.chanceA) + "% " + name(follow.action) + ", else " + name(follow.actionB) + " after " + bars;
        return "Follow action: " + name(follow.action) + " after " + bars;
    }

    static juce::PopupMenu followDurationMenu(int base, int currentBars) {
        juce::PopupMenu quick, more;
        const auto addDuration = [base, currentBars](juce::PopupMenu& menu, int bars) {
            menu.addItem(base + bars, juce::String(bars) + (bars == 1 ? " bar" : " bars"), true, currentBars == bars);
        };
        for (const int bars : followBarChoices) addDuration(quick, bars);
        constexpr int groupSize = 16;
        for (int first = SceneFollow::minBars; first <= SceneFollow::maxBars; first += groupSize) {
            const int last = std::min(first + groupSize - 1, SceneFollow::maxBars);
            juce::PopupMenu range;
            for (int bars = first; bars <= last; ++bars) {
                if (!std::binary_search(followBarChoices.begin(), followBarChoices.end(), bars))
                    addDuration(range, bars);
            }
            more.addSubMenu(juce::String(first) + "-" + juce::String(last) + " bars", range);
        }
        quick.addSubMenu("More durations", more);
        return quick;
    }
    // Layout, in pixels. The track column is as wide as SessionTrackStrip; clip columns grow with the window up to maxSceneWidth.
    static constexpr int headerWidth = SessionTrackStrip::width, gap = 6, sceneBarHeight = 30, rowHeight = 36,
                         minSceneWidth = 104, maxSceneWidth = 220;

    SessionView(ProjectController& projectController, ToneEngine& toneEngine)
        : controller(projectController), engine(toneEngine) {
        namespace col = ui::colours;
        addAndMakeVisible(sessionHelp);
        sessionHelp.setText("Click a clip to launch it, right-click to edit. Right-click a track or scene name for more options.",
                            juce::dontSendNotification);
        sessionHelp.setFont(ui::font(12.5f));
        sessionHelp.setColour(juce::Label::textColourId, col::textFaint);
        for (auto* b : {&addTrackButton, &addSceneButton}) {
            addAndMakeVisible(b);
            b->setGlyph(ui::Glyph::plus);
            b->getProperties().set("style", "ghost");
        }
        addTrackButton.setButtonText("Track");
        addTrackButton.setName("Add track");
        addTrackButton.setTooltip("Add a Session track (up to " + juce::String(maxSessionTracks) + ")");
        addTrackButton.onClick = [this] { executeTrackCommand(command::CreateTrack{}); };
        addSceneButton.setButtonText("Scene");
        addSceneButton.setName("Add scene");
        addSceneButton.setTooltip("Add a scene (up to " + juce::String(maxSessionScenes) + ")");
        addSceneButton.onClick = [this] { executeTrackCommand(command::CreateScene{}); };
        addAndMakeVisible(captureSceneButton);
        captureSceneButton.setButtonText("Capture scene");
        captureSceneButton.setTooltip("Copy the clips currently playing in Session into a new scene.");
        captureSceneButton.onClick = [this] { capturePlayingScene(false); };
        addAndMakeVisible(recordToSongButton);
        recordToSongButton.setButtonText("Record to Song");
        recordToSongButton.setClickingTogglesState(true);
        recordToSongButton.setTooltip("Record what you launch in Session to the Song: click, play and launch clips and scenes, then click again "
                                      "(or stop). Each clip played becomes a Song clip after what the Song holds, as one Undo step.");
        recordToSongButton.onClick = [this] {
            if (recordToSongButton.getToggleState()) {
                controller.startPerformance();
                setImportStatus("Recording to the Song: play and launch clips, then click Record to Song again.", {});
            } else finishRecordingToSong();
        };
        addAndMakeVisible(captureLinkedSceneButton);
        captureLinkedSceneButton.setButtonText("Capture linked");
        captureLinkedSceneButton.setTooltip("Capture the playing clips in a new scene that shares their sources.");
        captureLinkedSceneButton.onClick = [this] { capturePlayingScene(true); };
        addAndMakeVisible(rackClipsButton);
        rackClipsButton.setButtonText("Rack clips...");
        rackClipsButton.setName("Launch or edit a Channel Rack clip");
        rackClipsButton.setTooltip("Launch a rack clip on the next beat or bar, stop it, or open its shared source for editing");
        rackClipsButton.onClick = [this] { showRackClipMenu(); };

        addAndMakeVisible(launchTimingLabel);
        launchTimingLabel.setText("LAUNCH", juce::dontSendNotification);
        launchTimingLabel.setFont(ui::font(10.5f, true));
        launchTimingLabel.setColour(juce::Label::textColourId, col::textFaint);
        launchTimingLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(launchTiming);
        launchTiming.setName("Session launch quantization");
        launchTiming.setTooltip("Choose whether queued clips and scenes launch on the next beat or bar");
        launchTiming.addItem("Beat", 1);
        launchTiming.addItem("Bar", 2);
        launchTiming.onChange = [this] {
            const auto result = command::CommandEngine(controller).execute(command::SetLaunchQuantization{launchTiming.getSelectedId() == 1 ? 4 : 16});
            // A refused change (a busy project) puts the box back on what the project has.
            launchTiming.setSelectedId(controller.document().launchQuantizationSteps == 4 ? 1 : 2, juce::dontSendNotification);
            if (result.changed && onTitleChanged) onTitleChanged();
        };

        // Grid: pinned track column, scrolling clips, pinned scene row.
        addAndMakeVisible(trackStrip);
        trackStrip.setRows(rowHeight, gap);
        trackStrip.onSelect = [this](int track) {
            controller.selectClip(track, controller.document().selectedScene);
            selectionChanged();
        };
        trackStrip.onRename = [this](int track) { renameTrackAt(track); };
        trackStrip.onMenu = [this](int track) { showTrackMenu(track); };
        trackStrip.onStop = [this](int) { refreshClips(); };
        trackStrip.onMixCommandExecuted = [this](int track) { if (onTrackMixCommandExecuted) onTrackMixCommandExecuted(track); };
        addAndMakeVisible(viewport);
        viewport.setViewedComponent(&gridContent, false);
        viewport.setScrollBarThickness(10);
        viewport.onScrolled = [this] { syncScroll(); };
        addAndMakeVisible(sceneStrip);
        sceneStrip.setInterceptsMouseClicks(false, true);

        addAndMakeVisible(controllerTarget);
        controllerTarget.setName("MIDI controller mapping action");
        controllerTarget.setTooltip("Choose what a MIDI CC or pad controls: a scene, a clip, Stop all, Play, Stop, or a track's volume, pan, mute, solo, a send or a rack macro, or the plugin parameter last touched in a plugin window");
        refreshControllerTargets();
        controllerTarget.setSelectedId(1, juce::dontSendNotification);
        controllerTarget.onChange = [this] { if (learningTarget >= 0) { engine.controllerMappings.cancelLearn(); setLearning(-1); } learnRefusal = {}; updateControllerMappingLabel(); };
        addAndMakeVisible(learnController);
        learnController.setButtonText("Learn");
        learnController.setGlyph(ui::Glyph::learn);
        learnController.setName("Learn MIDI controller");
        learnController.setTooltip("Listen for the next incoming MIDI CC or pad (note) and assign it to the chosen target");
        learnController.setColour(juce::TextButton::buttonOnColourId, col::warning);
        learnController.onClick = [this] {
            if (learningTarget >= 0) {
                cancelControllerLearn();
            } else {
                const int target = controllerTarget.getSelectedId();
                if (onControllerLearnArmed) onControllerLearnArmed();
                setLearning(target);
                if (target != nextPluginTargetId) {
                    if (const auto command = targetCommand(target)) {
                        if (controller_map::continuous(command->target)) armContinuousControl(*command, selectedControlOptions());
                        else engine.controllerMappings.beginLearn();
                    } else {
                        setLearning(-1);
                    }
                }
            }
            updateControllerMappingLabel();
        };
        addAndMakeVisible(clearController);
        clearController.setButtonText("Unmap");
        clearController.setName("Clear MIDI controller mapping");
        clearController.setTooltip("Remove the MIDI control assigned to the chosen target (enabled once one is mapped)");
        clearController.onClick = [this] {
            engine.controllerMappings.cancelLearn();
            setLearning(-1);
            if (const auto* mapping = selectedMapping())
                command::CommandEngine(controller).execute(command::ClearControllerMapping{mapping->channel, mapping->controller, mapping->source});
            updateControllerMappingLabel();
        };
        addAndMakeVisible(controllerOptions);
        controllerOptions.setName("MIDI control options");
        controllerOptions.setTooltip("Set the MIDI control mode, range, direction and pickup");
        controllerOptions.onClick = [this] { openControllerOptions(); };
        controllerOptions.setVisible(false);
        addAndMakeVisible(controllerMappingLabel);
        controllerMappingLabel.setName("MIDI controller assignment");
        controllerMappingLabel.setFont(ui::monoFont(12.0f));
        controllerMappingLabel.setColour(juce::Label::textColourId, col::textDim);
        controllerMappingLabel.setJustificationType(juce::Justification::centredLeft);

        addAndMakeVisible(stopClip);
        stopClip.setButtonText("Stop all");
        stopClip.setGlyph(ui::Glyph::stop);
        stopClip.setName("Stop all Session tracks and rack at selected launch boundary");
        stopClip.setTooltip("Stop every Session track and the launched rack clip at the next launch boundary");
        stopClip.onClick = [this] { controller.stopAllTracks(); refreshClips(); };
        addAndMakeVisible(editSelectedClip);
        editSelectedClip.setButtonText("Edit clip");
        editSelectedClip.setGlyph(ui::Glyph::edit);
        editSelectedClip.setName("Edit selected Session clip");
        editSelectedClip.setTooltip("Open the selected MIDI clip in the piano roll or show its audio waveform");
        editSelectedClip.onClick = [this] {
            const auto& d = controller.document();
            if (onEditClip) onEditClip(d.selectedTrack, d.selectedScene);
        };
        addAndMakeVisible(importAudio);
        importAudio.setButtonText("Import audio");
        importAudio.setGlyph(ui::Glyph::waveform);
        importAudio.setName("Import audio file to selected Session clip");
        importAudio.setTooltip(juce::String("Decode an audio file (") + audio_import::formatList + ") off the audio thread and add it to the selected clip");
        importAudio.onClick = [this] {
            controller.chooseAudioFile([&c = controller](const juce::File& file) { command::importAudioFile(c, file, c.document().selectedTrack, c.document().selectedScene); });
        };
        addAndMakeVisible(relinkAudio);
        relinkAudio.setButtonText("Relink audio");
        relinkAudio.setGlyph(ui::Glyph::open);
        relinkAudio.setName("Relink missing audio files");
        relinkAudio.setTooltip("Search a folder for audio files this project can no longer find");
        relinkAudio.onClick = [this] { if (onRelinkAudio) onRelinkAudio(); };
        relinkAudio.setVisible(false);
        addAndMakeVisible(removeAudio);
        removeAudio.setButtonText("Remove audio");
        removeAudio.setGlyph(ui::Glyph::close);
        removeAudio.setName("Remove audio from selected Session clip");
        removeAudio.setTooltip("Remove the audio file from the selected clip");
        removeAudio.onClick = [this] {
            const auto& d = controller.document();
            const auto result = command::CommandEngine(controller).execute(command::RemoveClipAudio{d.selectedTrack,d.selectedScene});
            if (!result.ok) { setImportStatus(result.error, {}); return; }
            if (!result.changed) return;
            if (onCellContentChanged) onCellContentChanged();
            refreshSelectedClip(); refreshClips();
            setImportStatus("Audio removed from selected clip", {});
        };
        addAndMakeVisible(clearClip);
        clearClip.setButtonText("Clear clip");
        clearClip.setGlyph(ui::Glyph::close);
        clearClip.setName("Clear selected Session clip");
        clearClip.setTooltip("Remove all notes and audio from the selected clip");
        clearClip.onClick = [this] {
            const auto& d = controller.document();
            const auto result = command::CommandEngine(controller).execute(command::DeleteClip{d.selectedTrack, d.selectedScene});
            if (!result.ok) { setImportStatus(result.error, {}); return; }
            if (!result.changed) return;
            if (onClearClip) onClearClip(); // refresh only; command already committed
            refreshSelectedClip();
            refreshClips();
            if (onTitleChanged) onTitleChanged();
            setImportStatus("Cleared the selected Session clip.", {});
        };
        addAndMakeVisible(linkClip);
        linkClip.setButtonText("Copy / link");
        linkClip.setGlyph(ui::Glyph::chevronDown);
        linkClip.setName("Copy, paste or link the selected Session clip");
        linkClip.setTooltip("Copy the selected clip, paste a copy or a linked clip into the selected cell, or make a linked clip unique. Linked clips share their notes and audio: an edit of one is an edit of all.");
        linkClip.onClick = [this] { showLinkMenu(); };
        addAndMakeVisible(audioImportStatus);
        audioImportStatus.setFont(ui::font(12.0f));
        audioImportStatus.setColour(juce::Label::textColourId, col::textDim);
        audioImportStatus.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(audioWaveform);
        rebuildGrid();
        refreshFromDocument();
        updateControllerMappingLabel();
        controller.addChangeListener(this);
        startTimerHz(tickHz);   // UISCALE-07: the view's own tick; see timerCallback
    }
    ~SessionView() override { stopTimer(); controller.removeChangeListener(this); }

    // UISCALE-07: the project changed. The grid is rebuilt only when its rows, columns or their names did;
    // anything else re-reads the selected clip and repaints.
    void projectChanged(ChangeSet changes) override {
        if (changes.any(Change::projectLoaded | Change::tracks | Change::scenes)) rebuildGrid();
        // Notes, the Song, the steps, the rack and the tempo are not shown here.
        if (changes.any(Change::projectLoaded | Change::restored | Change::tracks | Change::scenes | Change::clips
                        | Change::mixer | Change::devices | Change::settings | Change::selection))
            refreshFromDocument();
    }
    // True when the grid was rebuilt for the latest notification; a caller about to rebuild can skip it.
    bool gridBuiltForLatestChange() const noexcept { return gridBuiltAt == controller.changeSerial(); }
    static constexpr int tickHz = 20;

    // Notifications for the owner.
    std::function<void(int, int)> onEditClip;           // open a clip in its editor
    // T2-05: a clip's follow action, ids in the cell menu (an action each, then a bar count each).
    static constexpr int clipFollowActionBase = 4000, clipFollowBarsBase = 4100, disableClipFollow = 4200,
        clipFollowBBase = 4500, clipFollowChanceBase = 4600;   // 7.4: the second action, then the chance (percent) of the first
    // 7.4: a clip's launch quantization (one id per choice), launch mode (one per mode) and legato switch.
    static constexpr int clipLaunchQuantBase = 4300, clipLaunchModeBase = 4400, clipLaunchLegato = 4410;
    // T2-05: record the track's audio input into an empty cell as a loop of so many bars, or cancel that recording.
    std::function<void(int, int, int)> onRecordAudioLoop;
    // PARITY-29: add an extracted audio groove to the piano-roll Groove Pool. Returns false when the pool is full.
    std::function<bool(const juce::String&, const groove::Template&)> onAddGrooveToPool;
    // PITCH-01: where audio made from a clip (a pitch-corrected copy) is saved; the app's takes folder.
    std::function<juce::File()> generatedAudioFolder;
    // PARITY-39: where the audio clip editor opens; tests replace it.
    std::function<void(std::unique_ptr<juce::Component>, const juce::String&)> windowLauncher;
    std::function<void()> onCancelAudioLoop;
    // T2-05 live looping part 3: add one pass of the track's audio input to the loop playing in this cell.
    // Part 4: the last argument is true for Overdub until stopped (layers pass after pass until onFinishAudioOverdub).
    std::function<void(int, int, bool)> onOverdubAudioLoop;
    std::function<void()> onFinishAudioOverdub;
    static constexpr int quickSliceBase = 3200;   // + 4, 8 or 16 slices, or + 99 for attacks
    static constexpr int multisampleScene = 3300, multisampleTrack = 3301;
    static constexpr int recordAudioLoopBase = 3000, cancelAudioLoopId = 3100, overdubAudioLoopId = 3101,
                         overdubUntilStoppedId = 3102, finishAudioOverdubId = 3103;
    std::function<void(std::uint64_t)> onEditRackClip;
    // P0 WS-3 part 3: the plugin parameter last touched in a plugin's window, with its name, for the MIDI map chooser.
    std::function<std::optional<std::pair<alien::automation::ParameterTarget, juce::String>>()> lastTouchedParameter;
    // Called when this view arms MIDI learn, so a learn begun from a plug-in window is dropped: only one is ever armed.
    std::function<void()> onControllerLearnArmed;
    std::function<void(juce::PopupMenu, std::function<void(int)>)> rackMenuLauncher;
    void showRackClipMenu() {
        const auto& rack = controller.channelRack();
        std::vector<std::uint64_t> ids;
        juce::PopupMenu menu, launch, edit;
        const auto active = engine.activeRackClip.load();
        const auto queued = engine.queuedRackClip.load();
        for (int p = 0; p < rack.patternCount; ++p) {
            const auto id = rack.clips[static_cast<std::size_t>(p)]; ids.push_back(id);
            const auto name = juce::String::fromUTF8(rack.patternNames[static_cast<std::size_t>(p)].c_str());
            const bool playing = active == id || std::any_of(engine.activeTrackRackClip.begin(), engine.activeTrackRackClip.end(), [id](const auto& source) { return source.load() == id; });
            const bool waiting = queued == id || std::any_of(engine.queuedTrackRackClip.begin(), engine.queuedTrackRackClip.end(), [id](const auto& source) { return source.load() == id; });
            launch.addItem(p + 1, name + (waiting ? " (queued)" : playing ? " (playing)" : ""), true, playing);
            edit.addItem(1001 + p, name);
        }
        menu.addSubMenu("Launch rack clip", launch);
        menu.addSubMenu("Edit rack clip", edit);
        menu.addItem(2000, "Stop rack at launch boundary");
        juce::Component::SafePointer<SessionView> safe(this);
        auto done = [safe, ids = std::move(ids)](int choice) {
            if (safe == nullptr || choice == 0) return;
            if (choice == 2000) { safe->controller.stopRackClip(); return; }
            const bool editing = choice >= 1001;
            const int slot = choice - (editing ? 1001 : 1);
            if (slot < 0 || slot >= static_cast<int>(ids.size())) return;
            const auto id = ids[static_cast<std::size_t>(slot)];
            // The menu can outlive a deletion/reorder; resolve the captured identity again.
            if (safe->controller.rackPatternForClip(id) < 0) return;
            if (editing) { if (safe->onEditRackClip) safe->onEditRackClip(id); }
            else if (!safe->controller.launchRackClip(id))
                safe->setImportStatus("Rack launch unavailable: stop recording or busy work, and use Pattern playback.", {});
        };
        if (rackMenuLauncher) rackMenuLauncher(std::move(menu), std::move(done));
        else menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(rackClipsButton), std::move(done));
    }
    // The decoded audio clips in a scene's row (`inScene`) or a track's column, one per file, as the clip menu offers them.
    std::vector<SessionClip> audioClipsIn(bool inScene, int track, int scene) const {
        const auto& d = controller.document();
        std::vector<SessionClip> found;
        std::set<juce::String> files;
        const int count = inScene ? static_cast<int>(d.tracks.size()) : static_cast<int>(d.scenes.size());
        for (int k = 0; k < count; ++k) {
            const auto clip = inScene ? d.clip(k, scene) : d.clip(track, k);
            if (!clip.isAudioClip() || !clip.audio || clip.audio->streamed() || clip.audioFilePath.isEmpty()) continue;
            if (files.insert(clip.audioFilePath).second) found.push_back(clip);
        }
        return found;
    }
    std::function<void()> onCellContentChanged;         // a paste or Make unique changed the selected cell or its links
    // Tests replace the popup: they get the menu and the function to call with a choice.
    std::function<void(juce::PopupMenu, std::function<void(int)>)> linkMenuLauncher;
    void showLinkMenu() {
        const auto& d = controller.document();
        const int track = d.selectedTrack, scene = d.selectedScene;
        const int linked = d.linkedCells(track, scene);
        const auto ownerTrack=d.tracks[static_cast<std::size_t>(track)].id;
        const auto ownerScene=d.scenes[static_cast<std::size_t>(scene)].id;
        const auto ownerClip=d.cellClip(track,scene);
        const auto sourceClip = d.clip(track, scene);
        constexpr int sliceToPads = 8, quickSample = 9, quickGranular = 10, quickResynthesis = 11, loopAudio = 12, audioToMidi = 13, drumsToMidi = 14, chordsToMidi = 15, pitchCorrect = 16, tempoFromClip = 17, matchTempo = 18, drumsToRack = 19, transposeAudio = 20, extractAudioGroove = 21, editNotePitch = 22, editNoteTiming = 23, editAudioClip = 24, editVelocityEnvelope = 3340, editCcEnvelope = 3341, cleanSampleBase = 3350, denoiseAudio = 3360;
        const bool canEdit=controller.canEditMidiClips() && !d.tracks[static_cast<std::size_t>(track)].settings.frozen();
        int freeScene=-1;
        for(int n=1;n<d.sceneCount();++n) {const int s=(scene+n)%d.sceneCount();if(!d.cellClip(track,s) && command::refusal(d, command::DuplicateClip{track,scene,track,s}).isEmpty()){freeScene=s;break;}}
        juce::PopupMenu menu;
        menu.addItem(1, "Copy clip", d.cellClip(track, scene) ? true : false);
        menu.addItem(2, "Paste a copy here", canEdit && controller.hasCopiedCell());
        menu.addItem(3, "Paste linked here", canEdit && controller.canPasteLinked());
        menu.addItem(6,"New empty MIDI clip",!ownerClip && canEdit);
        menu.addItem(7,"Duplicate clip to free cell",ownerClip && freeScene>=0 && canEdit);
        if (ownerClip && !sourceClip.isAudioClip() && sourceClip.rackClip == 0) {
            menu.addItem(editVelocityEnvelope, "Edit velocity envelope...", canEdit);
            menu.addItem(editCcEnvelope, "Edit CC envelope...", canEdit);
        }
        menu.addSeparator();
        menu.addItem(4, linked > 1 ? "Make unique (linked with " + juce::String(linked - 1) + (linked == 2 ? " other cell)" : " other cells)") : juce::String("Make unique"), canEdit && (linked > 1 || d.selectedClip().rackClip != 0));
        struct MoveTarget { int track, scene; std::uint32_t trackId, sceneId; };
        std::vector<MoveTarget> moveTargets;
        juce::PopupMenu moveMenu;
        for (int t = 0; t < d.trackCount(); ++t) {
            juce::PopupMenu scenes;
            for (int s = 0; s < d.sceneCount(); ++s) if (!d.cellClip(t, s)) {
                const int id = 2000 + static_cast<int>(moveTargets.size());
                moveTargets.push_back({t, s, d.tracks[static_cast<std::size_t>(t)].id, d.scenes[static_cast<std::size_t>(s)].id});
                scenes.addItem(id, d.scenes[static_cast<std::size_t>(s)].name,
                    canEdit && command::refusal(d, command::MoveClip{track, scene, t, s}).isEmpty());
            }
            if (scenes.getNumItems() > 0) moveMenu.addSubMenu(d.tracks[static_cast<std::size_t>(t)].name, scenes);
        }
        menu.addSubMenu("Move clip to", moveMenu, ownerClip && canEdit && !moveTargets.empty());
        std::vector<std::uint64_t> rackIds;
        juce::PopupMenu rackMenu;
        for (int p = 0; p < d.channelRack.patternCount; ++p) {
            rackIds.push_back(d.channelRack.clips[static_cast<std::size_t>(p)]);
            rackMenu.addItem(1000 + p, juce::String::fromUTF8(d.channelRack.patternNames[static_cast<std::size_t>(p)].c_str()),
                canEdit && command::refusal(d, command::AssignRackClip{track, scene, rackIds.back()}).isEmpty());
        }
        menu.addSubMenu("Assign rack clip (linked)", rackMenu);
        menu.addItem(5, "Place rack clip at Song playhead", d.selectedClip().rackClip != 0);
        // T2-05: what a clip launches on its track after playing.
        if (d.cellClip(track, scene)) {
            const auto follow = d.clipFollow(track, scene);
            juce::PopupMenu then, after;
            for (std::size_t i = 0; i < followActions.size(); ++i) {
                const auto action = followActions[i];
                const auto title = clipFollowTitle(action);
                then.addItem(clipFollowActionBase + static_cast<int>(i), title, true, follow.action == action);
            }
            after = followDurationMenu(clipFollowBarsBase, follow.bars);
            then.addSeparator();
            then.addSubMenu("After", after);
            // 7.4: a second action taken the rest of the time, for loops that sometimes move on.
            juce::PopupMenu otherwise, chance;
            for (std::size_t i = 0; i < followActions.size(); ++i)
                otherwise.addItem(clipFollowBBase + static_cast<int>(i), followActions[i] == FollowAction::none ? juce::String("Play on") : clipFollowTitle(followActions[i]),
                    true, follow.actionB == followActions[i]);
            for (int percent = 0; percent <= 100; percent += 10)
                chance.addItem(clipFollowChanceBase + percent, juce::String(percent) + "% first action, " + juce::String(100 - percent) + "% second", true, follow.chanceA == percent);
            then.addSeparator();
            then.addSubMenu("Otherwise", otherwise);
            then.addSubMenu("Chance of the first action", chance);
            menu.addSubMenu(followSummary(follow, true), then, canEdit, nullptr, follow.follows());
            if (follow.follows())
                menu.addItem(disableClipFollow, "Disable follow action", canEdit);
        }
        // 7.4: how the clip launches: where it waits for, what a press and release do, and whether it keeps its place.
        if (d.cellClip(track, scene)) {
            const auto launch = d.clipLaunch(track, scene);
            juce::PopupMenu quant, mode, both;
            for (std::size_t i = 0; i < launchQuantizationChoices.size(); ++i)
                quant.addItem(clipLaunchQuantBase + static_cast<int>(i), launchQuantizationTitle(launchQuantizationChoices[i]), canEdit, launch.quantization == launchQuantizationChoices[i]);
            for (std::size_t i = 0; i < launchModes.size(); ++i)
                mode.addItem(clipLaunchModeBase + static_cast<int>(i), launchModeTitle(launchModes[i]), canEdit, launch.mode == launchModes[i]);
            both.addSubMenu("Launch quantization: " + juce::String(launchQuantizationTitle(launch.quantization)), quant, canEdit);
            both.addSubMenu("Launch mode: " + juce::String(launchModeName(launch.mode)), mode, canEdit);
            both.addItem(clipLaunchLegato, "Legato (switch clips without losing the beat position)", canEdit, launch.legato);
            menu.addSubMenu("Launch settings", both, canEdit, nullptr, !launch.isDefault());
        }
        // T2-05: an empty cell can record a loop of the track's audio input.
        if (!d.cellClip(track, scene)) {
            juce::PopupMenu loop;
            for (const int bars : ProjectController::audioLoopChoices)
                loop.addItem(recordAudioLoopBase + bars, juce::String(bars) + (bars == 1 ? " bar" : " bars"), canEdit && !controller.audioLoopActive());
            menu.addSubMenu("Record audio loop here", loop, canEdit && !controller.audioLoopActive());
        }
        if (controller.audioLoopActive()) {
            if (controller.audioOverdubContinuous()) menu.addItem(finishAudioOverdubId, "Stop overdubbing and keep the layers");
            menu.addItem(cancelAudioLoopId, controller.audioOverdubActive() ? "Cancel the overdub" : "Cancel the audio loop recording");
        }
        if (sourceClip.isAudioClip())
            menu.addItem(audioToMidi, "Audio to MIDI (melody) in the next empty cell", canEdit && sourceClip.audio != nullptr);   // CONV-01
        if (sourceClip.isAudioClip())
            menu.addItem(drumsToMidi, "Drums to MIDI (kick, snare, hi-hat) in the next empty cell", canEdit && sourceClip.audio != nullptr);
            menu.addItem(drumsToRack, "Drums to Channel Rack pattern",
                         canEdit && sourceClip.audio && !sourceClip.audio->streamed());
        if (sourceClip.isAudioClip())
            menu.addItem(chordsToMidi, "Chords to MIDI in the next empty cell", canEdit && sourceClip.audio != nullptr);
        if (sourceClip.isAudioClip())   // TEMPO-02
            menu.addItem(tempoFromClip, sourceClip.audio != nullptr && sourceClip.audio->detectedBpm > 0.0
                             ? "Set the project tempo from this clip (heard " + juce::String(sourceClip.audio->detectedBpm, 1) + " BPM)"
                             : juce::String("Set the project tempo from this clip (detect)"),
                         canEdit && sourceClip.audio != nullptr);
        if (sourceClip.isAudioClip())   // PARITY-29: audio → Groove Pool
            menu.addItem(extractAudioGroove, "Extract groove from audio to Groove Pool",
                         canEdit && sourceClip.audio != nullptr && onAddGrooveToPool != nullptr);
        if (sourceClip.isAudioClip())
            menu.addItem(matchTempo, "Match to the project tempo (new clip in the next empty cell)",
                         canEdit && sourceClip.audio != nullptr && !sourceClip.audio->streamed() && generatedAudioFolder != nullptr);
        if (sourceClip.isAudioClip())   // PITCH-01
            menu.addItem(pitchCorrect, d.musicalScale.defined ? "Pitch-correct to the project scale (new clip in the next empty cell)"
                                                             : "Pitch-correct to the project scale (set a project scale first)",
                         canEdit && sourceClip.audio != nullptr && !sourceClip.audio->streamed() && d.musicalScale.defined && generatedAudioFolder != nullptr);
        if (sourceClip.isAudioClip())   // REQ-20 slice 2
            menu.addItem(denoiseAudio, "Denoise... (learn the noise from a quiet stretch; new clip in the next empty cell)",
                         canEdit && sourceClip.audio != nullptr && !sourceClip.audio->streamed() && generatedAudioFolder != nullptr);
        if (sourceClip.isAudioClip()) {   // REQ-20 slice 1: stock-chain cleanup, never a denoiser
            juce::PopupMenu clean;
            const bool canClean = canEdit && sourceClip.audio != nullptr && !sourceClip.audio->streamed() && generatedAudioFolder != nullptr;
            for (int p = 0; p < sample_clean::presetCount; ++p)
                clean.addItem(cleanSampleBase + p, sample_clean::presetName(static_cast<sample_clean::Preset>(p)), canClean);
            menu.addSubMenu("Clean sample (new clip in the next empty cell; removes rumble, offset and quiet noise, not steady hiss)", clean, canClean);
        }
        if (sourceClip.isAudioClip())   // PITCH-01 part 2
            menu.addItem(editNotePitch, "Edit note pitch... (new clip in the next empty cell)",
                         canEdit && sourceClip.audio != nullptr && !sourceClip.audio->streamed() && generatedAudioFolder != nullptr);
        if (sourceClip.isAudioClip())   // PARITY-39
            menu.addItem(editNoteTiming, "Edit note timing... (new clip in the next empty cell)",
                         canEdit && sourceClip.audio != nullptr && !sourceClip.audio->streamed() && generatedAudioFolder != nullptr);
        if (sourceClip.isAudioClip())   // PARITY-39
            menu.addItem(editAudioClip, "Edit audio... (new clip in the next empty cell)",
                         canEdit && sourceClip.audio != nullptr && !sourceClip.audio->streamed() && generatedAudioFolder != nullptr);
        if (sourceClip.isAudioClip()) {
            menu.addItem(transposeAudio, "Transpose and detune...",
                         canEdit && sourceClip.audio && !controller.audioLoopActive()
                             && !d.tracks[static_cast<std::size_t>(track)].settings.frozen());
        }
        if (sourceClip.isAudioClip())
            menu.addItem(loopAudio, "Loop audio (play over and over)", canEdit && !d.tracks[static_cast<std::size_t>(track)].settings.frozen(), sourceClip.audioLoop);
        if (sourceClip.isAudioClip() && sourceClip.audioLoop) {   // T2-05: enabled while this loop plays
            const bool canOverdub = canEdit && controller.audioOverdubRefusal(track, scene).isEmpty();
            menu.addItem(overdubAudioLoopId, "Overdub one pass of the track's input", canOverdub);
            menu.addItem(overdubUntilStoppedId, "Overdub the track's input until stopped", canOverdub);
        }
        if (sourceClip.isAudioClip())
            menu.addItem(sliceToPads, "Slice audio to 8 drum pads (replace track kit)", controller.canSliceSessionAudio(track, scene));
        if (sourceClip.isAudioClip()) {
            const bool canSample = canEdit && d.channelRack.channelCount < rack::maxChannels
                && controller.sharedRackSampleRefusal(sourceClip.audioFilePath, sourceClip.audio).isEmpty();
            menu.addItem(quickSample, "Quick sample to Channel Rack", canSample);
            menu.addItem(quickGranular, "Quick granular sample to Channel Rack", canSample);
            menu.addItem(quickResynthesis, "Quick resynthesis to Channel Rack", canSample && sourceClip.audio != nullptr);
            juce::PopupMenu slices;
            for (const int n : {4, 8, 16})
                slices.addItem(quickSliceBase + n, "Into " + juce::String(n) + " channels", canSample
                    && d.channelRack.channelCount + n + 1 <= rack::maxChannels && sourceClip.audio != nullptr && !sourceClip.audio->streamed());
            slices.addItem(quickSliceBase + 99, "At attacks (finds them first)", canSample && sourceClip.audio != nullptr && !sourceClip.audio->streamed());
            menu.addSubMenu("Quick slice to Channel Rack", slices, canSample && sourceClip.audio != nullptr);
            // T2-01: the decoded audio clips of this scene (one per track) or this track (one per scene) as one multisample
            const auto inScene = audioClipsIn(true, track, scene), inTrack = audioClipsIn(false, track, scene);
            const bool room = canEdit && d.channelRack.channelCount < rack::maxChannels;
            menu.addItem(multisampleScene, "Multisample this scene's " + juce::String(static_cast<int>(inScene.size())) + " audio clips to Channel Rack",
                         room && inScene.size() >= 2 && inScene.size() <= static_cast<std::size_t>(rack::maxKeyZones));
            menu.addItem(multisampleTrack, "Multisample this track's " + juce::String(static_cast<int>(inTrack.size())) + " audio clips to Channel Rack",
                         room && inTrack.size() >= 2 && inTrack.size() <= static_cast<std::size_t>(rack::maxKeyZones));
        }
        juce::Component::SafePointer<SessionView> safe(this);
        auto done = [safe, track, scene, ownerTrack, ownerScene, ownerClip, scope = d.identityScope, audio = sourceClip.audio, path = sourceClip.audioFilePath,
                     rackIds = std::move(rackIds), moveTargets = std::move(moveTargets)](int choice) {
            if (safe == nullptr || choice == 0) return;
            auto& c = safe->controller;
            bool changed = false;
            const bool moving = choice >= 2000 && choice < 2000 + static_cast<int>(moveTargets.size());
            const bool sampling = choice == quickSample || choice == quickGranular || choice == quickResynthesis || choice == drumsToRack || (choice > quickSliceBase && choice <= quickSliceBase + 99) || choice == multisampleScene || choice == multisampleTrack;
            if (moving || choice == editVelocityEnvelope || choice == editCcEnvelope || choice == transposeAudio || choice == loopAudio || choice == overdubAudioLoopId || choice == overdubUntilStoppedId || choice == audioToMidi || choice == drumsToMidi || choice == chordsToMidi || choice == pitchCorrect || (choice >= cleanSampleBase && choice < cleanSampleBase + sample_clean::presetCount) || choice == denoiseAudio || choice == editNotePitch || choice == editNoteTiming || choice == editAudioClip || choice == tempoFromClip || choice == matchTempo || choice == extractAudioGroove || choice == 1 || choice == 2 || choice == 3 || choice == 4 || choice == 6 || choice == 7 || choice == sliceToPads || sampling || (choice >= 1000 && choice < 1000 + static_cast<int>(rackIds.size()))) {
                const auto& now = c.document();
                if (now.identityScope != scope || !now.isValidCell(track, scene) || now.tracks[static_cast<std::size_t>(track)].id != ownerTrack
                    || now.scenes[static_cast<std::size_t>(scene)].id != ownerScene || now.cellClip(track, scene) != ownerClip) {
                    safe->setImportStatus("That cell changed while the menu was open. Open the menu again.", {}); return;
                }
            }
            if (sampling) {
                const auto& document = c.document();
                const auto clip = document.clip(track, scene);
                if (clip.audio != audio || clip.audioFilePath != path) {
                    safe->setImportStatus("The audio changed while the menu was open. Open the menu again.", {});
                    return;
                }
                if (!c.canEditMidiClips() || document.tracks[static_cast<std::size_t>(track)].settings.frozen()) {
                    safe->setImportStatus("Finish recording or unfreeze the track before creating a sampler.", {});
                    return;
                }
                const auto name = juce::File::createFileWithoutCheckingPath(path).getFileNameWithoutExtension();
                if (choice == drumsToRack) {
                    const auto result = command::drumsToRackGroove(c, clip);
                    safe->setImportStatus(result.ok ? "Created a Channel Rack pattern from the drum hits." : result.error, {});
                    if (result.changed && safe->onCellContentChanged) safe->onCellContentChanged();
                    return;
                }
                if (choice == multisampleScene || choice == multisampleTrack) {
                    const auto result = command::quickMultisampleToRack(c, safe->audioClipsIn(choice == multisampleScene, track, scene));
                    safe->setImportStatus(result.ok ? juce::String("Added a multisample to the Channel Rack.") : result.error, {});
                    if (result.changed && safe->onCellContentChanged) safe->onCellContentChanged();
                    return;
                }
                if (choice == quickSliceBase + 99) {
                    const auto result = command::quickSliceAtAttacks(c, clip);
                    safe->setImportStatus(result.ok ? "Added the sampler; finding its attacks: " + name : result.error, {});
                    if (result.changed && safe->onCellContentChanged) safe->onCellContentChanged();
                    return;
                }
                if (choice > quickSliceBase && choice <= quickSliceBase + rack_channel::maxSlices) {
                    const auto result = command::quickSliceToRack(c, clip, choice - quickSliceBase);
                    safe->setImportStatus(result.ok ? "Added " + juce::String(choice - quickSliceBase) + " slice channels: " + name : result.error, {});
                    if (result.changed && safe->onCellContentChanged) safe->onCellContentChanged();
                    return;
                }
                if (choice == quickResynthesis) {
                    const auto result = command::quickResynthesisToRack(c, clip);
                    safe->setImportStatus(result.ok ? "Added a resynthesis channel: " + name : result.error, {});
                    if (result.changed && safe->onCellContentChanged) safe->onCellContentChanged();
                    return;
                }
                const bool granular = choice == quickGranular;
                const auto result = command::quickSampleToRack(c, clip, granular);
                const auto status = granular ? "Added granular sampler channel: " : "Added sampler channel: ";
                safe->setImportStatus(result.ok ? juce::String(status) + name : result.error, {});
                if (result.changed && safe->onCellContentChanged) safe->onCellContentChanged();
                return;
            }
            if (choice == disableClipFollow
                || (choice >= clipFollowActionBase && choice <= clipFollowBarsBase + SceneFollow::maxBars)
                || (choice >= clipFollowBBase && choice < clipFollowBBase + static_cast<int>(followActions.size()))
                || (choice >= clipFollowChanceBase && choice <= clipFollowChanceBase + 100)) {
                const auto& now = c.document();
                if (now.identityScope != scope || !now.isValidCell(track, scene) || now.cellClip(track, scene) != ownerClip) {
                    safe->setImportStatus("That cell changed while the menu was open. Open the menu again.", {}); return;
                }
                auto follow = now.clipFollow(track, scene);
                if (choice == disableClipFollow) {
                    if (!follow.follows()) return;
                    follow = SceneFollow{FollowAction::none, follow.bars};
                } else if (choice >= clipFollowChanceBase) {
                    follow.chanceA = choice - clipFollowChanceBase;
                    if (follow.actionB == FollowAction::none && follow.action == FollowAction::none) return;
                } else if (choice >= clipFollowBBase) {
                    follow.actionB = followActions[static_cast<std::size_t>(choice - clipFollowBBase)];
                    if (follow.action == FollowAction::none && follow.actionB != FollowAction::none && follow.chanceA == 100) follow.chanceA = 50;
                } else if (choice < clipFollowActionBase + static_cast<int>(followActions.size())) follow.action = followActions[static_cast<std::size_t>(choice - clipFollowActionBase)];
                else if (choice > clipFollowBarsBase) {
                    follow.bars = choice - clipFollowBarsBase;
                    if (follow.action == FollowAction::none) follow.action = FollowAction::next;   // choosing a length means following on
                } else return;
                safe->executeTrackCommand(command::SetClipFollowAction{track, scene, follow.action, follow.bars, follow.actionB, follow.chanceA});
                return;
            }
            if (choice == clipLaunchLegato || (choice >= clipLaunchQuantBase && choice < clipLaunchQuantBase + static_cast<int>(launchQuantizationChoices.size()))
                || (choice >= clipLaunchModeBase && choice < clipLaunchModeBase + static_cast<int>(launchModes.size()))) {
                const auto& now = c.document();
                if (now.identityScope != scope || !now.isValidCell(track, scene) || now.cellClip(track, scene) != ownerClip) {
                    safe->setImportStatus("That cell changed while the menu was open. Open the menu again.", {}); return;
                }
                auto launch = now.clipLaunch(track, scene);
                if (choice == clipLaunchLegato) launch.legato = !launch.legato;
                else if (choice >= clipLaunchModeBase) launch.mode = launchModes[static_cast<std::size_t>(choice - clipLaunchModeBase)];
                else launch.quantization = launchQuantizationChoices[static_cast<std::size_t>(choice - clipLaunchQuantBase)];
                safe->executeTrackCommand(command::SetClipLaunch{track, scene, launch.quantization, launch.mode, launch.legato});
                return;
            }
            if (choice == cancelAudioLoopId) { if (safe->onCancelAudioLoop) safe->onCancelAudioLoop(); return; }
            if (choice == finishAudioOverdubId) { if (safe->onFinishAudioOverdub) safe->onFinishAudioOverdub(); return; }
            if (choice == overdubAudioLoopId || choice == overdubUntilStoppedId) {
                if (safe->onOverdubAudioLoop) safe->onOverdubAudioLoop(track, scene, choice == overdubUntilStoppedId);
                return;
            }
            if (choice > recordAudioLoopBase && choice <= recordAudioLoopBase + 16) {
                if (safe->onRecordAudioLoop) safe->onRecordAudioLoop(track, scene, choice - recordAudioLoopBase);
                return;
            }
            if (choice == audioToMidi || choice == drumsToMidi || choice == chordsToMidi) {
                const auto made = choice == chordsToMidi ? command::chordsToMidi(c, track, scene) : command::audioToMidi(c, track, scene, choice == drumsToMidi);
                safe->setImportStatus(made.result.ok ? "Wrote " + juce::String(made.notes) + (made.notes == 1 ? " note" : " notes") + " to scene "
                                                         + juce::String(made.scene + 1) + (made.truncated ? " (the first 16 bars)." : ".") + " One Undo removes the clip."
                                                     : made.result.error, {});
                if (made.result.changed) safe->structureChanged(false);
                return;
            }
            if (choice == tempoFromClip) {
                const auto found = command::tempoFromClip(c, track, scene);
                if (!found.result.ok) { safe->setImportStatus(found.result.error, {}); return; }
                const auto& t = *found.tempo;
                const auto heard = "Heard " + juce::String(t.detected, 1) + " BPM" + (t.bars > 0 ? ", a " + juce::String(t.bars) + "-bar loop" + " at " + juce::String(t.bpm, 2) : juce::String{});
                safe->setImportStatus(heard + (found.result.changed ? ". Project tempo set to " + juce::String(found.bpm) + " BPM; one Undo restores it."
                                                                    : ". The project is already at " + juce::String(found.bpm) + " BPM.")
                                          + " It can be off by half or double, so check by ear.", {});
                if (found.result.changed) safe->structureChanged(false);
                return;
            }
            if (choice == extractAudioGroove) {
                if (!safe->onAddGrooveToPool) return;
                const auto clip = c.document().clip(track, scene);
                if (!clip.isAudioClip() || clip.audio == nullptr) { safe->setImportStatus("That cell has no audio.", {}); return; }
                const auto extracted = groove::extractFromClip(*clip.audio, c.document().bpm);
                if (!extracted.value) { safe->setImportStatus(extracted.error, {}); return; }
                auto name = clip.audioFileName.trim();
                if (name.isEmpty()) name = juce::File(clip.audioFilePath).getFileNameWithoutExtension();
                if (name.isEmpty()) name = "Audio groove";
                if (!safe->onAddGrooveToPool(name, extracted.value->groove)) return;
                safe->setImportStatus("Heard " + juce::String(extracted.value->bpm, 1) + " BPM; added the groove to the Groove Pool. Commit or play it live from Create.", {});
                return;
            }
            if (choice == matchTempo) {
                if (!safe->generatedAudioFolder) return;
                const auto made = command::matchClipToTempo(c, track, scene, safe->generatedAudioFolder());
                safe->setImportStatus(made.result.ok ? "Heard " + juce::String(made.heard, 1) + " BPM" + (made.bars > 0 ? " (" + juce::String(made.bars) + " bars)" : juce::String{})
                                                           + "; the matched copy is in scene " + juce::String(made.scene + 1) + ". One Undo removes it."
                                                     : made.result.error, made.result.ok ? made.file.getFullPathName() : juce::String{});
                if (made.result.changed) safe->structureChanged(false);
                return;
            }
            if (choice >= cleanSampleBase && choice < cleanSampleBase + sample_clean::presetCount) {
                if (!safe->generatedAudioFolder) return;
                const auto made = command::cleanSampleClip(c, track, scene, safe->generatedAudioFolder(), static_cast<sample_clean::Preset>(choice - cleanSampleBase));
                safe->setImportStatus(made.result.ok ? "Cleaned copy in scene " + juce::String(made.scene + 1) + ". The original is kept. One Undo removes it."
                                                     : made.result.error, made.result.ok ? made.file.getFullPathName() : juce::String{});
                if (made.result.changed) safe->structureChanged(false);
                return;
            }
            if (choice == pitchCorrect) {
                if (!safe->generatedAudioFolder) return;
                const auto made = command::pitchCorrectClip(c, track, scene, safe->generatedAudioFolder());
                safe->setImportStatus(made.result.ok ? "Pitch-corrected copy in scene " + juce::String(made.scene + 1) + ". One Undo removes it."
                                                     : made.result.error, made.result.ok ? made.file.getFullPathName() : juce::String{});
                if (made.result.changed) safe->structureChanged(false);
                return;
            }
            if (choice == editVelocityEnvelope || choice == editCcEnvelope) {
                safe->askMidiEnvelope(track, scene, choice == editVelocityEnvelope
                    ? timeline::ClipEnvelopeTarget::velocity : timeline::ClipEnvelopeTarget::cc);
                return;
            }
            if (choice == editNotePitch) { safe->askNotePitch(track, scene, audio); return; }
            if (choice == editNoteTiming) { safe->askNoteTiming(track, scene, audio); return; }
            if (choice == editAudioClip) { safe->openClipEditor(track, scene, audio); return; }
            if (choice == transposeAudio) { safe->askAudioPitch(track, scene, audio); return; }
            if (choice == denoiseAudio) { safe->askDenoise(track, scene, audio); return; }
            if (choice == loopAudio) {
                const auto clip = c.document().clip(track, scene);
                safe->executeTrackCommand(command::SetClipAudioLoop{track, scene, !clip.audioLoop});
                return;
            }
            if (choice == sliceToPads) {
                const auto clip = c.document().clip(track, scene);
                if (clip.audio != audio || clip.audioFilePath != path) { safe->setImportStatus("The audio or track changed while the menu was open. Open the menu again.", {}); return; }
                const auto result = command::CommandEngine(c).execute(command::SliceClipToDrumPads{track, scene});
                if (!result.ok) safe->setImportStatus(result.error, {});
                else if (result.changed) c.sessionAudioSliced();
                return;
            }
            if (moving) {
                const auto target = moveTargets[static_cast<std::size_t>(choice - 2000)]; const auto& now = c.document();
                if (!now.isValidCell(target.track, target.scene) || now.tracks[static_cast<std::size_t>(target.track)].id != target.trackId
                    || now.scenes[static_cast<std::size_t>(target.scene)].id != target.sceneId || now.cellClip(target.track, target.scene)) {
                    safe->setImportStatus("That destination changed while the menu was open. Open the menu again.", {}); return;
                }
                const auto result = command::CommandEngine(c).execute(command::MoveClip{track, scene, target.track, target.scene});
                if (!result.ok) { safe->setImportStatus(result.error, {}); return; }
                changed = result.changed;
            }
            if (choice == 1) { if (c.copyCell(track, scene)) safe->setImportStatus("Copied Track " + juce::String(track + 1) + ", Scene " + juce::String(scene + 1) + ". Select a cell and paste a copy or a linked clip.", {}); return; }
            if (choice == 2) changed = command::CommandEngine(c).execute(command::PasteClip{track, scene}).changed;
            if (choice == 3) changed = command::CommandEngine(c).execute(command::PasteLinkedClip{track, scene}).changed;
            if(choice==4 || choice==6 || choice==7) {
                const auto& now=c.document();
                if(choice==6) changed=command::CommandEngine(c).execute(command::CreateClip{track,scene}).changed;
                else if(choice==7) {
                    int target=-1;for(int n=1;n<now.sceneCount();++n){const int s=(scene+n)%now.sceneCount();if(!now.cellClip(track,s) && command::refusal(now, command::DuplicateClip{track,scene,track,s}).isEmpty()){target=s;break;}}
                    if(target>=0)changed=command::CommandEngine(c).execute(command::DuplicateClip{track,scene,track,target}).changed;
                } else changed=command::CommandEngine(c).execute(command::MakeClipUnique{track,scene}).changed;
            }
            if (choice == 5)
                changed = command::CommandEngine(c).batch({command::PlaceSongClip{track, scene, std::max<std::int64_t>(0, safe->engine.timelinePosition.load())}},
                                                          song_clip::placesPattern(c.document(), track, scene) ? "Place pattern" : "Place clip").changed;
            if (choice >= 1000 && choice < 1000 + static_cast<int>(rackIds.size()))
                changed = command::CommandEngine(c).execute(command::AssignRackClip{track, scene, rackIds[static_cast<std::size_t>(choice - 1000)]}).changed;
            if (!changed) { safe->setImportStatus("Nothing changed: that cell cannot take it (it may be frozen, recording or already linked).", {}); return; }
            safe->setImportStatus(moving ? "Moved the Session clip to its new cell." : choice >= 1000 ? "Assigned a shared rack source. Each assigned row can launch its own occurrence; the source's channels keep their routing."
                                  : choice == 5 ? "Placed the shared rack source in Song."
                                  : choice == 6 ? "Created an empty MIDI clip." : choice == 7 ? "Duplicated clip into a free cell; its edits are independent."
                                  : choice == 2 ? "Pasted an independent copy." : choice == 3 ? "Pasted a linked clip: editing it edits every linked cell."
                                  : "The clip is unique again: its edits are its own.", {});
            if (moving && safe->onSelectionChanged) safe->onSelectionChanged();
            if (safe->onCellContentChanged) safe->onCellContentChanged();
            safe->refreshSelectedClip();
            safe->refreshClips();
        };
        if (linkMenuLauncher) { linkMenuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&linkClip), std::move(done));
    }
    std::function<void()> onSelectionChanged;           // selected clip changed
    // A clip or scene was launched; `started` says whether that started the stopped transport (it does not
    // while the Song or a count-in is what plays).
    std::function<void(bool started)> onLaunched;
    std::function<void()> onClearClip;                  // refresh after the selected clip was cleared (already committed)
    void askMidiEnvelope(int track, int scene, timeline::ClipEnvelopeTarget target) {
        const auto& doc = controller.document();
        if (!doc.isValidCell(track, scene) || !controller.canEditMidiClips()
            || doc.tracks[static_cast<std::size_t>(track)].settings.frozen()) return;
        const auto cell = doc.cellClip(track, scene);
        const auto source = doc.clip(track, scene);
        if (!cell || source.isAudioClip() || source.rackClip != 0) return;

        const bool velocity = target == timeline::ClipEnvelopeTarget::velocity;
        const auto& existing = velocity ? source.pattern->velocityEnvelope : source.pattern->ccEnvelope;
        const auto length = static_cast<std::int64_t>(source.pattern->loopSteps) * PianoRollPattern::ticksPerStep;
        juce::String text;
        for (const auto& point : existing.points) {
            if (text.isNotEmpty()) text += ", ";
            // Round-trip a float through the text field without changing it on Apply.
            text += juce::String(point.tick) + ":" + juce::String(editorNumber::formatPoint(point.value));
        }
        const auto title = velocity ? "Velocity envelope" : "CC envelope";
        juce::Component::SafePointer<SessionView> safe(this);
        auto apply = [safe, track, scene, cell, scope = doc.identityScope, original = source.pattern, target, length]
            (const juce::String& points, const juce::String& repeat, const juce::String& controllerText) {
                if (!safe) return;
                const auto& current = safe->controller.document();
                if (current.identityScope != scope || !current.isValidCell(track, scene)
                    || current.cellClip(track, scene) != cell || current.clip(track, scene).pattern != original
                    || current.clip(track, scene).isAudioClip() || current.clip(track, scene).rackClip != 0
                    || !safe->controller.canEditMidiClips() || current.tracks[static_cast<std::size_t>(track)].settings.frozen()) {
                    safe->setImportStatus("That MIDI clip changed. Open the clip menu again.", {}); return;
                }
                auto envelope = MidiClipEnvelope::parse(points.toStdString(), repeat.toStdString(), target, length);
                if (!envelope) {
                    safe->setImportStatus("Enter up to 64 increasing tick:value pairs within the clip or repeat length. Clear the points and set repeat to zero to remove the envelope.", {});
                    return;
                }
                auto edited = std::make_shared<PianoRollPattern>(*original);
                const bool velocity = target == timeline::ClipEnvelopeTarget::velocity;
                if (!velocity) {
                    const auto number = controllerText.trim();
                    if (number.isEmpty() || !number.containsOnly("0123456789") || !timeline::validEnvelopeController(number.getIntValue())) {
                        safe->setImportStatus("Enter a controller number from 0 to 119.", {}); return;
                    }
                    edited->ccController = number.getIntValue();
                }
                (velocity ? edited->velocityEnvelope : edited->ccEnvelope) = std::move(*envelope);
                const auto result = command::CommandEngine(safe->controller).batch(
                    {command::SetClipNotes{track, scene, edited}}, velocity ? "Edit velocity envelope" : "Edit CC envelope");
                if (!result.ok) safe->setImportStatus(result.error, {});
                else if (result.changed) {
                    safe->setImportStatus("MIDI clip envelope updated.", {});
                    if (safe->onCellContentChanged) safe->onCellContentChanged();
                }
            };
        if (midiEnvelopePrompt) {
            midiEnvelopePrompt(title, text, juce::String(existing.repeat), velocity ? juce::String{} : juce::String(source.pattern->ccController), std::move(apply));
            return;
        }
        auto* dialog = new juce::AlertWindow(title,
            velocity ? "Scale note velocity from 0 to 2. One is the written velocity."
                     : "Set the controller's position from 0 to 1.",
            juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("points", text, "Tick:value pairs, separated by commas (960 ticks/beat)");
        dialog->addTextEditor("repeat", juce::String(existing.repeat), "Repeat in ticks (0 follows clip)");
        dialog->getTextEditor("points")->setInputRestrictions(4096, "0123456789.,: +-eE");
        dialog->getTextEditor("repeat")->setInputRestrictions(8, "0123456789");
        if (!velocity) {
            dialog->addTextEditor("controller", juce::String(source.pattern->ccController), "Controller number (1 mod wheel, 11 expression, 74 brightness)");
            dialog->getTextEditor("controller")->setInputRestrictions(3, "0123456789");
        }
        dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        dialog->enterModalState(true, juce::ModalCallbackFunction::create(
            [dialog, apply = std::move(apply)](int choice) {
                if (choice == 1) apply(dialog->getTextEditorContents("points"), dialog->getTextEditorContents("repeat"), dialog->getTextEditorContents("controller"));
            }), true);
    }

    std::function<void(const juce::String&, const juce::String&, const juce::String&, const juce::String&,
        std::function<void(const juce::String&, const juce::String&, const juce::String&)>)> midiEnvelopePrompt;
    // PITCH-01 part 2: the notes found in an audio clip, each with a slider for how far to move it (semitones).
    struct NotePitchRows : juce::Component {
        NotePitchRows(const std::vector<pitch_notes::Note>& found, double rate) : notes(found) {
            for (std::size_t i = 0; i < notes.size(); ++i) {
                auto label = std::make_unique<juce::Label>();
                const int midi = static_cast<int>(std::lround(notes[i].midi));
                const int cents = static_cast<int>(std::lround((notes[i].midi - midi) * 100.0));
                const int swing = pitch_notes::swingCents(notes[i]);
                label->setText(juce::String(i + 1) + ".  " + juce::MidiMessage::getMidiNoteName(midi, true, true, 3) + (cents == 0 ? juce::String{} : (cents > 0 ? " +" : " ") + juce::String(cents) + " c")
                               + "   " + juce::String(static_cast<double>(notes[i].start) / rate, 2) + " - " + juce::String(static_cast<double>(notes[i].end) / rate, 2) + " s"
                               + (swing > 0 ? "   swing " + juce::String(swing) + " c" : juce::String{}), juce::dontSendNotification);
                auto slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
                slider->setRange(-pitch_notes::maxSemitones, pitch_notes::maxSemitones, 0.01);
                slider->setDoubleClickReturnValue(true, 0.0);
                slider->setValue(0.0, juce::dontSendNotification);
                slider->setTextValueSuffix(" st");
                slider->setName("Note " + juce::String(i + 1) + " semitones");
                auto depth = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
                depth->setRange(0.0, pitch_notes::maxVibrato * 100.0, 1.0);
                depth->setDoubleClickReturnValue(true, 100.0);
                depth->setValue(100.0, juce::dontSendNotification);
                depth->setTextValueSuffix("% vib");
                depth->setName("Note " + juce::String(i + 1) + " vibrato depth");
                auto formant = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
                formant->setRange(-pitch_notes::maxFormant, pitch_notes::maxFormant, 0.01);
                formant->setDoubleClickReturnValue(true, 0.0);
                formant->setValue(0.0, juce::dontSendNotification);
                formant->setTextValueSuffix(" st fmt");
                formant->setName("Note " + juce::String(i + 1) + " formant semitones");
                formant->setTooltip("Moves the note's formants (its vowel colour) without its pitch: up is smaller and brighter, down is larger and darker");
                addAndMakeVisible(*label); addAndMakeVisible(*slider); addAndMakeVisible(*depth); addAndMakeVisible(*formant);
                labels.push_back(std::move(label)); sliders.push_back(std::move(slider)); vibratos.push_back(std::move(depth)); formants.push_back(std::move(formant));
            }
            setSize(900, static_cast<int>(notes.size()) * rowHeight);
        }
        void resized() override {
            for (std::size_t i = 0; i < sliders.size(); ++i) {
                auto row = getLocalBounds().withTrimmedTop(static_cast<int>(i) * rowHeight).removeFromTop(rowHeight).reduced(2);
                labels[i]->setBounds(row.removeFromLeft(280));
                sliders[i]->setBounds(row.removeFromLeft(row.getWidth() / 3));
                vibratos[i]->setBounds(row.removeFromLeft(row.getWidth() / 2));
                formants[i]->setBounds(row);
            }
        }
        std::vector<pitch_notes::Edit> edits() const {
            std::vector<pitch_notes::Edit> out;
            for (std::size_t i = 0; i < notes.size(); ++i) {
                const double semitones = sliders[i]->getValue(), vibrato = vibratos[i]->getValue() / 100.0, formant = formants[i]->getValue();
                if (std::abs(semitones) > 1e-9 || std::abs(vibrato - 1.0) > 1e-9 || std::abs(formant) > 1e-9) out.push_back({notes[i].start, notes[i].end, semitones, vibrato, formant});
            }
            return out;
        }
        static constexpr int rowHeight = 28;
        std::vector<pitch_notes::Note> notes;
        std::vector<std::unique_ptr<juce::Label>> labels;
        std::vector<std::unique_ptr<juce::Slider>> sliders, vibratos, formants;
    };

    // PARITY-39: the same notes, each with a slider for how far to move it in time (milliseconds, later is positive).
    struct NoteTimingRows : juce::Component {
        NoteTimingRows(const std::vector<pitch_notes::Note>& found, double rate) : notes(found), sampleRate(rate) {
            for (std::size_t i = 0; i < notes.size(); ++i) {
                auto label = std::make_unique<juce::Label>();
                const int midi = static_cast<int>(std::lround(notes[i].midi));
                label->setText(juce::String(i + 1) + ".  " + juce::MidiMessage::getMidiNoteName(midi, true, true, 3)
                               + "   " + juce::String(static_cast<double>(notes[i].start) / rate, 2) + " - " + juce::String(static_cast<double>(notes[i].end) / rate, 2) + " s", juce::dontSendNotification);
                auto slider = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
                slider->setRange(-pitch_notes::maxShiftSeconds * 1000.0, pitch_notes::maxShiftSeconds * 1000.0, 1.0);
                slider->setDoubleClickReturnValue(true, 0.0);
                slider->setValue(0.0, juce::dontSendNotification);
                slider->setTextValueSuffix(" ms");
                slider->setName("Note " + juce::String(i + 1) + " milliseconds");
                auto length = std::make_unique<juce::Slider>(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
                length->setRange(50.0, 200.0, 1.0);
                length->setDoubleClickReturnValue(true, 100.0);
                length->setValue(100.0, juce::dontSendNotification);
                length->setTextValueSuffix("% long");
                length->setName("Note " + juce::String(i + 1) + " length");
                addAndMakeVisible(*label); addAndMakeVisible(*slider); addAndMakeVisible(*length);
                labels.push_back(std::move(label)); sliders.push_back(std::move(slider)); lengths.push_back(std::move(length));
            }
            setSize(640, static_cast<int>(notes.size()) * rowHeight);
        }
        void resized() override {
            for (std::size_t i = 0; i < sliders.size(); ++i) {
                auto row = getLocalBounds().withTrimmedTop(static_cast<int>(i) * rowHeight).removeFromTop(rowHeight).reduced(2);
                labels[i]->setBounds(row.removeFromLeft(190));
                sliders[i]->setBounds(row.removeFromLeft(row.getWidth() / 2));
                lengths[i]->setBounds(row);
            }
        }
        std::vector<pitch_notes::TimingEdit> edits() const {
            std::vector<pitch_notes::TimingEdit> out;
            for (std::size_t i = 0; i < notes.size(); ++i) {
                const auto frames = static_cast<std::int64_t>(std::llround(sliders[i]->getValue() * 0.001 * sampleRate));
                const auto length = static_cast<std::int64_t>(notes[i].end - notes[i].start);
                const auto grow = std::clamp(static_cast<std::int64_t>(std::llround(static_cast<double>(length) * (lengths[i]->getValue() - 100.0) / 100.0)), -(length / 2), length);
                if (frames != 0 || grow != 0) out.push_back({notes[i].start, notes[i].end, frames, grow});
            }
            return out;
        }
        static constexpr int rowHeight = 28;
        std::vector<pitch_notes::Note> notes;
        double sampleRate{};
        std::vector<std::unique_ptr<juce::Label>> labels;
        std::vector<std::unique_ptr<juce::Slider>> sliders, lengths;
    };

    // PARITY-39: the audio clip editor, in its own window. Saving makes a new clip, if the cell still holds this audio.
    void openClipEditor(int track, int scene, const std::shared_ptr<const SessionAudioClip>& source) {
        const auto& doc = controller.document();
        if (!doc.isValidCell(track, scene) || !source || doc.clip(track, scene).audio != source) {
            setImportStatus("The audio changed. Open the clip menu again.", {});
            return;
        }
        if (!clip_edit::readable(*source)) {
            setImportStatus("The audio editor needs the clip's audio decoded in memory, at most two minutes long.", {});
            return;
        }
        const auto cell = doc.cellClip(track, scene);
        const auto scope = doc.identityScope;
        auto editor = std::make_unique<ClipEditorView>(source);
        juce::Component::SafePointer<SessionView> safe(this);
        editor->onSave = [safe, track, scene, source, cell, scope](std::shared_ptr<SessionAudioClip> edited) -> juce::String {
            if (!safe || !safe->generatedAudioFolder) return "The Session view is closed.";
            const auto& current = safe->controller.document();
            if (current.identityScope != scope || !current.isValidCell(track, scene)
                || current.cellClip(track, scene) != cell || current.clip(track, scene).audio != source)
                return "The clip this editor opened on has changed. Close the editor and open it again.";
            const auto made = command::saveEditedClip(safe->controller, track, scene, safe->generatedAudioFolder(), std::move(edited));
            if (!made.result.ok) return made.result.error;
            safe->setImportStatus("Edited copy in scene " + juce::String(made.scene + 1) + ". One Undo removes it.", made.file.getFullPathName());
            if (made.result.changed) safe->structureChanged(false);
            return {};
        };
        const juce::String title = "Edit audio: " + juce::File::createFileWithoutCheckingPath(doc.clip(track, scene).audioFilePath).getFileName();
        if (windowLauncher) { windowLauncher(std::move(editor), title); return; }
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(editor.release());
        options.dialogTitle = title;
        options.dialogBackgroundColour = getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId);
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.launchAsync();
    }

    void askNoteTiming(int track, int scene, const std::shared_ptr<const SessionAudioClip>& source) {
        const auto& doc = controller.document();
        if (!doc.isValidCell(track, scene) || !source || doc.clip(track, scene).audio != source) {
            setImportStatus("The audio changed. Open the clip menu again.", {});
            return;
        }
        if (source->streamed() || source->keyZones || static_cast<double>(source->frames) / source->sampleRate > pitch_notes::maxSeconds) {
            setImportStatus("Note timing editing needs the clip's audio decoded in memory, at most one minute long.", {});
            return;
        }
        const auto notes = pitch_notes::detect(*source);
        if (notes.empty()) {
            setImportStatus("No notes were found in that clip. Note editing reads one voice or instrument at a time.", {});
            return;
        }
        const auto cell = doc.cellClip(track, scene);
        const auto scope = doc.identityScope;
        auto* dialog = new juce::AlertWindow("Edit note timing", "Move notes earlier (negative) or later (positive) in milliseconds, or make them 50 to 200% as long. Double-click a slider to reset it. The place a note leaves falls silent. The result is a new clip; the original stays.",
                                             juce::MessageBoxIconType::NoIcon, this);
        auto* rows = new NoteTimingRows(notes, source->sampleRate);
        auto* view = new juce::Viewport();
        view->setViewedComponent(rows, true);
        view->setSize(660, std::min(rows->getHeight() + 2, 8 * NoteTimingRows::rowHeight));
        view->setScrollBarsShown(true, false);
        dialog->addCustomComponent(view);
        dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SessionView> safe(this);
        juce::Component::SafePointer<NoteTimingRows> safeRows(rows);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, safeRows, track, scene, source, cell, scope](int choice) {
            if (!safe || !safeRows || choice != 1 || !safe->generatedAudioFolder) return;
            const auto& current = safe->controller.document();
            if (current.identityScope != scope || !current.isValidCell(track, scene)
                || current.cellClip(track, scene) != cell || current.clip(track, scene).audio != source) {
                safe->setImportStatus("The audio changed. Open the clip menu again.", {});
                return;
            }
            const auto edits = safeRows->edits();
            if (edits.empty()) { safe->setImportStatus("No note was changed.", {}); return; }
            const auto made = command::editNoteTiming(safe->controller, track, scene, safe->generatedAudioFolder(), edits);
            safe->setImportStatus(made.result.ok ? "Edited copy in scene " + juce::String(made.scene + 1) + ". One Undo removes it." : made.result.error,
                                  made.result.ok ? made.file.getFullPathName() : juce::String{});
            if (made.result.changed) safe->structureChanged(false);
        }), true);
    }

    void askNotePitch(int track, int scene, const std::shared_ptr<const SessionAudioClip>& source) {
        const auto& doc = controller.document();
        if (!doc.isValidCell(track, scene) || !source || doc.clip(track, scene).audio != source) {
            setImportStatus("The audio changed. Open the clip menu again.", {});
            return;
        }
        if (source->streamed() || source->keyZones || static_cast<double>(source->frames) / source->sampleRate > pitch_notes::maxSeconds) {
            setImportStatus("Note pitch editing needs the clip's audio decoded in memory, at most one minute long.", {});
            return;
        }
        const auto notes = pitch_notes::detect(*source);
        if (notes.empty()) {
            setImportStatus("No notes were found in that clip. Note editing reads one voice or instrument at a time.", {});
            return;
        }
        const auto cell = doc.cellClip(track, scene);
        const auto scope = doc.identityScope;
        auto* dialog = new juce::AlertWindow("Edit note pitch", "Move notes by semitones, set their vibrato depth from 0 to 200%, or move their formants (vowel colour) without the pitch. Double-click a slider to reset it. The result is a new clip; the original stays.",
                                             juce::MessageBoxIconType::NoIcon, this);
        auto* rows = new NotePitchRows(notes, source->sampleRate);
        auto* view = new juce::Viewport();
        view->setViewedComponent(rows, true);
        view->setSize(920, std::min(rows->getHeight() + 2, 8 * NotePitchRows::rowHeight));
        view->setScrollBarsShown(true, false);
        dialog->addCustomComponent(view);
        dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SessionView> safe(this);
        juce::Component::SafePointer<NotePitchRows> safeRows(rows);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, safeRows, track, scene, source, cell, scope](int choice) {
            if (!safe || !safeRows || choice != 1 || !safe->generatedAudioFolder) return;
            const auto& current = safe->controller.document();
            if (current.identityScope != scope || !current.isValidCell(track, scene)
                || current.cellClip(track, scene) != cell || current.clip(track, scene).audio != source) {
                safe->setImportStatus("The audio changed. Open the clip menu again.", {});
                return;
            }
            const auto edits = safeRows->edits();
            if (edits.empty()) { safe->setImportStatus("No note was changed.", {}); return; }
            const auto made = command::editNotePitch(safe->controller, track, scene, safe->generatedAudioFolder(), edits);
            safe->setImportStatus(made.result.ok ? "Edited copy in scene " + juce::String(made.scene + 1) + ". One Undo removes it." : made.result.error,
                                  made.result.ok ? made.file.getFullPathName() : juce::String{});
            if (made.result.changed) safe->structureChanged(false);
        }), true);
    }
    // REQ-20 slice 2: which stretch of the clip is only noise, and how much to take out.
    void askDenoise(int track, int scene, const std::shared_ptr<const SessionAudioClip>& source) {
        const auto& doc = controller.document();
        if (!doc.isValidCell(track, scene) || !source || doc.clip(track, scene).audio != source || !generatedAudioFolder) {
            setImportStatus("The audio changed. Open the clip menu again.", {});
            return;
        }
        const auto cell = doc.cellClip(track, scene);
        const auto scope = doc.identityScope;
        const double seconds = static_cast<double>(source->frames) / source->sampleRate;
        auto* dialog = new juce::AlertWindow("Denoise", "Name a stretch of this clip that holds only the noise (a pause before the sound starts). Its spectrum is taken out of the whole clip into a new clip; the original stays.",
                                             juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("from", "0", "Noise starts at (seconds)");
        dialog->addTextEditor("to", juce::String(std::min(0.5, seconds), 2), "Noise ends at (seconds)");
        dialog->addTextEditor("amount", "60", "Amount (0 to 100 percent)");
        dialog->getTextEditor("from")->setInputRestrictions(8, "0123456789.");
        dialog->getTextEditor("to")->setInputRestrictions(8, "0123456789.");
        dialog->getTextEditor("amount")->setInputRestrictions(3, "0123456789");
        dialog->addButton("Denoise", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SessionView> safe(this);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, dialog, track, scene, source, cell, scope](int choice) {
            if (!safe || choice != 1) return;
            const auto& current = safe->controller.document();
            if (current.identityScope != scope || !current.isValidCell(track, scene)
                || current.cellClip(track, scene) != cell || current.clip(track, scene).audio != source || !safe->generatedAudioFolder) {
                safe->setImportStatus("The audio changed. Open the clip menu again.", {});
                return;
            }
            const auto made = command::denoiseClip(safe->controller, track, scene, safe->generatedAudioFolder(), dialog->getTextEditorContents("from").getDoubleValue(),
                                                   dialog->getTextEditorContents("to").getDoubleValue(), dialog->getTextEditorContents("amount").getDoubleValue() / 100.0);
            safe->setImportStatus(made.result.ok ? "Denoised copy in scene " + juce::String(made.scene + 1) + ". The original is kept. One Undo removes it."
                                                 : made.result.error, made.result.ok ? made.file.getFullPathName() : juce::String{});
            if (made.result.changed) safe->structureChanged(false);
        }), true);
    }

    void askAudioPitch(int track, int scene, const std::shared_ptr<const SessionAudioClip>& source) {
        const auto& doc = controller.document();
        if (!doc.isValidCell(track, scene) || !source || doc.clip(track, scene).audio != source) {
            setImportStatus("The audio changed. Open the clip menu again.", {});
            return;
        }
        const auto cell = doc.cellClip(track, scene);
        const auto scope = doc.identityScope;
        const auto initial = doc.clip(track, scene).audioPitch;
        auto* dialog = new juce::AlertWindow("Transpose and detune", "Change the clip pitch and keep its original duration.",
                                             juce::MessageBoxIconType::NoIcon, this);
        dialog->addTextEditor("transpose", juce::String(initial.semitones), "Transpose (-24 to 24 semitones)");
        dialog->addTextEditor("detune", juce::String(initial.cents), "Detune (-100 to 100 cents)");
        dialog->getTextEditor("transpose")->setInputRestrictions(3, "-0123456789");
        dialog->getTextEditor("detune")->setInputRestrictions(4, "-0123456789");
        dialog->addButton("Apply", 1, juce::KeyPress(juce::KeyPress::returnKey));
        dialog->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SessionView> safe(this);
        dialog->enterModalState(true, juce::ModalCallbackFunction::create([safe, dialog, track, scene, source, cell, scope](int choice) {
            if (!safe || choice != 1) return;
            const auto& current = safe->controller.document();
            if (current.identityScope != scope || !current.isValidCell(track, scene)
                || current.cellClip(track, scene) != cell || current.clip(track, scene).audio != source) {
                safe->setImportStatus("The audio changed. Open the clip menu again.", {});
                return;
            }
            const auto transpose = dialog->getTextEditorContents("transpose");
            const auto detune = dialog->getTextEditorContents("detune");
            const SessionClipPitch pitch{transpose.getIntValue(), detune.getIntValue()};
            if (!pitch.valid() || juce::String(pitch.semitones) != transpose || juce::String(pitch.cents) != detune) {
                safe->setImportStatus("Enter whole numbers from -24 to 24 semitones and -100 to 100 cents.", {});
                return;
            }
            safe->controller.prepareSessionAudioPitch(track, scene, pitch);
        }), true);
    }

    std::function<void()> onRelinkAudio;                // choose a folder to search for missing audio
    std::function<void()> onTitleChanged;               // header subtitle text changed
    std::function<void()> onStructureChanged;           // tracks/scenes added, removed, renamed or moved
    // Optional presenter for deterministic UI tests and alternative menu hosts.
    // The native asynchronous popup remains the default.
    std::function<void(juce::PopupMenu, std::function<void(int)>)> trackMenuLauncher, sceneMenuLauncher;
    std::function<void(const juce::String&, const juce::String&, std::function<void(const juce::String&)>)> notePrompt;   // REQ-13; tests
    juce::File colourOnRenameFile;   // REQ-12: set by the host; the option is on while this file exists
    bool colourOnRename{false};
    std::function<void(const juce::String&, const juce::String&, std::function<void(const juce::String&)>)> namePrompt;
    std::function<void(int, bool)> onTrackMixEdited;    // legacy host hook; Session controls now use commands
    std::function<void(int)> onTrackMixCommandExecuted; // mixer command already committed; refresh only

    // LIVE-04: a grid with more cells than this only has buttons for the cells in view.
    static constexpr int eagerClipCells = 1024;
    int madeClipCount() const {
        int made = 0;
        for (const auto& button : clipButtons) made += button != nullptr ? 1 : 0;
        return made;
    }

private:
    SessionClipButton& makeClipButton(int track, int scene) {
        const auto& d = controller.document();
        auto button = std::make_unique<SessionClipButton>();
        const auto& trackName = d.tracks[static_cast<std::size_t>(track)].name;
        button->setName("Launch track " + juce::String(track + 1) + " scene " + juce::String(scene + 1));
        button->setTooltip(trackName + ", " + d.scenes[static_cast<std::size_t>(scene)].name
                           + ": click to launch, right-click to edit");
        // Trigger and toggle pads act on the click; gate and repeat pads on the press, and gate lets go on the release.
        const auto heldMode = [this, track, scene] {
            const auto mode = controller.document().clipLaunch(track, scene).mode;
            return mode == LaunchMode::gate || mode == LaunchMode::repeat;
        };
        button->onClick = [this, track, scene, heldMode] {
            if (heldMode()) return;
            controller.pressClip(track, scene);
            launched();
            selectionChanged();
        };
        button->onPress = [this, track, scene, heldMode] {
            if (!heldMode()) return;
            controller.pressClip(track, scene);
            launched();
            selectionChanged();
        };
        button->onRelease = [this, track, scene] { controller.releaseClip(track, scene); };
        button->onRightClick = [this, track, scene] {
            controller.selectClip(track, scene);
            selectionChanged();
            if (onEditClip) onEditClip(track, scene);
        };
        gridContent.addAndMakeVisible(*button);
        auto& slot = clipButtons[static_cast<std::size_t>(scene * d.trackCount() + track)];
        slot = std::move(button);
        placeClipButton(track, scene, *slot);
        return *slot;
    }

    void placeClipButton(int track, int scene, juce::Button& button) const {
        button.setBounds(scene * (currentSceneWidth + gap), track * (rowHeight + gap), currentSceneWidth, rowHeight);
    }

    // Creates the buttons that scrolled into view and drops those that left it, except one being held or focused.
    void showVisibleClips() {
        if (!virtualGrid) return;
        const auto& d = controller.document();
        const int tracks = d.trackCount(), scenes = d.sceneCount();
        if (static_cast<int>(clipButtons.size()) != tracks * scenes) return;   // a rebuild is on its way
        const auto view = viewport.getViewArea();
        const int firstTrack = view.getY() / (rowHeight + gap) - 1, lastTrack = view.getBottom() / (rowHeight + gap) + 1;
        const int firstScene = view.getX() / (currentSceneWidth + gap) - 1, lastScene = view.getRight() / (currentSceneWidth + gap) + 1;
        bool made = false;
        for (int scene = 0; scene < scenes; ++scene)
            for (int track = 0; track < tracks; ++track) {
                auto& slot = clipButtons[static_cast<std::size_t>(scene * tracks + track)];
                if (track >= firstTrack && track <= lastTrack && scene >= firstScene && scene <= lastScene) {
                    if (slot == nullptr) { makeClipButton(track, scene); made = true; }
                } else if (slot != nullptr && !slot->isDown() && !slot->hasKeyboardFocus(true)) {
                    slot.reset();
                }
            }
        if (made) refreshClips();
    }

public:
    // Rebuild the clip and scene buttons after the grid's shape changes.
    void rebuildGrid() {
        const auto& d = controller.document();
        gridBuiltAt = controller.changeSerial();
        clipButtons.clear();
        sceneButtons.clear();
        for (int scene = 0; scene < d.sceneCount(); ++scene) {
            auto sceneButton = std::make_unique<ContextGlyphButton>(ui::Glyph::play);
            sceneButton->setName("Launch scene " + juce::String(scene + 1));
            sceneButton->setButtonText(d.scenes[static_cast<std::size_t>(scene)].name);
            sceneButton->setTooltip("Launch every track's clip in " + d.scenes[static_cast<std::size_t>(scene)].name
                                    + ". Right-click to rename, duplicate, move or delete.");
            sceneButton->onClick = [this, scene] { handleControllerAction(scene); };
            sceneButton->onRightClick = [this, scene] { showSceneMenu(scene); };
            sceneStrip.addAndMakeVisible(*sceneButton);
            sceneButtons.push_back(std::move(sceneButton));
        }
        const int cells = d.trackCount() * d.sceneCount();
        clipButtons.resize(static_cast<std::size_t>(cells));
        virtualGrid = cells > eagerClipCells;
        if (!virtualGrid)
            for (int scene = 0; scene < d.sceneCount(); ++scene)
                for (int track = 0; track < d.trackCount(); ++track) makeClipButton(track, scene);
        addTrackButton.setEnabled(d.canAddTrack());
        addSceneButton.setEnabled(d.canAddScene());
        resized();
        refreshClips();
    }

    void refreshFromDocument() {
        launchTiming.setSelectedId(controller.document().launchQuantizationSteps == 4 ? 1 : 2, juce::dontSendNotification);
        refreshSelectedClip();
        repaint();
    }

    // After the selected clip's content or the selection changes.
    void refreshSelectedClip() {
        const auto& d = controller.document();
        const auto& clip = d.selectedClip();
        clearClip.setEnabled(static_cast<bool>(d.cellClip(d.selectedTrack, d.selectedScene)));
        removeAudio.setEnabled(clip.isAudioClip());
        audioWaveform.setClip(clip.audio.get(), clip.audioFileName, clip.audioFilePath,
            controller.currentFile(), clip.audioOffline());
        // The button only takes up room while something in the project is offline.
        const bool anyOffline = !controller.missingMedia().empty();
        if (relinkAudio.isVisible() != anyOffline) { relinkAudio.setVisible(anyOffline); resized(); }
        if (clip.audioOffline())
            setImportStatus("Audio offline: " + clip.audioFileName + ". Use Relink audio to search for it.", clip.audioFilePath);
        else if (!clip.hasAudio() && audioImportStatus.getText().isEmpty())
            audioImportStatus.setText("Selected clip: " + d.tracks[static_cast<std::size_t>(d.selectedTrack)].name
                + ", " + d.scenes[static_cast<std::size_t>(d.selectedScene)].name, juce::dontSendNotification);
        repaint(clipDetailBounds);
        trackStrip.repaint();
        refreshClips();
    }

    void setImportStatus(const juce::String& text, const juce::String& tooltip) {
        audioImportStatus.setText(text, juce::dontSendNotification);
        audioImportStatus.setTooltip(tooltip);
    }

    void setBusy(bool busy) { importAudio.setEnabled(!busy); }

    juce::String subtitle() const {
        const auto& d = controller.document();
        return juce::String(d.trackCount()) + (d.trackCount() == 1 ? " track" : " tracks") + dot()
            + juce::String(d.sceneCount()) + (d.sceneCount() == 1 ? " scene" : " scenes")
            + dot() + "launch on next " + (d.launchQuantizationSteps == 4 ? "beat" : "bar");
    }

    void cancelControllerLearn() {
        engine.controllerMappings.cancelLearn();
        setLearning(-1);
    }

    // A plug-in editor gesture is delivered on the message thread before the hardware control is moved.
    void learnPluginParameter(const automation::ParameterTarget& parameter) {
        if (learningTarget != nextPluginTargetId || learningControlCommand || !parameter.valid()) return;
        armContinuousControl({controller_map::Kind::pluginParameter, -1, -1, 0, 0, parameter.instance, parameter.parameterId},
                         newPluginOptions);
        updateControllerMappingLabel();
    }

    // 20 Hz, from the view's own timer while it is on screen: live clip states and MIDI-learn feedback.
    void tick() {
        refreshClips();
        if (isShowing()) trackStrip.repaint();
        refreshControllerTargets();
        pollControllerLearn();
    }

    // The part of tick() that must run even while the view is hidden: a MIDI Learn armed here still completes.
    // The timer calls this instead of tick() while the view is not on screen; tick() catches up when it shows again.
    void pollControllerLearn() {
        if (learningTarget >= 0 && !isShowing()) refreshControllerTargets();   // tick() did not run it
        if (learningTarget >= 0 && learningScope != controller.document().identityScope) cancelControllerLearn();
        // Only while this view is learning: a learn armed from a plug-in window is that window's to take.
        const int learned = learningTarget >= 0 ? engine.controllerMappings.takeLearned() : -1;
        if (learned >= 0 && learningTarget >= 0) {   // P0 WS-3: the learned CC is bound by a command, one Undo step
            juce::String refusal;
            const bool newPlugin = learningTarget == nextPluginTargetId;
            if (auto command = learningControlCommand ? learningControlCommand : targetCommand(learningTarget)) {
                const bool note = learned >= controller_map::noteCodeBase;
                const int control = note ? learned - controller_map::noteCodeBase : learned;
                command->channel = control / 128; command->controller = control % 128;
                command->source = note ? controller_map::Source::note : controller_map::Source::cc;
                if (learningControlTrack) {
                    command->track = controller.document().trackSlot(learningControlTrack, TrackRole::session);
                    if (command->track < 0) refusal = "The MIDI Learn track was removed.";
                }
                if (refusal.isEmpty()) {
                    const auto result = command::CommandEngine(controller).execute(*command);
                    if (!result.ok) refusal = result.error;
                }
            }
            setLearning(-1);
            if (newPlugin && refusal.isEmpty() && touchedParameter() && controllerTarget.isItemEnabled(pluginTargetId))
                controllerTarget.setSelectedId(pluginTargetId, juce::dontSendNotification);
            learnRefusal = refusal;
        }
        if (learned >= 0 || learningTarget < 0) updateControllerMappingLabel();
    }

    // Called by the owner when a MIDI controller fired a Session action: a scene index, or -1 for Stop all.
    void handleControllerAction(int action) {
        if (action >= 0 && action < controller.document().sceneCount()) {
            controller.launchScene(action);
            launched();
        } else if (action < 0) {
            controller.stopAllTracks();
        }
        refreshClips();
    }
    // Called by the owner when a MIDI pad mapped to one clip was pressed: it launches as a click on its cell does.
    void handleControllerClip(int track, int scene) {
        if (!controller.document().isValidCell(track, scene)) return;
        controller.pressClip(track, scene);
        launched();
        selectionChanged();
        refreshClips();
    }
    // The MIDI pad mapped to one clip was let go: a gate clip stops, a repeat clip stops restarting.
    void handleControllerClipRelease(int track, int scene) {
        controller.releaseClip(track, scene);
        refreshClips();
    }

    std::pair<int, int> sampleDropCell(juce::Point<int> point) const {
        const auto local = viewport.getLocalPoint(this, point);
        const auto visible = viewport.getLocalBounds().withWidth(viewport.getMaximumVisibleWidth()).withHeight(viewport.getMaximumVisibleHeight());
        if (!visible.contains(local)) return {-1, -1};
        const auto& d = controller.document();
        for (int t = 0; t < d.trackCount(); ++t) for (int s = 0; s < d.sceneCount(); ++s)
            if (clipArea(t, s).contains(point) && controller.canImportBrowserSample(t, s, false)) return {t, s};
        return {-1, -1};
    }
    bool isInterestedInDragSource(const SourceDetails& details) override { return sampledrag::decode(details.description) != juce::File{}; }
    void itemDragEnter(const SourceDetails& details) override { itemDragMove(details); }
    void itemDragMove(const SourceDetails& details) override {
        sampleDrop = isInterestedInDragSource(details) ? sampleDropCell(details.localPosition) : std::pair<int, int>{-1, -1}; repaint();
    }
    void itemDragExit(const SourceDetails&) override { sampleDrop = {-1, -1}; repaint(); }
    void itemDropped(const SourceDetails& details) override {
        const auto file = sampledrag::decode(details.description);
        const auto cell = sampleDropCell(details.localPosition); itemDragExit(details);
        if (file == juce::File{}) return;
        if (cell.first < 0) { setImportStatus("Drop onto an empty, unfrozen Session cell.", {}); return; }
        command::importSampleToCell(controller, file, cell.first, cell.second);
    }
    // A file dragged in from Explorer takes the same route as one from the sample browser.
    bool isInterestedInFileDrag(const juce::StringArray& files) override { return filedrop::anySample(files); }
    void fileDragEnter(const juce::StringArray& files, int x, int y) override { fileDragMove(files, x, y); }
    void fileDragMove(const juce::StringArray& files, int x, int y) override { itemDragMove(filedrop::details(filedrop::samplePayload(files), x, y)); }
    void fileDragExit(const juce::StringArray&) override { itemDragExit(filedrop::details({}, 0, 0)); }
    void filesDropped(const juce::StringArray& files, int x, int y) override {
        if (files.size() != 1) { itemDragExit(filedrop::details({}, 0, 0)); setImportStatus(filedrop::oneFileMessage, {}); return; }
        itemDropped(filedrop::details(filedrop::samplePayload(files), x, y));
    }
    std::pair<int, int> sampleDropTarget() const noexcept { return sampleDrop; }
    void paintOverChildren(juce::Graphics& g) override {
        if (sampleDrop.first < 0) return;
        g.reduceClipRegion(viewport.getBounds()); g.setColour(ui::colours::accent);
        g.drawRoundedRectangle(clipArea(sampleDrop.first, sampleDrop.second).toFloat().reduced(1), 3, 2);
    }

    // Where things are, for tests and for the owner.
    SessionTrackStrip& tracks() { return trackStrip; }
    SessionClipButton* clipSlot(int track, int scene) {
        const auto& d = controller.document();
        if (virtualGrid && d.isValidCell(track, scene) && clipButton(track, scene) == nullptr
            && static_cast<int>(clipButtons.size()) == d.trackCount() * d.sceneCount()) { makeClipButton(track, scene); refreshClips(); }
        return clipButton(track, scene);
    }
    ContextGlyphButton* sceneLauncher(int scene) const {
        return scene >= 0 && scene < static_cast<int>(sceneButtons.size()) ? sceneButtons[static_cast<std::size_t>(scene)].get() : nullptr;
    }
    juce::Rectangle<int> clipArea(int track, int scene) const {
        auto* b = clipButton(track, scene);
        return b == nullptr ? juce::Rectangle<int>() : getLocalArea(b->getParentComponent(), b->getBounds());
    }
    juce::Rectangle<int> sceneArea(int scene) const {
        auto* b = sceneLauncher(scene);
        return b == nullptr ? juce::Rectangle<int>() : getLocalArea(b->getParentComponent(), b->getBounds());
    }
    juce::Rectangle<int> stopAllArea() const { return stopClip.getBounds(); }
    juce::Viewport& clipViewport() { return viewport; }
    int sceneWidth() const { return currentSceneWidth; }

    // The mouse wheel over the track column or the scene row scrolls the clips too. When the clips cannot scroll the viewport
    // passes the event back up to this component, so it is handed to the viewport only once: the second time it goes on to
    // the parent. (Without the guard the two hand it to each other without end.)
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override {
        if (forwardingWheel) { juce::Component::mouseWheelMove(e, wheel); return; }
        const juce::ScopedValueSetter<bool> forwarding(forwardingWheel, true);
        viewport.mouseWheelMove(e.getEventRelativeTo(&viewport), wheel);
    }

    void resized() override {
        const auto& d = controller.document();
        auto r = getLocalBounds().reduced(16, 12);
        auto header = r.removeFromTop(30);
        launchTiming.setBounds(header.removeFromRight(96).reduced(0, 2));
        launchTimingLabel.setBounds(header.removeFromRight(70));
        header.removeFromRight(12);
        captureLinkedSceneButton.setBounds(header.removeFromRight(110).reduced(0, 1));
        header.removeFromRight(4);
        recordToSongButton.setBounds(header.removeFromRight(120).reduced(0, 1));
        header.removeFromRight(4);
        captureSceneButton.setBounds(header.removeFromRight(110).reduced(0, 1));
        header.removeFromRight(4);
        addSceneButton.setBounds(header.removeFromRight(84).reduced(0, 1));
        header.removeFromRight(4);
        addTrackButton.setBounds(header.removeFromRight(84).reduced(0, 1));
        header.removeFromRight(12);
        rackClipsButton.setBounds(header.removeFromRight(112).reduced(0, 1));
        header.removeFromRight(8);
        sessionHelp.setBounds(header);
        r.removeFromTop(8);

        // Reserve the action bar and a minimum clip detail area below the grid.
        const int belowGrid = 14 + 30 + 6 + 30 + 14 + 96;
        const int scenes = juce::jmax(1, d.sceneCount()), tracks = juce::jmax(1, d.trackCount());
        const int bar = viewport.getScrollBarThickness();
        const int contentHeight = tracks * (rowHeight + gap);
        const int wanted = sceneBarHeight + gap + contentHeight;
        const int gridHeight = juce::jlimit(sceneBarHeight + gap + rowHeight + 12,
                                            juce::jmax(120, r.getHeight() - belowGrid), wanted + bar);
        // Decide scroll bars before sizing scenes so a vertical bar never forces a horizontal one.
        const int visibleClipsHeight = gridHeight - sceneBarHeight - gap;
        int clipsWidth = r.getWidth() - headerWidth - gap;
        const bool needsVBar = contentHeight > visibleClipsHeight;
        if (needsVBar) clipsWidth -= bar;
        const int sceneWidth = juce::jlimit(minSceneWidth, maxSceneWidth, (clipsWidth - (scenes - 1) * gap) / scenes);
        const int contentWidth = scenes * sceneWidth + (scenes - 1) * gap;
        const bool needsHBar = contentWidth > clipsWidth;
        auto grid = r.removeFromTop(gridHeight);
        gridBounds = grid;

        auto trackColumn = grid.removeFromLeft(headerWidth);
        grid.removeFromLeft(gap);
        stopClip.setBounds(trackColumn.removeFromTop(sceneBarHeight));
        trackColumn.removeFromTop(gap);

        auto sceneRow = grid.removeFromTop(sceneBarHeight);
        grid.removeFromTop(gap);
        viewport.setBounds(grid);
        // The clips viewport, the scene row and the track column share the same visible area.
        const int visibleWidth = viewport.getWidth() - (needsVBar ? bar : 0);
        const int visibleHeight = viewport.getHeight() - (needsHBar ? bar : 0);
        sceneStrip.setBounds(sceneRow.getX(), sceneRow.getY(), juce::jmax(0, visibleWidth), sceneBarHeight);
        trackStrip.setBounds(trackColumn.getX(), viewport.getY(), headerWidth, juce::jmax(0, visibleHeight));

        gridContent.setSize(contentWidth, contentHeight);
        currentSceneWidth = sceneWidth;
        for (int scene = 0; scene < d.sceneCount(); ++scene)
            for (int track = 0; track < d.trackCount(); ++track)
                if (auto* b = clipButton(track, scene)) placeClipButton(track, scene, *b);
        syncScroll();

        r.removeFromTop(14);
        auto actions = r.removeFromTop(30);
        editSelectedClip.setBounds(actions.removeFromLeft(104));
        actions.removeFromLeft(6);
        importAudio.setBounds(actions.removeFromLeft(124));
        actions.removeFromLeft(6);
        removeAudio.setBounds(actions.removeFromLeft(124));
        actions.removeFromLeft(6);
        if (relinkAudio.isVisible()) { relinkAudio.setBounds(actions.removeFromLeft(124)); actions.removeFromLeft(6); }
        clearClip.setBounds(actions.removeFromLeft(104));
        actions.removeFromLeft(6);
        linkClip.setBounds(actions.removeFromLeft(118));
        r.removeFromTop(6);
        auto mapping = r.removeFromTop(30);
        mappingBounds = mapping;
        mapping.removeFromLeft(66);
        controllerTarget.setBounds(mapping.removeFromLeft(206));
        mapping.removeFromLeft(6);
        learnController.setBounds(mapping.removeFromLeft(112));
        mapping.removeFromLeft(6);
        clearController.setBounds(mapping.removeFromLeft(66));
        mapping.removeFromLeft(6);
        if (controllerOptions.isVisible()) {
            controllerOptions.setBounds(mapping.removeFromLeft(72));
            mapping.removeFromLeft(6);
        }
        controllerMappingLabel.setBounds(mapping);
        r.removeFromTop(14);

        clipDetailBounds = r;
        auto detail = r.reduced(12, 8);
        auto detailHeader = detail.removeFromTop(20);
        audioImportStatus.setBounds(detailHeader.removeFromRight(juce::jmax(100, detailHeader.getWidth() - 260)));
        detail.removeFromTop(6);
        audioWaveform.setBounds(detail);
    }

    void paint(juce::Graphics& g) override {
        namespace col = ui::colours;
        const auto& d = controller.document();
        g.fillAll(col::surface);
        g.setColour(juce::Colours::black.withAlpha(0.18f));
        g.fillRoundedRectangle(viewport.getBounds().toFloat(), 5.0f);

        ui::drawCaption(g, "MIDI map", mappingBounds.withWidth(62), col::textFaint);

        ui::drawCard(g, clipDetailBounds.toFloat(), col::raised);
        const auto& track = d.tracks[static_cast<std::size_t>(d.selectedTrack)];
        ui::drawCaption(g, "Clip" + dot() + track.name + dot() + d.scenes[static_cast<std::size_t>(d.selectedScene)].name,
                        clipDetailBounds.reduced(12, 8).removeFromTop(20), ui::trackColour(track.colour));
    }

    // Live clip and scene button states.
    void refreshClips() {
        namespace col = ui::colours;
        const auto& d = controller.document();
        const bool rackQueued = engine.queuedRackClip.load() != rack::RackPlayer::noLaunchRequest
            || std::any_of(engine.queuedTrackRackClip.begin(), engine.queuedTrackRackClip.end(), [](const auto& source) { return source.load() != rack::RackPlayer::noLaunchRequest; });
        const bool rackPlaying = engine.activeRackClip.load() != 0
            || std::any_of(engine.activeTrackRackClip.begin(), engine.activeTrackRackClip.end(), [](const auto& source) { return source.load() != 0; });
        rackClipsButton.setButtonText(rackQueued ? "Rack queued..." : rackPlaying ? "Rack playing..." : "Rack clips...");
        std::vector<bool> scenePlaying(static_cast<std::size_t>(d.sceneCount()), false);
        for (int track = 0; track < d.trackCount(); ++track) {
            const int active = engine.activePianoRollClip[static_cast<std::size_t>(track)].load();
            if (active >= 0 && active < d.sceneCount()) scenePlaying[static_cast<std::size_t>(active)] = true;
            for (int s = 0; s < d.sceneCount(); ++s)
                if (const auto id = d.clip(track, s).rackClip; id != 0 && id == engine.activeTrackRackClip[static_cast<std::size_t>(track)].load()) scenePlaying[static_cast<std::size_t>(s)] = true;
        }
        for (int scene = 0; scene < static_cast<int>(sceneButtons.size()) && scene < d.sceneCount(); ++scene) {
            auto& sceneButton = *sceneButtons[static_cast<std::size_t>(scene)];
            const bool playingScene = scenePlaying[static_cast<std::size_t>(scene)];
            const auto sceneColour = playingScene ? juce::Colour(0xff1d3a31)
                : scene == d.selectedScene ? col::hover : col::control;
            if (sceneButton.findColour(juce::TextButton::buttonColourId) != sceneColour) {
                sceneButton.setColour(juce::TextButton::buttonColourId, sceneColour);
                sceneButton.setGlyphColour(playingScene ? col::accent : col::textDim);
            }
            sceneButton.setTitle((scene == d.selectedScene ? "Selected, " : "") + juce::String("Launch ")
                                 + d.scenes[static_cast<std::size_t>(scene)].name);
            for (int track = 0; track < d.trackCount(); ++track) {
                auto* button = clipButton(track, scene);
                if (button == nullptr) continue;
                const auto index = static_cast<std::size_t>(track);
                const int active = engine.activePianoRollClip[index].load();
                const int requested = engine.requestedPianoRollClip[index].load();
                const auto& clip = d.clip(track, scene);
                auto text = clip.rackClip != 0 ? "Rack | " + clip.rackName : clip.hasAudio()
                    ? "Track " + juce::String(track + 1) + " | AUDIO\n" + clip.audioFileName.substring(0, 20)
                    : clip.audioOffline()
                    ? "Track " + juce::String(track + 1) + " | AUDIO OFFLINE\n" + clip.audioFileName.substring(0, 20)
                    : "Track " + juce::String(track + 1) + "\nScene " + juce::String(scene + 1);
                const bool playing = clip.rackClip != 0 ? engine.activeTrackRackClip[static_cast<std::size_t>(track)].load() == clip.rackClip : scene == active;
                const bool queued = clip.rackClip != 0 ? !playing && engine.queuedTrackRackClip[static_cast<std::size_t>(track)].load() == clip.rackClip : scene != active && scene == requested;
                if (playing) text += " | Playing";
                else if (queued) text += " | Queued";
                if (track == d.selectedTrack && scene == d.selectedScene) text += " | Edit";
                if (button->getButtonText() != text) button->setButtonText(text);

                SessionClipButton::Visual visual;
                const auto noteCount = static_cast<int>(clip.notes().notes.size());
                visual.kind = clip.hasAudio() ? SessionClipButton::Kind::audio
                    : clip.audioOffline() ? SessionClipButton::Kind::offline
                    : clip.rackClip != 0 ? SessionClipButton::Kind::rack
                    : (noteCount > 0 || d.cellClip(track,scene)) ? SessionClipButton::Kind::midi : SessionClipButton::Kind::empty;
                visual.colour = ui::trackColour(d.tracks[index].colour);
                visual.label = clip.rackClip != 0 ? "Rack: " + clip.rackName : clip.hasAudio() ? clip.audioFileName
                    : clip.audioOffline() ? clip.audioFileName
                    : juce::String(noteCount) + (noteCount == 1 ? " note" : " notes");
                if (clip.hasAudio() && clip.audio && clip.audio->detectedBpm > 0.0)   // TEMPO-02: heard on import
                    visual.label += "  " + juce::String(juce::roundToInt(clip.audio->detectedBpm)) + " BPM";
                if (const int linked = d.linkedCells(track, scene); linked > 1) visual.label += "  linked x" + juce::String(linked);
                visual.playing = playing;
                visual.queued = queued;
                visual.selected = track == d.selectedTrack && scene == d.selectedScene;
                if (visual.playing && !clip.hasAudio() && clip.notes().loopSteps > 0) {
                    const int position = engine.sessionTrackPositions[index].load();
                    if (position >= 0)
                        visual.progress = static_cast<float>(std::fmod(position / 1000.0,
                            static_cast<double>(clip.notes().loopSteps)) / static_cast<double>(clip.notes().loopSteps));
                }
                if (visual.playing && clip.rackClip != 0) {
                    const int p = controller.rackPatternForClip(clip.rackClip), step = engine.rackStep.load();
                    if (p >= 0 && step >= 0) visual.progress = static_cast<float>(step) / controller.channelRack().pattern(p).length;
                }
                button->setVisual(visual);
            }
        }
    }

private:
    struct GridViewport final : juce::Viewport {
        std::function<void()> onScrolled;
        void visibleAreaChanged(const juce::Rectangle<int>&) override { if (onScrolled) onScrolled(); }
    };

    static juce::String dot() { return juce::String(juce::CharPointer_UTF8("  \xc2\xb7  ")); }

    void syncScroll() {
        showVisibleClips();
        trackStrip.setOffsetY(viewport.getViewPositionY());
        const int offsetX = viewport.getViewPositionX();
        for (std::size_t scene = 0; scene < sceneButtons.size(); ++scene)
            sceneButtons[scene]->setBounds(static_cast<int>(scene) * (currentSceneWidth + gap) - offsetX, 0, currentSceneWidth, sceneBarHeight);
    }

    void showTrackMenu(int track) {
        const auto& d = controller.document();
        juce::PopupMenu menu;
        menu.addSectionHeader(d.tracks[static_cast<std::size_t>(track)].name);
        menu.addItem(1, "Rename...");
        menu.addItem(2, "Move left", track > 0);
        menu.addItem(3, "Move right", track < d.trackCount() - 1);
        menu.addSeparator();
        menu.addItem(4, "Add track", d.canAddTrack());
        menu.addItem(5, "Delete track", d.trackCount() > 1);
        menu.addSeparator();
        {
            const auto& s = d.tracks[static_cast<std::size_t>(track)].settings;   // REQ-41
            menu.addItem(9, "Follow the chord track", controller.canEditMidiClips() && !s.frozen() && s.instrument == 0 && (s.followsChords() || !d.timeline.chords.empty()), s.followsChords());
        }
        menu.addItem(8, "Notes...", controller.canEditMidiClips(), d.tracks[static_cast<std::size_t>(track)].notes.isNotEmpty());
        const auto playlists = playlistNames(track);
        menu.addSubMenu("Playlists", playlistMenu(track), controller.canEditMidiClips(), nullptr, !playlists.empty());
        menu.addItem(6, "Colour tracks by name", !coloursByName().empty());
        menu.addItem(7, "Colour a track by name when renaming it", true, colourOnRename);
        // Drum or string settings (INST-06, INST-05) when the track's synth plays a drum or string preset.
        const auto& settings = d.tracks[static_cast<std::size_t>(track)].settings;
        const auto plays = [&settings](Waveform kind) {
            return settings.instrument == 0 && presets[static_cast<std::size_t>(settings.preset)].waveform == kind;
        };
        const bool editable = !settings.frozen();
        if (plays(Waveform::drum)) {
            menu.addSeparator();
            menu.addSubMenu("Drum settings", sound_menu::drumMenu(soundMenuBase, settings.drum, editable), true, nullptr, !settings.drum.isDefault());
        } else if (plays(Waveform::string)) {
            menu.addSeparator();
            const bool bowed = presets[static_cast<std::size_t>(settings.preset)].stringBow != 0;
            menu.addSubMenu("String settings", sound_menu::stringMenu(soundMenuBase, settings.strings, editable, bowed), true, nullptr, !settings.strings.isDefault());
        }
        juce::Component::SafePointer<SessionView> safe(this);
        std::function<void(int)> done = [safe, track, playlists, playlistTrack = d.trackId(TrackRole::session, track), scope = d.identityScope](int result) {
            if (safe == nullptr) return;
            if (result >= playlistMenuBase && result < playlistMenuBase + playlistMenuSpan) { safe->choosePlaylist(scope, playlistTrack, playlists, result); return; }
            if (result >= soundMenuBase && result < soundMenuBase + sound_menu::span) { safe->chooseSoundSetting(track, result); return; }
            if (result == 1) safe->renameTrackAt(track);
            else if (result == 2) safe->executeTrackCommand(command::MoveTrack{track, track - 1});
            else if (result == 3) safe->executeTrackCommand(command::MoveTrack{track, track + 1});
            else if (result == 4) safe->executeTrackCommand(command::CreateTrack{});
            else if (result == 5) safe->executeTrackCommand(command::DeleteTrack{track});
            else if (result == 6) safe->colourTracksByName();
            else if (result == 8) safe->editTrackNotes(track);
            else if (result == 9) safe->executeTrackCommand(command::SetTrackGroove{track, {}, !safe->controller.document().tracks[static_cast<std::size_t>(track)].settings.followsChords()});
            else if (result == 7) {
                safe->colourOnRename = !safe->colourOnRename;
                colour_names::saveColourOnRename(safe->colourOnRenameFile, safe->colourOnRename);
            }
        };
        if (trackMenuLauncher) { trackMenuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), std::move(done));
    }

    void showSceneMenu(int scene) {
        constexpr int selectScene = 6, disableSceneFollow = 7, copyPreviousFollow = 8;
        // 7.4 part 3: the tempo (1000 + an entry of sceneTempos, whose first keeps it; 1300 types one) and time signature (1400 + an entry of sceneMeters; 1400 keeps it) a scene starts at.
        constexpr int sceneTempoBase = 1000, sceneTempoType = 1300, sceneMeterBase = 1400;
        const auto& d = controller.document(); if (scene < 0 || scene >= d.sceneCount()) return;
        const auto& target = d.scenes[static_cast<std::size_t>(scene)];
        const auto id = target.id, scope = d.identityScope;
        const auto* previous = scene > 0 ? &d.scenes[static_cast<std::size_t>(scene - 1)] : nullptr;
        const auto previousId = previous ? previous->id : 0;
        const auto previousFollow = previous ? previous->follow : SceneFollow{};
        const auto targetFollow = target.follow;
        const bool idle = controller.canEditMidiClips();
        std::vector<double> sceneTempos{0.0};   // what each tempo entry of the menu sets
        juce::PopupMenu menu; menu.addSectionHeader(d.scenes[static_cast<std::size_t>(scene)].name);
        menu.addItem(selectScene, "Select scene without launching", idle && scene != d.selectedScene);
        menu.addSeparator();
        menu.addItem(1, "Rename...", idle);
        menu.addItem(2, "Duplicate", idle && d.canAddScene());
        menu.addItem(3, "Move up", idle && scene > 0);
        menu.addItem(4, "Move down", idle && scene < d.sceneCount() - 1);
        // Follow action (T2-05): what this scene launches by itself after playing a number of bars.
        {
            const auto& follow = d.scenes[static_cast<std::size_t>(scene)].follow;
            juce::PopupMenu then, after, otherwise, chance;
            for (std::size_t i = 0; i < followActions.size(); ++i)
                then.addItem(followActionBase + static_cast<int>(i), followActionTitle(followActions[i]), true, follow.action == followActions[i]);
            after = followDurationMenu(followBarsBase, follow.bars);
            then.addSeparator();
            then.addSubMenu("After", after);
            for (std::size_t i = 0; i < followActions.size(); ++i)
                otherwise.addItem(followActionBBase + static_cast<int>(i), followActions[i] == FollowAction::none ? juce::String("Play on") : followActionTitle(followActions[i]),
                    true, follow.actionB == followActions[i]);
            for (int percent = 0; percent <= 100; percent += 10)
                chance.addItem(followChanceBase + percent, juce::String(percent) + "% first action, " + juce::String(100 - percent) + "% second", true, follow.chanceA == percent);
            then.addSeparator();
            then.addSubMenu("Otherwise", otherwise);
            then.addSubMenu("Chance of the first action", chance);
            menu.addSubMenu(followSummary(follow, false), then, idle, nullptr, follow.follows());
            if (follow.follows())
                menu.addItem(disableSceneFollow, "Disable follow action", idle);
            if (previousFollow.follows())
                menu.addItem(copyPreviousFollow, "Copy follow action from previous scene", idle && previousFollow != targetFollow);
        }
        // 7.4 part 3: a scene can set the tempo and time signature the Session plays at once it starts.
        {
            const auto& trigger = d.scenes[static_cast<std::size_t>(scene)].trigger;
            juce::PopupMenu tempos, meters;
            tempos.addItem(sceneTempoBase, "Keep the current tempo", true, !trigger.hasTempo());
            const auto offer = [&](double bpm, const juce::String& title) {
                tempos.addItem(sceneTempoBase + static_cast<int>(sceneTempos.size()), title, true, trigger.tempo == bpm);
                sceneTempos.push_back(bpm);
            };
            const auto bpmTitle = [](double bpm) { return tempo_edit::bpmText(bpm) + " BPM"; };
            if (d.bpm != trigger.tempo) offer(d.bpm, "Project tempo (" + bpmTitle(d.bpm) + ")");
            for (int bpm = 60; bpm <= 200; bpm += 10) offer(bpm, bpmTitle(bpm));
            if (trigger.hasTempo() && std::find(sceneTempos.begin(), sceneTempos.end(), trigger.tempo) == sceneTempos.end())
                offer(trigger.tempo, bpmTitle(trigger.tempo));
            tempos.addItem(sceneTempoType, "Type a tempo...");
            meters.addItem(sceneMeterBase, "Keep the current time signature", true, !trigger.hasMeter());
            for (std::size_t i = 0; i < sceneMeters.size(); ++i)
                meters.addItem(sceneMeterBase + 1 + static_cast<int>(i), juce::String(sceneMeters[i][0]) + "/" + juce::String(sceneMeters[i][1]), true,
                    trigger.numerator == sceneMeters[i][0] && trigger.denominator == sceneMeters[i][1]);
            juce::PopupMenu both;
            both.addSubMenu("Tempo", tempos); both.addSubMenu("Time signature", meters);
            juce::String summary = "Scene tempo and time signature";
            if (trigger.hasTempo() || trigger.hasMeter())
                summary += ": " + juce::String(trigger.hasTempo() ? tempo_edit::bpmText(trigger.tempo) + " BPM" : juce::String("tempo kept"))
                    + (trigger.hasMeter() ? ", " + juce::String(sceneMeterText(trigger)) : juce::String());
            menu.addSubMenu(summary, both, idle, nullptr, trigger.hasTempo() || trigger.hasMeter());
        }
        menu.addSeparator(); menu.addItem(5, "Delete scene", idle && scene_edit::refusal(d, {scene_edit::Kind::remove, scene}).isEmpty());
        juce::Component::SafePointer<SessionView> safe(this);
        std::function<void(int)> done = [safe, scene, id, scope, previousId, previousFollow, targetFollow, sceneTempos](int result) {
            if (!safe) return;
            const auto& current = safe->controller.document();
            if (current.identityScope != scope || scene >= current.sceneCount() || current.scenes[static_cast<std::size_t>(scene)].id != id) return;
            if (result == 1) safe->renameSceneAt(scene);
            else if (result == 2) safe->executeTrackCommand(command::DuplicateScene{scene});
            else if (result == 3) safe->executeTrackCommand(command::MoveScene{scene, scene - 1});
            else if (result == 4) safe->executeTrackCommand(command::MoveScene{scene, scene + 1});
            else if (result == 5) safe->executeTrackCommand(command::DeleteScene{scene});
            else if (result == selectScene) {
                if (!safe->controller.canEditMidiClips() || scene == current.selectedScene) return;
                safe->controller.selectClip(current.selectedTrack, scene);
                safe->selectionChanged();
            }
            else if (result >= sceneTempoBase && result < sceneTempoBase + static_cast<int>(sceneTempos.size())) {
                safe->setSceneTempo(scene, sceneTempos[static_cast<std::size_t>(result - sceneTempoBase)]);
            }
            else if (result == sceneTempoType) safe->typeSceneTempo(scene);
            else if (result >= sceneMeterBase && result <= sceneMeterBase + static_cast<int>(sceneMeters.size())) {
                const auto trigger = current.scenes[static_cast<std::size_t>(scene)].trigger;
                const int pick = result - sceneMeterBase;
                const int numerator = pick == 0 ? 0 : sceneMeters[static_cast<std::size_t>(pick - 1)][0];
                const int denominator = pick == 0 ? 4 : sceneMeters[static_cast<std::size_t>(pick - 1)][1];
                if (numerator != trigger.numerator || denominator != trigger.denominator)
                    safe->executeTrackCommand(command::SetSceneTrigger{scene, trigger.tempo, numerator, denominator});
            }
            else if (result == disableSceneFollow) {
                const auto follow = current.scenes[static_cast<std::size_t>(scene)].follow;
                if (follow.follows())
                    safe->executeTrackCommand(command::SetSceneFollowAction{scene, FollowAction::none, follow.bars});
            }
            else if (result == copyPreviousFollow) {
                if (scene == 0 || !previousFollow.follows() || previousFollow == targetFollow) return;
                const auto& source = current.scenes[static_cast<std::size_t>(scene - 1)];
                if (source.id != previousId || source.follow != previousFollow
                    || current.scenes[static_cast<std::size_t>(scene)].follow != targetFollow) return;
                safe->executeTrackCommand(command::SetSceneFollowAction{scene, previousFollow.action, previousFollow.bars, previousFollow.actionB, previousFollow.chanceA});
            }
            else if ((result >= followActionBase && result < followActionBase + static_cast<int>(followActions.size()))
                || (result > followBarsBase && result <= followBarsBase + SceneFollow::maxBars)
                || (result >= followActionBBase && result < followActionBBase + static_cast<int>(followActions.size()))
                || (result >= followChanceBase && result <= followChanceBase + 100)) {
                auto follow = current.scenes[static_cast<std::size_t>(scene)].follow;
                if (result >= followChanceBase) {
                    follow.chanceA = result - followChanceBase;
                    if (!follow.follows()) return;
                } else if (result >= followActionBBase) {
                    follow.actionB = followActions[static_cast<std::size_t>(result - followActionBBase)];
                    if (follow.action == FollowAction::none && follow.actionB != FollowAction::none && follow.chanceA == 100) follow.chanceA = 50;
                } else if (result > followBarsBase) {
                    follow.bars = result - followBarsBase;
                    if (!follow.follows()) follow.action = FollowAction::next;   // choosing a length means following on
                } else {
                    follow.action = followActions[static_cast<std::size_t>(result - followActionBase)];
                }
                safe->executeTrackCommand(command::SetSceneFollowAction{scene, follow.action, follow.bars, follow.actionB, follow.chanceA});
            }
        };
        if (sceneMenuLauncher) { sceneMenuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withMousePosition(), std::move(done));
    }

    void renameTrackAt(int track) {
        if (track < 0 || track >= controller.document().trackCount()) return;
        const auto id = controller.document().trackId(TrackRole::session, track);
        const auto scope = controller.document().identityScope;
        askForName("Rename track", controller.document().tracks[static_cast<std::size_t>(track)].name,
            [this, id, scope](const juce::String& name) {
                const auto& d = controller.document();
                if (d.identityScope != scope) return;
                const int slot = d.trackSlot(id, TrackRole::session);
                if (slot >= 0) renameTrackTo(slot, name);
            });
    }

    void editTrackNotes(int track) {
        if (track < 0 || track >= controller.document().trackCount()) return;
        const auto id = controller.document().trackId(TrackRole::session, track);
        const auto scope = controller.document().identityScope;
        const auto& current = controller.document().tracks[static_cast<std::size_t>(track)];
        juce::Component::SafePointer<SessionView> safe(this);
        auto apply = [safe, id, scope](const juce::String& text) {
            if (!safe || safe->controller.document().identityScope != scope) return;
            const int slot = safe->controller.document().trackSlot(id, TrackRole::session);
            if (slot >= 0) safe->executeTrackCommand(command::SetTrackNotes{slot, text});
        };
        const auto title = "Notes on " + current.name;
        if (notePrompt) notePrompt(title, current.notes, std::move(apply));
        else showNoteBox(*this, title, current.notes, timeline::maxNoteCharacters, std::move(apply));
    }

    // PARITY-32: a track's playlists, alternative columns of clips of which one is showing.
    std::vector<juce::String> playlistNames(int track) const {
        std::vector<juce::String> names;
        const auto& d = controller.document();
        for (const auto* p : d.playlistsOf(d.tracks[static_cast<std::size_t>(track)].id)) names.push_back(p->name);
        return names;
    }
    juce::PopupMenu playlistMenu(int track) const {
        const auto& d = controller.document();
        const auto list = d.playlistsOf(d.tracks[static_cast<std::size_t>(track)].id);
        juce::PopupMenu menu, remove;
        for (std::size_t i = 0; i < list.size(); ++i) {
            menu.addItem(playlistMenuBase + static_cast<int>(i), list[i]->name, true, list[i]->active);
            if (!list[i]->active) remove.addItem(playlistRemoveBase + static_cast<int>(i), list[i]->name);
        }
        if (!list.empty()) menu.addSeparator();
        menu.addItem(playlistNew, "New playlist...", list.size() < maxSessionPlaylistsPerTrack);
        if (!list.empty()) {
            menu.addItem(playlistRename, "Rename this playlist...");
            menu.addSubMenu("Delete playlist", remove);
        }
        return menu;
    }
    // `names` is the list the menu showed: a playlist is a place in that list, so a list that changed since is left alone.
    void choosePlaylist(std::uint32_t scope, TrackId trackId, const std::vector<juce::String>& names, int item) {
        using K = session_playlist::Kind;
        const auto slotNow = [this, scope, trackId, names] {
            const auto& d = controller.document();
            const int slot = d.identityScope == scope ? d.trackSlot(trackId, TrackRole::session) : -1;
            return slot >= 0 && playlistNames(slot) == names ? slot : -1;
        };
        const int track = slotNow();
        if (track < 0) return;
        juce::Component::SafePointer<SessionView> safe(this);
        const auto list = controller.document().playlistsOf(controller.document().tracks[static_cast<std::size_t>(track)].id);
        if (item == playlistNew) {
            // Say why before asking for a name, not after.
            const auto why = session_playlist::refusal(controller.document(), {K::create, track, -1, {}});
            if (why.isNotEmpty()) { setImportStatus(why, {}); return; }
            askForName("New playlist", "Playlist " + juce::String(std::max(2, static_cast<int>(names.size()) + 1)), [safe, slotNow](const juce::String& name) {
                if (!safe) return;
                if (const int slot = slotNow(); slot >= 0) safe->editPlaylist({K::create, slot, -1, name.trim()});
            }, "Add");
        } else if (item == playlistRename) {
            const auto active = std::find_if(list.begin(), list.end(), [](const auto* p) { return p->active; });
            if (active == list.end()) return;
            const int place = static_cast<int>(active - list.begin());
            askForName("Rename playlist", (*active)->name, [safe, slotNow, place](const juce::String& name) {
                if (!safe) return;
                if (const int slot = slotNow(); slot >= 0) safe->editPlaylist({K::rename, slot, place, name});
            });
        } else if (item >= playlistRemoveBase) {
            editPlaylist({K::remove, track, item - playlistRemoveBase, {}});
        } else editPlaylist({K::switchTo, track, item - playlistMenuBase, {}});
    }
    void editPlaylist(const command::EditSessionPlaylist& edit) {
        const auto result = command::CommandEngine(controller).execute(edit);
        if (!result.ok) { setImportStatus(result.error, {}); return; }
        if (result.changed) structureChanged(true);
    }

    // The tracks whose names ask for a colour they do not have.
    std::vector<command::Command> coloursByName() const {
        std::vector<command::Command> commands;
        const auto& tracks = controller.document().tracks;
        for (int t = 0; t < controller.document().trackCount(); ++t) {
            const auto& track = tracks[static_cast<std::size_t>(t)];
            const int colour = colour_names::colourFor(track.name);
            if (colour >= 0 && colour != track.colour) commands.push_back(command::ColorTrack{t, colour});
        }
        return commands;
    }

    void colourTracksByName() {
        const auto commands = coloursByName();
        if (commands.empty()) return;
        if (command::CommandEngine(controller).batch(commands, "Colour tracks by name").changed) structureChanged(true);
    }

    // With the option on, a track still wearing the colour its place gave it takes its new name's colour, in the same Undo step.
    void renameTrackTo(int slot, const juce::String& name) {
        const int colour = colour_names::colourFor(name);
        const int now = controller.document().tracks[static_cast<std::size_t>(slot)].colour;
        if (!colourOnRename || colour < 0 || colour == now || now != slot % track_structure::colourCount) {
            executeTrackCommand(command::RenameTrack{slot, name});
            return;
        }
        if (command::CommandEngine(controller).batch({command::RenameTrack{slot, name}, command::ColorTrack{slot, colour}}, "Rename track").changed)
            structureChanged(true);
    }

    void setSceneTempo(int scene, double tempo) {
        const auto trigger = controller.document().scenes[static_cast<std::size_t>(scene)].trigger;
        if (tempo != trigger.tempo) executeTrackCommand(command::SetSceneTrigger{scene, tempo, trigger.numerator, trigger.denominator});
    }

    void typeSceneTempo(int scene) {
        const auto& d = controller.document(); if (scene < 0 || scene >= d.sceneCount()) return;
        const auto id = d.scenes[static_cast<std::size_t>(scene)].id, scope = d.identityScope;
        const auto tempo = d.scenes[static_cast<std::size_t>(scene)].trigger.tempo;
        juce::Component::SafePointer<SessionView> safe(this);
        askForName("Scene tempo (20 to 999 BPM)", tempo_edit::bpmText(tempo != 0 ? tempo : d.bpm), [safe, id, scope](const juce::String& text) {
            if (!safe || safe->controller.document().identityScope != scope) return;
            const double typed = text.trim().getDoubleValue();   // text that is not a number reads 0, which is refused
            if (!timeline::validTempo(typed)) { safe->setImportStatus("A scene tempo is 20 to 999 BPM.", {}); return; }
            const auto& current = safe->controller.document();
            for (int s = 0; s < current.sceneCount(); ++s) if (current.scenes[static_cast<std::size_t>(s)].id == id) { safe->setSceneTempo(s, typed); break; }
        }, "Set");
    }

    void renameSceneAt(int scene) {
        const auto& d = controller.document(); if (scene < 0 || scene >= d.sceneCount()) return;
        const auto id = d.scenes[static_cast<std::size_t>(scene)].id, scope = d.identityScope;
        juce::Component::SafePointer<SessionView> safe(this);
        askForName("Rename scene", d.scenes[static_cast<std::size_t>(scene)].name, [safe, id, scope](const juce::String& name) {
            if (!safe || safe->controller.document().identityScope != scope) return;
            const auto& current = safe->controller.document();
            for (int s = 0; s < current.sceneCount(); ++s) if (current.scenes[static_cast<std::size_t>(s)].id == id) {
                safe->executeTrackCommand(command::RenameScene{s, name}); break;
            }
        });
    }

    void askForName(const juce::String& title, const juce::String& current, std::function<void(const juce::String&)> apply, const juce::String& accept = "Rename") {
        if (namePrompt) { namePrompt(title, current, std::move(apply)); return; }
        auto* window = new juce::AlertWindow(title, {}, juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor("name", current);
        window->addButton(accept, 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<SessionView> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe, window, apply](int result) {
                if (safe != nullptr && result == 1) apply(window->getTextEditorContents("name"));
            }), true);
    }

public:
    // Record to Song (T2-05): stop recording and place what was played; the UI timer also calls it when the
    // transport stops while recording.
    void finishRecordingToSong() {
        recordToSongButton.setToggleState(false, juce::dontSendNotification);
        if (!controller.performanceRecording()) return;
        const auto takes = controller.finishPerformance();
        if (takes.empty()) { setImportStatus("Nothing was played while recording to the Song.", {}); return; }
        const auto result = command::recordPerformanceToSong(controller, takes);
        if (!result.ok) { setImportStatus("Not recorded to the Song: " + result.error, {}); return; }
        setImportStatus("Recorded " + juce::String(static_cast<int>(takes.size())) + (takes.size() == 1 ? " clip" : " clips")
                        + " to the Song. One Undo removes them.", {});
        structureChanged(false);
    }
    juce::Button& recordToSongToggle() noexcept { return recordToSongButton; }
private:
    void capturePlayingScene(bool linked) {
        const auto report = [this](const juce::String& message) { setImportStatus(message, message); };
        if (!controller.canEditMidiClips()) {
            report("Finish the current operation before capturing a scene.");
            return;
        }
        if (!engine.playing.load() || engine.patternMode.load() != sessionMode) {
            report("Play a Session clip before capturing a scene.");
            return;
        }
        const auto& document = controller.document();
        const int destination = document.sceneCount();
        std::vector<command::Command> edits{command::CreateScene{}};
        for (int track = 0; track < document.trackCount(); ++track) {
            const auto index = static_cast<std::size_t>(track);
            const auto rackClip = engine.activeTrackRackClip[index].load();
            int source = engine.activePianoRollClip[index].load();
            if (rackClip != 0) {
                source = -1;
                for (int scene = 0; scene < destination; ++scene) {
                    if (document.clip(track, scene).rackClip == rackClip) {
                        source = scene;
                        break;
                    }
                }
            }
            if (document.isValidCell(track, source) && document.cellClip(track, source))
                edits.emplace_back(command::DuplicateClip{track, source, track, destination, linked});
        }
        if (edits.size() == 1) {
            report("There are no playing Session clips to capture.");
            return;
        }
        const auto result = command::CommandEngine(controller).batch(edits, linked ? "Capture linked scene" : "Capture scene");
        if (!result.ok) {
            report(result.error);
            return;
        }
        if (result.changed) {
            structureChanged(true);
            const auto visible = viewport.getViewArea();
            const int capturedRight = destination * (currentSceneWidth + gap) + currentSceneWidth;
            if (capturedRight > visible.getRight())
                viewport.setViewPosition(capturedRight - visible.getWidth(), visible.getY());
        }
        report(linked ? "Captured linked clips in a new scene." : "Captured the playing clips in a new scene.");
    }

    // A Drum settings or String settings choice from a track's menu, as one Undo step (read against the track as it is now).
    static constexpr int soundMenuBase = 10000;
    static constexpr int playlistMenuBase = 9000, playlistNew = 9100, playlistRename = 9101, playlistRemoveBase = 9200, playlistMenuSpan = 300;   // PARITY-32
    void chooseSoundSetting(int track, int id) {
        const auto& d = controller.document();
        if (track < 0 || track >= d.trackCount()) return;
        const auto& s = d.tracks[static_cast<std::size_t>(track)].settings;
        const bool bowed = s.preset >= 0 && s.preset < presetCount && presets[static_cast<std::size_t>(s.preset)].stringBow != 0;
        if (const auto drum = sound_menu::chooseDrum(soundMenuBase, id, s.drum))
            executeTrackCommand(command::SetTrackDrum{track, drum->tune, drum->decay, drum->punch, drum->noise, drum->tone});
        else if (const auto strings = sound_menu::chooseStrings(soundMenuBase, id, s.strings, bowed))
            executeTrackCommand(command::SetTrackStrings{track, strings->position, strings->brightness, strings->ring, strings->stiffness, strings->pressure, strings->speed});
    }
    void executeTrackCommand(const command::Command& edit) {
        const auto result = command::CommandEngine(controller).execute(edit);
        if (result.ok && result.changed) structureChanged(true);
    }

    // Every edit here is a command that made its own Undo step; the host only refreshes.
    void structureChanged(bool shapeChanged) {
        // The command's own notification has usually rebuilt the grid already (projectChanged).
        if (shapeChanged && !gridBuiltForLatestChange()) rebuildGrid();
        refreshSelectedClip();
        repaint();
        if (onStructureChanged) onStructureChanged();
        if (onTitleChanged) onTitleChanged();
    }

    SessionClipButton* clipButton(int track, int scene) const {
        const int tracks = controller.document().trackCount();
        const auto index = static_cast<std::size_t>(scene * tracks + track);
        return track >= 0 && track < tracks && index < clipButtons.size() ? clipButtons[index].get() : nullptr;
    }

    void selectionChanged() {
        refreshSelectedClip();
        if (onSelectionChanged) onSelectionChanged();
    }
    void launched() {
        const bool started = controller.startTransportForLaunch();
        if (onLaunched) onLaunched(started);
    }

    void setLearning(int target) {
        learningTarget = target;
        learningScope = controller.document().identityScope;
        learningControlCommand.reset();
        learningControlTrack = {};
        learnController.setButtonText(target >= 0 ? "Cancel learn" : "Learn");
        learnRefusal = {};
        learnController.setToggleState(target >= 0, juce::dontSendNotification);
    }

    // The mapping chooser (P0 WS-3): scenes 1 to 4, Stop all, Play and Stop, then one submenu per track with its
    // volume, pan, mute, solo, a send per return and its rack's eight macros (part 2). Rebuilt when tracks, returns
    // or macro names change.
public:
    // The chooser item of track `track`'s volume (0), pan, mute, solo, then a send per return (4 on), then its macros
    // (macroTargetItem on).
    static constexpr int trackTargetId(int track, int item) noexcept { return trackTargetBase + track * trackTargetStride + item; }
    static constexpr int macroTargetItem = 4 + maxReturns;
    static constexpr int pluginTargetId = 8;
    static constexpr int nextPluginTargetId = 9;
    static constexpr int crossfaderTargetId = 10;
    // The chooser item of track `track`'s clip in scene `scene` (part 4), in the track's Clip submenu.
    static constexpr int clipTargetId(int track, int scene) noexcept { return clipTargetBase + track * maxSessionScenes + scene; }
    // The chooser item of synth setting `control` (its place in user_synth::controls) of track `track`.
    static constexpr int synthTargetId(int track, int control) noexcept { return synthTargetBase + track * synthTargetStride + control; }
private:
    static constexpr int stopAllTargetId = 5, playTargetId = 6, stopTargetId = 7,
        trackTargetBase = 100, trackTargetStride = 32, clipTargetBase = 100000,   // room for 1024 tracks (LIVE-04)
        synthTargetBase = 500000, synthTargetStride = 100;
    static_assert(trackTargetBase + maxSessionTracks * trackTargetStride <= clipTargetBase, "clip items must not overlap track items");
    static_assert(macroTargetItem + controller_map::macroCount <= trackTargetStride);
    static_assert(clipTargetBase + maxSessionTracks * maxSessionScenes <= synthTargetBase, "synth items must not overlap clip items");
    static_assert(user_synth::controls.size() <= synthTargetStride);
    std::optional<std::pair<alien::automation::ParameterTarget, juce::String>> touchedParameter() const {
        return lastTouchedParameter ? lastTouchedParameter() : std::nullopt;
    }
    void refreshControllerTargets() {
        const auto& d = controller.document();
        const auto touched = touchedParameter();
        juce::String signature(d.trackCount());
        if (touched) signature << "|p" << juce::String(static_cast<juce::uint64>(touched->first.instance)) << "/" << juce::String::fromUTF8(touched->first.parameterId.c_str())
                               << "/" << touched->second;
        for (const auto& scene : d.scenes) signature << "|s" << scene.name;
        for (const auto& t : d.tracks) {
            signature << "|" << t.name;
            for (const auto& macro : t.plugins.macros) signature << "/" << macro.name;
            if (const auto patch = user_synth::synthPatchOf(t.settings))
                signature << "/y" << static_cast<int>(patch->waveform) << (patch->stringBow ? "b" : "");
        }
        for (int r = 0; r < maxReturns; ++r) signature << "|" << (d.returns[static_cast<std::size_t>(r)].used ? d.returns[static_cast<std::size_t>(r)].name : juce::String("-"));
        if (signature == controllerTargetSignature) return;
        controllerTargetSignature = signature;
        const int selected = controllerTarget.getSelectedId();
        controllerTarget.clear(juce::dontSendNotification);
        for (int i = 0; i < MidiControllerMappings::sceneCount; ++i) controllerTarget.addItem("Scene " + juce::String(i + 1), i + 1);
        controllerTarget.addItem("Stop all", stopAllTargetId);
        controllerTarget.addItem("Play", playTargetId);
        controllerTarget.addItem("Stop", stopTargetId);
        controllerTarget.addItem("Session crossfader", crossfaderTargetId);
        controllerTarget.addItem(touched ? "Plugin: " + touched->second : juce::String("Touch a plugin parameter to map it"), pluginTargetId);
        controllerTarget.setItemEnabled(pluginTargetId, touched.has_value());
        controllerTarget.addItem("Touch next plug-in parameter", nextPluginTargetId);
        for (int t = 0; t < d.trackCount() && t < maxSessionTracks; ++t) {
            juce::PopupMenu menu;
            const int base = trackTargetBase + t * trackTargetStride;
            menu.addItem(base, "Volume"); menu.addItem(base + 1, "Pan"); menu.addItem(base + 2, "Mute"); menu.addItem(base + 3, "Solo");
            for (int r = 0; r < maxReturns; ++r)
                if (d.returns[static_cast<std::size_t>(r)].used) menu.addItem(base + 4 + r, "Send " + d.returns[static_cast<std::size_t>(r)].name);
            menu.addSeparator();
            const auto& macros = d.tracks[static_cast<std::size_t>(t)].plugins.macros;
            for (int m = 0; m < controller_map::macroCount; ++m) {
                const auto& macroName = macros[static_cast<std::size_t>(m)].name;
                menu.addItem(base + macroTargetItem + m, macroName.isNotEmpty() ? macroName : "Macro " + juce::String(m + 1));
            }
            juce::PopupMenu clips;
            for (int s = 0; s < d.sceneCount() && s < maxSessionScenes; ++s) {
                const auto& sceneName = d.scenes[static_cast<std::size_t>(s)].name;
                clips.addItem(clipTargetId(t, s), "Scene " + juce::String(s + 1) + (sceneName.isNotEmpty() ? ": " + sceneName : juce::String()));
            }
            menu.addSeparator();
            menu.addSubMenu("Clip", clips);
            if (const auto patch = user_synth::synthPatchOf(d.tracks[static_cast<std::size_t>(t)].settings)) {
                juce::PopupMenu synth;
                for (int i = 0; i < static_cast<int>(user_synth::controls.size()); ++i)
                    if (const auto& control = user_synth::controls[static_cast<std::size_t>(i)]; control.appliesTo(*patch))
                        synth.addItem(synthTargetBase + t * synthTargetStride + i, control.label);
                menu.addSubMenu("Synth", synth);
            }
            const auto& name = d.tracks[static_cast<std::size_t>(t)].name;
            controllerTarget.getRootMenu()->addSubMenu(name.isNotEmpty() ? name : "Track " + juce::String(t + 1), menu);
        }
        // A choice whose track or return has gone falls back to Scene 1.
        controllerTarget.setSelectedId(selected == nextPluginTargetId || targetCommand(selected) ? selected : 1, juce::dontSendNotification);
    }
    // The command that maps the chooser item `id` (without its channel and CC), or none for an item no longer there.
    std::optional<command::MapController> targetCommand(int id) const {
        using controller_map::Kind;
        const auto& d = controller.document();
        if (id >= 1 && id <= MidiControllerMappings::sceneCount) return id - 1 < d.sceneCount() ? std::optional(command::MapController{Kind::scene, -1, id - 1}) : std::nullopt;
        if (id == stopAllTargetId) return command::MapController{Kind::stopAll};
        if (id == playTargetId) return command::MapController{Kind::play};
        if (id == stopTargetId) return command::MapController{Kind::stop};
        if (id == crossfaderTargetId) return command::MapController{Kind::crossfader};
        if (id == pluginTargetId) {
            const auto touched = touchedParameter();
            if (!touched) return std::nullopt;
            return command::MapController{Kind::pluginParameter, -1, -1, 0, 0, touched->first.instance, touched->first.parameterId};
        }
        if (id >= synthTargetBase) {
            const int synthTrack = (id - synthTargetBase) / synthTargetStride, item = (id - synthTargetBase) % synthTargetStride;
            if (synthTrack >= d.trackCount() || item >= static_cast<int>(user_synth::controls.size())) return std::nullopt;
            return command::MapController{Kind::synth, synthTrack, -1, 0, 0, 0, user_synth::controls[static_cast<std::size_t>(item)].key};
        }
        if (id >= clipTargetBase) {
            const int clipTrack = (id - clipTargetBase) / maxSessionScenes, clipScene = (id - clipTargetBase) % maxSessionScenes;
            return d.isValidCell(clipTrack, clipScene) ? std::optional(command::MapController{Kind::clip, clipTrack, clipScene}) : std::nullopt;
        }
        const int track = (id - trackTargetBase) / trackTargetStride, item = (id - trackTargetBase) % trackTargetStride;
        if (id < trackTargetBase || track >= d.trackCount()) return std::nullopt;
        if (item < 4) return command::MapController{item == 0 ? Kind::trackVolume : item == 1 ? Kind::trackPan : item == 2 ? Kind::trackMute : Kind::trackSolo, track, -1};
        if (item >= macroTargetItem) {
            const int macro = item - macroTargetItem;
            return macro < controller_map::macroCount ? std::optional(command::MapController{Kind::macro, track, macro}) : std::nullopt;
        }
        const int send = item - 4;
        if (send >= maxReturns || !d.returns[static_cast<std::size_t>(send)].used) return std::nullopt;
        return command::MapController{Kind::send, track, send};
    }
    // The mapping of the chosen target, if a CC is mapped to it.
    const controller_map::Mapping* selectedMapping() const {
        const auto command = targetCommand(controllerTarget.getSelectedId());
        if (!command) return nullptr;
        const auto& d = controller.document();
        controller_map::Target target{command->target, 0, command->slot, command->instance, command->parameterId};
        if (controller_map::needsTrack(command->target)) target.track = d.trackId(TrackRole::session, command->track).value;
        return controller_map::mappingFor(d.controllerMappings, target);
    }

    void armContinuousControl(command::MapController command, controller_map::ControlOptions options) {
        command.options = options;
        const bool ccOnly = command.target == controller_map::Kind::pluginParameter || options != controller_map::ControlOptions{};
        if (controller_map::needsTrack(command.target))
            learningControlTrack = controller.document().trackId(TrackRole::session, command.track);
        learningControlCommand = std::move(command);
        using Learn = MidiControllerMappings::Learn;
        engine.controllerMappings.beginLearn(options.mode == controller_map::ControlMode::absolute14
            ? Learn::cc14 : ccOnly ? Learn::cc : Learn::any);
    }

    controller_map::ControlOptions selectedControlOptions() const {
        if (const auto* mapping = selectedMapping()) return mapping->options;
        return pluginControlSelected() ? newPluginOptions : newTrackOptions;
    }

    bool pluginControlSelected() const {
        const int target = controllerTarget.getSelectedId();
        return target == pluginTargetId || target == nextPluginTargetId;
    }

    void openControllerOptions() {
        const auto options = selectedControlOptions();
        auto command = targetCommand(controllerTarget.getSelectedId());
        const auto* mapping = selectedMapping();
        const auto original = mapping ? std::optional{*mapping} : std::nullopt;
        if (original && command) {
            command->channel = original->channel;
            command->controller = original->controller;
        } else {
            command.reset();
        }

        const auto scope = controller.document().identityScope;
        const bool plugin = pluginControlSelected();
        auto* window = new juce::AlertWindow("MIDI control options", "Set the range as a percentage of the target's full range.",
                                             juce::MessageBoxIconType::NoIcon, this);
        window->addComboBox("mode", {"Absolute (7-bit CC)", "Absolute (14-bit CC pair)", "Relative (two's complement)",
                                     "Relative (binary offset)", "Relative (sign magnitude)"}, "Control mode");
        auto* mode = window->getComboBoxComponent("mode");
        mode->setSelectedId(static_cast<int>(options.mode) + 1);
        window->addTextEditor("minimum", juce::String(options.minimum * 100.0, 4), "Minimum (%)");
        window->addTextEditor("maximum", juce::String(options.maximum * 100.0, 4), "Maximum (%)");
        window->addComboBox("direction", {"Normal", "Inverted"}, "Direction");
        window->getComboBoxComponent("direction")->setSelectedId(options.inverted ? 2 : 1);
        window->addComboBox("takeover", {"Jump", "Pickup"}, "Absolute takeover");
        auto* takeover = window->getComboBoxComponent("takeover");
        takeover->setTooltip("Pickup waits for the hardware control to reach the current value before taking over.");
        takeover->setSelectedId(options.pickup ? 2 : 1);
        const auto updateTakeover = [mode, takeover] {
            const bool absolute = mode->getSelectedId() <= 2;
            takeover->setEnabled(absolute);
            if (!absolute) takeover->setSelectedId(1, juce::dontSendNotification);
        };
        mode->onChange = updateTakeover;
        updateTakeover();
        window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        window->enterModalState(true, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<SessionView>(this), window, command, original, scope, plugin](int result) {
                if (safe == nullptr || result != 1 || safe->controller.document().identityScope != scope) return;
                const auto percent = [window](const char* field) -> std::optional<double> {
                    const auto text = window->getTextEditorContents(field).trim().toStdString();
                    double number = 0.0;
                    if (!editorNumber::parse(text, number)) return std::nullopt;
                    return number / 100.0;
                };
                const auto minimum = percent("minimum"), maximum = percent("maximum");
                if (!minimum || !maximum || *minimum < 0 || *maximum > 1 || *minimum > *maximum) {
                    safe->learnRefusal = "Use a range between 0 and 100%.";
                } else {
                    const controller_map::ControlOptions chosen{
                        static_cast<controller_map::ControlMode>(window->getComboBoxComponent("mode")->getSelectedId() - 1),
                        *minimum, *maximum, window->getComboBoxComponent("direction")->getSelectedId() == 2,
                        window->getComboBoxComponent("takeover")->getSelectedId() == 2};
                    safe->learnRefusal = {};
                    if (command) {
                        const auto& document = safe->controller.document();
                        const auto* current = controller_map::mappingFor(document.controllerMappings, original->target);
                        auto changed = *command;
                        if (controller_map::needsTrack(changed.target))
                            changed.track = document.trackSlot(TrackId{original->target.track}, TrackRole::session);
                        if (!current || *current != *original || (controller_map::needsTrack(changed.target) && changed.track < 0)) {
                            safe->learnRefusal = "The MIDI mapping changed while Options was open.";
                        } else {
                            changed.options = chosen;
                            const auto edit = command::CommandEngine(safe->controller).execute(changed);
                            if (!edit.ok) safe->learnRefusal = edit.error;
                        }
                    } else {
                        (plugin ? safe->newPluginOptions : safe->newTrackOptions) = chosen;
                    }
                }
                safe->updateControllerMappingLabel();
            }), true);
    }

    void updateControllerMappingLabel() {
        const auto* mapping = selectedMapping();
        clearController.setEnabled(learningTarget < 0 && mapping != nullptr);
        const int target = controllerTarget.getSelectedId();
        const auto action = targetCommand(target);
        const bool optionsAvailable = pluginControlSelected() || (action && controller_map::continuous(action->target));
        if (controllerOptions.isVisible() != optionsAvailable) {
            controllerOptions.setVisible(optionsAvailable);
            resized();
        }
        controllerOptions.setEnabled(learningTarget < 0);
        if (learningTarget == nextPluginTargetId && !learningControlCommand) {
            controllerMappingLabel.setText("Touch a plug-in parameter", juce::dontSendNotification);
            return;
        }
        if (learningControlCommand) {
            controllerMappingLabel.setText(learningControlCommand->options.mode == controller_map::ControlMode::absolute14
                ? "Move a 14-bit MIDI control" : "Move a MIDI control", juce::dontSendNotification);
            return;
        }
        if (learningTarget >= 0) {
            controllerMappingLabel.setText(juce::String(juce::CharPointer_UTF8("Move a MIDI control or hit a pad\xe2\x80\xa6")),
                                           juce::dontSendNotification);
            return;
        }
        if (learnRefusal.isNotEmpty() || mapping == nullptr) {
            controllerMappingLabel.setText(learnRefusal.isNotEmpty() ? learnRefusal : juce::String("Unmapped"), juce::dontSendNotification);
            return;
        }
        juce::String control = (mapping->source == controller_map::Source::note ? "Note " : "CC ") + juce::String(mapping->controller);
        if (mapping->options.mode == controller_map::ControlMode::absolute14)
            control << "+" << (mapping->controller + controller_map::highResolutionOffset);
        if (controller_map::relative(mapping->options.mode)) control << " (rel)";
        if (mapping->options.pickup) control << " (pickup)";
        controllerMappingLabel.setText(control + "  |  Ch " + juce::String(mapping->channel + 1), juce::dontSendNotification);
    }

    // Hidden, the view only finishes a MIDI Learn; its clip buttons catch up on the first tick it shows.
    void timerCallback() override {
        if (isShowing()) tick();
        else pollControllerLearn();
    }

    ProjectController& controller;
    ToneEngine& engine;
    std::uint64_t gridBuiltAt{};   // controller.changeSerial() when the grid was last rebuilt
    juce::Label sessionHelp, launchTimingLabel, controllerMappingLabel, audioImportStatus;
    juce::ComboBox launchTiming, controllerTarget;
    juce::String learnRefusal;   // why the last learned control was not bound, if it was not
    ui::GlyphButton addTrackButton, addSceneButton, learnController;
    juce::TextButton captureSceneButton, captureLinkedSceneButton, recordToSongButton;
    juce::TextButton clearController, controllerOptions{"Options"};
    controller_map::ControlOptions newPluginOptions, newTrackOptions;
    std::optional<command::MapController> learningControlCommand;
    TrackId learningControlTrack;
    std::uint32_t learningScope{};
    juce::TextButton rackClipsButton;
    SessionTrackStrip trackStrip{controller, engine};
    GridViewport viewport;
    std::pair<int, int> sampleDrop{-1, -1};
    juce::Component gridContent, sceneStrip;
    std::vector<std::unique_ptr<ContextGlyphButton>> sceneButtons;
    std::vector<std::unique_ptr<SessionClipButton>> clipButtons; // [scene * tracks + track]
    bool virtualGrid{};
    ui::GlyphButton editSelectedClip, importAudio, removeAudio, clearClip, relinkAudio, linkClip;
    RaisedGlyphButton stopClip;
    AudioClipWaveform audioWaveform;
    juce::Rectangle<int> gridBounds, mappingBounds, clipDetailBounds;
    int learningTarget{-1};   // the chooser item being learned, or -1
    juce::String controllerTargetSignature;
    int currentSceneWidth{minSceneWidth};
    bool forwardingWheel{};
};

} // namespace alien
