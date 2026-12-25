#pragma once
#include "VideoPreview.h"
#include "VideoExport.h"
#include <JuceHeader.h>
#include "AudioImportFormats.h"
#include "ToneEngine.h"
#include "MtcSync.h"
#include "TypingPianoRouter.h"
#include "PianoRollEditor.h"
#include "PianoRollAudition.h"
#include "PianoRollGhostSources.h"
#include "MidiClipImport.h"
#include "MidiClipExport.h"
#include "MusicXmlClip.h"
#include "MidiCapture.h"
#include "CompactWorkspace.h"
#include "FxDock.h"
#include "TrackMixerPanel.h"
#include "ProjectController.h"
#include "AraCoordinator.h"
#include "AlertColumns.h"
#include "AraNotesToSong.h"
#include "StepSequencerView.h"
#include "ChannelRackView.h"
#include "HistoryPanel.h"
#include "TimelineView.h"
#include "SessionView.h"
#include "ControllerDispatcher.h"
#include "AutomationWriter.h"
#include "TopBar.h"
#include "ApplicationToolbar.h"
#include "ScriptConsole.h"
#include "DjModuleLoader.h"
#include "DjFxChain.h"
#include "DjHostAudio.h"
#include "DjTrackDecoder.h"
#include "DjModulePanel.h"
#include "DjWindow.h"
#include "AppearancePanel.h"
#include "WindowChrome.h"
#include "CommandPalette.h"
#include "PaletteCatalog.h"
#include "HintBar.h"
#include "DetachableView.h"
#include "ViewModes.h"
#include "ShellPanels.h"
#include "StudioWidgets.h"
#include "DrumSamplerPanel.h"
#include "MidiPadBankPanel.h"
#include "AudioToolsPanel.h"
#include "AudioFileWrite.h"
#include "DiskRecording.h"
#include "TempoWarp.h"
#include "StreamingTempoWarp.h"
#include "WavExport.h"
#include "AudioDeviceSettings.h"
#include "OscRemote.h"
#include "AssistantHost.h"
#include "SessionPlayersPanel.h"
#include "OscSettingsPanel.h"
#include "AudioOutputFallback.h"
#include "SpeakerSets.h"
#include "SurroundMonitor.h"
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
#include "OnnxStemExport.h"
#endif
#include "StemImportPlan.h"
#include "ExportRange.h"
#include "PluginHost.h"
#include "PluginMidiLearn.h"
#include "HoverMidiMap.h"
#include "ConvolutionImport.h"
#include "PluginPanel.h"
#include "MasteringChain.h"
#include "MacroModulate.h"
#include "RackPreset.h"
#include "PlugStudioView.h"
#include "PluginPresetBrowser.h"
#include "PluginPreflight.h"
#include "PluginBlocklist.h"
#include "HelpDocuments.h"

// The application window's content. It owns the audio engine and device, the
// project controller and every view, and wires them together. Views never talk
// to each other directly; they report intent and this class routes it.
class MainComponent final : public juce::Component,
                            public juce::DragAndDropContainer,   // the Song's clip list is dragged onto its lanes
                            public juce::FileDragAndDropTarget,  // a file from Explorer over a view that cannot take it
                            private juce::Timer,
                            private juce::MidiKeyboardState::Listener,
                            private juce::ChangeListener,
                            private juce::KeyListener {
public:
    MainComponent() {
        setLookAndFeel(&studioLookAndFeel);
        juce::LookAndFeel::setDefaultLookAndFeel(&studioLookAndFeel);
        appearance = alien::prefs::loadAppearance(alien::prefs::appearanceFile());
        talkbackPrefs = alien::prefs::loadTalkback(alien::prefs::talkbackFile());
        alien::prefs::applyTo(engine.talkback, talkbackPrefs);
        keymap = alien::keys::loadKeymap(alien::keys::keymapFile());
        alien::locale::setLanguage(appearance.language);
        alien::ui::wheelMovesControls = appearance.wheelMovesControls;
        alien::ui::noteColours = appearance.noteColours;
        alien::ui::stationFaces = alien::prefs::showsStationFaces(appearance);
        alien::ui::applyPalette(alien::prefs::resolveTheme(appearance).palette);
        studioLookAndFeel.applyCurrentColours();
        if (appearance.scale != 1.0f)
            juce::Desktop::getInstance().setGlobalScaleFactor(appearance.scale);
        applicationToolbar.setKeymap(keymap);
        applicationToolbar.applyLanguageLabels();
        pianoRoll.applyLanguage();
        setOpaque(true);
        setSize(1280, 800);

        addAndMakeVisible(topBar);
        addAndMakeVisible(applicationToolbar);
        addAndMakeVisible(statusBar);
        addAndMakeVisible(hintBar);
        addChildComponent(keyboardDock);
        wireTopBar();
        wireApplicationToolbar();
        wireController();
        wireEditors();
        devicesView.midiOut().onTargetChanged = [this](int track, const alien::MidiOutputTarget& target) {
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetTrackMidiOutput{
                track, target.deviceIdentifier, target.deviceName, target.channel});
            if (!result.ok) statusBar.setProjectStatus(result.error, result.error);
            syncMidiOutputTargets();
        };
        devicesView.midiOut().onOptionsChanged = [this](int track, const alien::MidiOutputTarget& target) {
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetTrackMidiOutputOptions{
                track, target.sendClock, target.sendProgramChange, target.offsetMs, target.sendTimecode});
            if (!result.ok) statusBar.setProjectStatus(result.error, result.error);
            syncMidiOutputTargets();
        };
        devicesView.midiEffects().onChainChanged = [this](int track, const alien::midifx::ChainSettings& chain) {
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetTrackMidiFx{track, chain});
            if (!result.ok) statusBar.setProjectStatus(result.error, result.error);
            syncMidiFx();
        };
        syncMidiOutputTargets();
        syncMidiFx();
        auto& surface = devicesView.controlSurface();
        surface.readClip = [this](int track, int scene) { return surfaceClipState(track, scene); };
        surface.launchClip = [this](int track, int scene) {
            using State = alien::launchpad_x::ClipState;
            const auto state = surfaceClipState(track, scene);
            if (state != State::empty && state != State::offline) sessionView.handleControllerClip(track, scene);
        };
        surface.launchScene = [this](int scene) { sessionView.handleControllerAction(scene); };
        surface.resolveMcuTrack = [this](int row) {
            return controller.document().trackId(alien::TrackRole::session, row).value;
        };
        surface.readMcuStrip = [this](int row) { return mcuStrip(row); };
        surface.readMcuOutput = [this] {
            return alien::ControlSurfacePanel::McuOutput{
                controller.document().masterGain, alien::maxMasterGain,
                {engine.playing.load(), controller.isRecording(), engine.recording.phase.load() == alien::RecordControls::countIn}};
        };
        surface.performMcuAction = [this](const alien::mcu::Action& action) { performMcuAction(action); };
        // The External Instrument's window shows the track's MIDI output, which the MIDI Out panel owns.
        alien::stock::ExternalInstrument::midiLabel = [this](int track) {
            const auto& document = controller.document();
            if (track < 0 || track >= document.trackCount()) return juce::String();
            const auto& target = document.tracks[static_cast<std::size_t>(track)].settings.midiOut;
            return target.valid() ? target.deviceName + ", channel " + juce::String(target.channel) : juce::String();
        };

        addWorkspace("16-step sequencer", stepsView);
        addWorkspace("Piano roll", pianoRoll);
        addWorkspace("Session", sessionView);
        addWorkspace("Mixer", mixerPanel);
        addWorkspace("Drums", drumPanel);
        addWorkspace("Arrangement", timelineView);
        addWorkspace("Audio lab", audioTools);
        // The Drums page's edits run as commands (ClearDrumPad, SetDrumPadSlice, LoadDrumSample, SliceDrumPad).
        alien::command::routeDrumPadEdits(controller);
        alien::command::routeMidiRecordingEdits(controller);
        alien::command::routeAudioLoopRecording(controller);
        // T2-05: recording an audio loop into a Session cell.
        sessionView.generatedAudioFolder = [this] { return songTakeFolder(); };   // PITCH-01
        sessionView.onAddGrooveToPool = [this](const juce::String& name, const alien::groove::Template& groove) {
            return pianoRoll.addGrooveToPool(name, groove);
        };
        sessionView.colourOnRenameFile = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Alien Studio/ColourTracksOnRename");   // REQ-12
        sessionView.colourOnRename = alien::colour_names::loadColourOnRename(sessionView.colourOnRenameFile);
        sessionView.onRecordAudioLoop = [this](int track, int scene, int bars) {
            if (projectBusy || controller.isBusy()) return;
            auto* device = audio.getCurrentAudioDevice();
            if (device == nullptr) { statusBar.setProjectStatus("No audio device is open. Choose one in Audio settings.", {}); return; }
            const auto start = controller.startAudioLoop(track, scene, bars, songTakeFolder(), device->getCurrentSampleRate(),
                                                         device->getActiveInputChannels().countNumberOfSetBits());
            statusBar.setProjectStatus(start.started ? "Recording a " + juce::String(bars) + "-bar audio loop from the next launch boundary. Stop to cancel."
                                                     : start.reason, start.reason);
        };
        sessionView.onOverdubAudioLoop = [this](int track, int scene, bool continuous) {
            if (projectBusy || controller.isBusy()) return;
            auto* device = audio.getCurrentAudioDevice();
            if (device == nullptr) { statusBar.setProjectStatus("No audio device is open. Choose one in Audio settings.", {}); return; }
            const auto start = controller.startAudioOverdub(track, scene, songTakeFolder(), device->getCurrentSampleRate(),
                                                            device->getActiveInputChannels().countNumberOfSetBits(), continuous);
            statusBar.setProjectStatus(!start.started ? start.reason
                                       : continuous ? juce::String("Overdubbing the loop from the next launch boundary, pass after pass. Stop overdubbing in the clip's menu keeps the layers.")
                                                    : juce::String("Overdubbing one pass of the loop from the next launch boundary. Stop to cancel."),
                                       start.reason);
        };
        sessionView.onFinishAudioOverdub = [this] { controller.finishAudioOverdub(); };
        sessionView.onCancelAudioLoop = [this] { controller.cancelAudioLoop(); };
        controller.onAudioLoopFinished = [this](const alien::ProjectController::AudioLoopOutcome& outcome) {
            if (outcome.cancelled && outcome.overdub) statusBar.setProjectStatus("The overdub was not kept: it was cancelled or stopped before it was done.", {});
            else if (outcome.recorded && outcome.overdub)
                statusBar.setProjectStatus(outcome.passes > 1 ? "Overdubbed " + juce::String(outcome.passes) + " passes of the loop; it plays on. One Undo removes them all."
                                                              : juce::String("Overdubbed the loop; it plays on. One Undo removes the new layer."),
                                           "Saved as " + outcome.file.getFullPathName());
            else if (outcome.cancelled) statusBar.setProjectStatus("The audio loop was not kept: it was stopped before it was full.", {});
            else if (outcome.recorded) statusBar.setProjectStatus("Recorded an audio loop; it plays on. One Undo removes it.", "Saved as " + outcome.file.getFullPathName());
            else statusBar.setProjectStatus("The audio loop was not kept: " + outcome.error, outcome.error);
            sessionView.rebuildGrid();
        };
        alien::command::routeAudioRecordingEdits(controller);
        drumPanel.onLoad = [this](int t, int p, const juce::File& f) { controller.loadDrum(f, t, p); };
        drumPanel.onApplySlice = [this](const alien::DrumSliceTarget& target, alien::DrumSlice range) { return controller.editDrumSlice(target, range); };
        drumPanel.onSlice = [this](int t, int p) { controller.sliceDrum(t, p); };
        drumPanel.onAutoSlice = [this](const alien::DrumSliceTarget& target) { controller.autoSliceDrum(target); };
        drumPanel.onClear = [this](int t, int p) {
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::ClearDrumPad{t,p});
            if (!result.ok) statusBar.setProjectStatus(result.error, result.error);
            refreshExtraViews();
        };
        drumPanel.onPadSound = [this](int t, int p, const alien::DrumPadSettings& s) {
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::soundCommand(t, p, s));
            if (!result.ok) statusBar.setProjectStatus(result.error, result.error);
            refreshExtraViews();
        };
        drumPanel.onPadPlugins = [this](int track, int pad) { showPadPluginMenu(track, pad); };
        drumPanel.onHit = [this](int t, int p) { engine.drumAuditions[t].push(alien::drumNoteForPad(p), 0.8f); };
        drumPanel.onRelease = [this](int t, int p) { engine.drumAuditions[t].push(alien::drumNoteForPad(p), 0.0f); };
        drumPanel.onRoute = [this](int t) { releaseNotes(); liveRackInstance = 0; engine.liveRackChannel.store(-1); engine.liveDrumTrack.store(t); refreshPlugins(); };
        loadPadBankSettings();
        devicesView.midi().onOpenPadBank = [this] { showPadBank(); };
        wireTimeline();
        audioTools.onRecord = [this] { chooseRecording(); };
        audioTools.onSettings = [this] { showAudioSettings(); };
        audioTools.onWarp = [this] { chooseTempoWarp(); };
        audioTools.onRecover = [this] { chooseTakeRecovery(); };
        addWorkspace("Plugins", pluginPanel);
        addWorkspace("Channel rack", rackView); // index 8: earlier tab numbers never change
        rackView.onTitleChanged = [this] { updateEditorTitle(); };
        rackView.rackGrid().onOpenPianoRoll = [this](int channel) { openRackChannel(channel); };
        // A channel can be played by any scanned VST3 instrument (T1-09).
        rackView.rackGrid().pluginInstruments = [this] {
            juce::StringArray names;
            for (const auto& d : rackInstrumentChoices()) names.add(d.name);
            return names;
        };
        rackView.rackGrid().onChoosePlugin = [this](int channel, int index) {
            if (projectBusy || controller.isBusy()) return;
            const auto choices = rackInstrumentChoices();
            if (index < 0 || index >= static_cast<int>(choices.size())) return;
            const auto& chosen = choices[static_cast<std::size_t>(index)];
            auto xml = chosen.createXml();
            if (!xml) return;
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetRackChannelPlugin{channel, xml->toString(), chosen.name});
            if (!result.ok) statusBar.setProjectStatus(result.error, result.error);
            if (!result.changed) return;
            rackView.refresh();
            const auto problem = pluginHost.health(alien::PluginRuntime::channelBase + channel, -1);
            if (problem.isNotEmpty()) statusBar.setProjectStatus(chosen.name + ": " + problem, problem);
        };
        rackView.rackGrid().onOpenChannelMacros = [this](int channel) { showChannelMacros(channel); };
        rackView.rackGrid().onOpenPluginEditor = [this](int channel) {
            const auto problem = pluginHost.openEditor(alien::PluginRuntime::channelBase + channel, -1);
            if (problem.isNotEmpty()) statusBar.setProjectStatus(problem, problem);
        };
        pluginPanel.onScanCommand = [this](alien::ScanCommand command) { handleScanCommand(command); };
        pluginPanel.onCancelScan = [this] { if (scanCancel) scanCancel->store(true); };
        wirePluginLibrary();
        pluginPanel.health = [this](int destination, int slot) { return pluginHost.health(destination, slot); };
        pluginHost.onProblem = [this](const juce::String& problem) {
            pluginPanel.setStatus(problem);
            statusBar.setProjectStatus("Plugin problem: " + problem.upToFirstOccurrenceOf("\n", false, false), problem);
            refreshPlugins();
        };
        // Plugin latency that put tracks out of step (T1-04 D13): a warning, not a failure; the plugins keep running.
        pluginHost.onLatencyProblem = [this](const juce::String& problem) {
            statusBar.setProjectStatus(problem.upToFirstOccurrenceOf("\n", false, false), problem);
        };
        // The first time a plugin file is seen it is tried out in a separate process, so a plugin that
        // crashes or hangs while loading cannot take the session (and unsaved work) with it.
        preflight = std::make_unique<alien::Preflight>(alien::scan::ScanDatabase::defaultFile().getSiblingFile("PluginPreflight.xml"),
            alien::isolatedPreflightChecker(juce::File::getSpecialLocation(juce::File::currentExecutableFile), 45000), alien::DiagnosticLog(hostLogFile()));
        pluginPanel.setPreflightEnabled(preflight->enabled());
        pluginHost.sandboxWorker = alien::defaultSandboxWorkerExecutable();
        pluginHost.sandboxEnabled = false;
        pluginHost.tabbedEditors = appearance.tabbedPluginEditors;
        pluginPanel.setSandboxEnabled(false);
        pluginHost.sandboxInstruments = false;
        pluginPanel.setSandboxInstrumentsEnabled(false);
        // A plugin that crashed while hosted earlier is refused before the safety check is even asked.
        pluginHost.preflight = [this](const juce::PluginDescription& description) {
            if (const auto refused = blocklist.refusal(description); refused.isNotEmpty()) return refused;
            return preflight->verify(description);
        };
        pluginHost.onCrash = [this](const juce::String& descriptionXml, const juce::String& why) {
            juce::PluginDescription description;
            const auto xml = juce::parseXML(descriptionXml);
            return xml != nullptr && description.loadFromXml(*xml) && blocklist.recordCrash(description, why);
        };
        pluginPanel.setStartupScanEnabled(blocklist.scanAtStartup());
        pluginPanel.blockedPlugins = [this] {
            juce::StringArray names;
            for (const auto& entry : blocklist.blocked()) names.add(entry.name);
            return names;
        };
        pluginPanel.onAllowBlocked = [this](int index) { allowBlockedPlugin(index); };
        pluginPanel.isBlocked = [this](const juce::PluginDescription& d) {
            return alien::isHostedPluginFormat(d.pluginFormatName) && d.pluginFormatName != "AudioUnit" && blocklist.isBlocked(juce::File(d.fileOrIdentifier));
        };
        scanDatabase.load(alien::scan::ScanDatabase::defaultFile());
        pluginPanel.onLiveInput = [this](int track) {
            releaseNotes(); liveRackInstance = 0; engine.liveRackChannel.store(-1);
            engine.liveDrumTrack.store(track); drumPanel.setLiveInput(track);
        };
        // A Channel Rack channel's plugin instrument as the live MIDI destination (T1-09), followed by its identity.
        pluginPanel.onLiveRackInput = [this](int channel) {
            releaseNotes();
            const auto& rack = controller.document().channelRack;
            liveRackInstance = channel >= 0 && channel < rack.channelCount ? rack.info[static_cast<std::size_t>(channel)].pluginInstance() : 0;
            engine.liveDrumTrack.store(-1); drumPanel.setLiveInput(-1);
            engine.liveRackChannel.store(rack.channelWithPlugin(liveRackInstance));
        };
        pluginPanel.onTarget = [this](int) { refreshPlugins(); };
        pluginPanel.onAdd = [this](bool instrument, int choice) { addPlugin(instrument,choice); };
        pluginPanel.onAction = [this](int op,int slot) { pluginAction(op,slot); };
        pluginPanel.onAddLayer = [this](int choice) { addLayer(choice); };
        pluginPanel.onAddMidiEffect = [this](int choice) { addMidiEffect(choice); };
        pluginPanel.onRemoveLayer = [this](int layer) { runPluginCommand(alien::command::RemoveInstrumentLayer{pluginTarget(), layer}); };
        pluginPanel.onLayerSettings = [this](int layer, const alien::PluginPanel::LayerEdit& e) {
            runPluginCommand(alien::command::SetInstrumentLayer{pluginTarget(), layer, e.lowKey, e.highKey, e.gain, e.lowVelocity, e.highVelocity, e.transpose});
        };
        pluginPanel.onAddLayerEffect = [this](int layer, int choice) { addLayerEffect(layer, choice); };
        pluginPanel.onRemoveLayerEffect = [this](int layer, int effect) {
            runPluginCommand(alien::command::RemoveLayerEffect{pluginTarget(), layer, effect});
        };
        pluginPanel.onInstrumentOutputs = [this](juce::Component& button) { showInstrumentOutputs(button); };
        pluginPanel.onEffectMix = [this](int layer, int effect, std::uint64_t instance, float wet, bool commit) {
            setRackEffectMix(pluginTarget(), layer, effect, instance, wet, commit);
        };
        fxDock.onDestination = [this] { refreshFxDock(); };
        fxDock.onAdd = [this](juce::Component& anchor) { addFxFromDock(anchor); };
        fxDock.onAction = [this](int destination, int slot, std::uint64_t instance, alien::FxDock::Action action) {
            fxDockAction(destination, slot, instance, action);
        };
        fxDock.onMix = [this](int destination, int slot, std::uint64_t instance, float wet, bool commit) {
            if (isCurrentFxDock(destination)) setRackEffectMix(destination, -1, slot, instance, wet, commit);
        };
        fxDock.onCancelMix = [this](int destination, int slot, std::uint64_t instance) {
            const auto* state = rackFor(destination);
            if (!state || slot < 0 || slot >= static_cast<int>(state->effects.size())
                || state->effects[slot].instanceId != instance) return;
            // A canceled gesture returns the running host mix to the saved value.
            auto& live = engine.plugins->racks[static_cast<std::size_t>(destination)].slotAt(alien::fxSlotCode(slot));
            if (live.instanceId == instance) live.wet.set(state->effects[slot].wet);
        };
        fxDock.onParameter = [this](int destination, std::uint64_t instance, const juce::String& parameter, float value) {
            if (!isCurrentFxDock(destination) || !fxDockCanEdit(destination)) return;
            const auto* state = rackFor(destination);
            if (state && std::any_of(state->effects.begin(), state->effects.end(), [instance](const auto& fx) { return fx.instanceId == instance; }))
                pluginHost.setParameterFromControl({instance, parameter.toStdString()}, value);
        };
        pluginPanel.onParallelRack = [this](int chains, bool selectorOn, double selector, int split) {
            const auto [stage, rack] = pluginRackAddress();
            runPluginCommand(alien::command::SetParallelRack{stage, rack, chains, selectorOn, selector, split == 1, split == 2});
        };
        pluginPanel.onPatcher = [this](int op, int from, int to, double gain) {
            const auto [stage, rack] = pluginRackAddress();
            runPluginCommand(alien::command::SetPatcher{stage, rack, op, from, to, gain});
        };
        pluginPanel.onParallelChain = [this](int chain, double gain, double pan, bool mute, double crossover) {
            const auto [stage, rack] = pluginRackAddress();
            runPluginCommand(alien::command::SetParallelChain{stage, rack, chain, gain, pan, mute, crossover});
        };
        pluginPanel.onPostFader = [this](int count) {
            const auto [stage, rack] = pluginRackAddress();
            runPluginCommand(alien::command::SetPostFaderInserts{stage, rack, count});
        };
        pluginPanel.onEffectChain = [this](int slot, int chain) {
            const auto [stage, rack] = pluginRackAddress();
            runPluginCommand(alien::command::SetEffectChain{stage, rack, slot, chain});
        };
        pluginPanel.onMasteringChain = [this] { addMasteringChain(); };
        pluginPanel.onMasteringAssistant = [this] { analyseAndMaster(); };
        pluginPanel.onResetLoudness = [this] { engine.masterLoudness.requestReset(); mixSpectrumAverage.clear(); };
        pluginPanel.spectrumView().onResetMixAverage = [this] { mixSpectrumAverage.clear(); };
        pluginPanel.onReferenceMenu = [this] { showReferenceMenu(); };
        pluginPanel.onMasteringTargetChanged = [this] { if (referenceAudio) publishReference(); };
        pluginPanel.onMasteringSettingsChanged = [this](const alien::mastering::Settings& s) { commitMasteringSettings(s); };
        pluginPanel.onCompareMaster = [this](bool on) {
            engine.masterCompare.comparing.store(on);
            pluginPanel.setCompareMaster(on, engine.masterCompare.matchDbNow());
        };
        pluginPanel.onReferenceListen = [this](bool on) {
            // Switching to the reference matches it to the mix as measured so far.
            if (on && referenceAudio != nullptr) publishReference();
            engine.referenceListening.store(on && referenceAudio != nullptr);
            updateReferenceControls();
        };
        pluginPanel.onRackPreset = [this] { showRackPresetMenu(); };
        pluginPanel.onPresets = [this](int slot) { showPluginPresets(slot); };
        pluginPanel.onMacroValue = [this](int macro, double value, const juce::String& gesture) { setMacro(macro, value, gesture); };
        pluginPanel.onMacroMenu = [this](int macro) { showMacroMenu(macro); };
        pluginPanel.onMacroVariations = [this] { showMacroVariationsMenu(); };
        pluginPanel.onImpulseResponse = [this](int slot, std::uint64_t instance, bool chamber) {
            chooseConvolutionResponse(slot, instance, chamber);
        };
        pluginPanel.hasSidechainInput = [this](int rack,int slot) { return pluginHost.hasSidechainInput(rack,slot); };
        pluginPanel.onSidechain = [this](int slot,alien::KeySource from,int source) { setSidechain(slot,from,source); };
        mixerPanel.trackSidechainView().hasInput = [this](alien::RackStage stage,int track,int fx) { return pluginHost.hasSidechainInput(stage == alien::RackStage::master ? alien::PluginRuntime::masterIndex : stage == alien::RackStage::bus ? alien::PluginRuntime::busIndex(track) : stage == alien::RackStage::returnTrack ? alien::PluginRuntime::returnIndex(track) : track,fx); };
        mixerPanel.trackSidechainView().onKeyRequested = [this](alien::RackStage stage,int track,int fx,alien::KeySource from,int source) {
            const bool changed = runPluginCommand(alien::command::SetSidechain{stage,track,fx,from,source});
            mixerPanel.refreshSettings(); return changed;
        };
        if (auto xml = juce::parseXML(pluginListFile())) knownPlugins.recreateFromXml(*xml);
        controller.onBeforeSnapshot = [this] { snapshotPlugins(SnapshotReason::save); };
        controller.decorateSong = [this](alien::ArrangementPlayback& song) {
            const auto errors = decorateAra(song, pluginHost, *araCoordinator);
            if (errors.isNotEmpty()) timelineView.setStatus("ARA: " + errors.trim());
        };
        controller.onBeforeAutosaveSnapshot = [this] { snapshotPlugins(SnapshotReason::autosave); };
        controller.beforeStructureEdit = [this] { snapshotPlugins(SnapshotReason::whenEdited); };
        tabs.setTabBarDepth(0); // The top-bar view switch drives the tabs.
        tabs.setOutline(0);
        tabs.setIndent(0);
        tabs.getTabbedButtonBar().addChangeListener(this);
        addAndMakeVisible(workspace);
        workspace.onViewChanged = [this](bool) { releaseNotes(); syncViewButtons(); };
        workspace.onFxDockChanged = [this](bool visible) { if (visible) refreshFxDock(); };

        // The first clip starts out holding the piano roll's (empty) pattern and queued.
        controller.initializeStartupClip(0, 0, pianoRoll.getPattern());
        controller.pushDocumentToEngine();
        controller.publishClip(0, 0);
        controller.markAsNewBaseline();
        refreshAll();
        if(!alien::RecordingFile::unfinished().isEmpty()) audioTools.setStatus("Unfinished recording takes are available. Use Recover takes in Audio lab.");
        updateUndoState();

        typingInput.octaveChanged = [this] { updateOctave(); };
        updateOctave();
        // PARITY-23: the command palette sits on top of every child; the hint bar follows the mouse over them all.
        addChildComponent(palette);
        palette.onChoose = [this](int id) {
            if (alien::palette::isFactoryPresetId(id)) {
                if (devicesView.onPresetChanged) devicesView.onPresetChanged(alien::palette::factoryPresetIndex(id));
                return;
            }
            const int pluginIndex = alien::palette::pluginPaletteIndex(id);
            if (pluginIndex >= 0 && pluginIndex < static_cast<int>(palettePluginChoices.size())) {
                const auto& row = palettePluginChoices[static_cast<std::size_t>(pluginIndex)];
                if (row.blocked) return;
                showView(7);
                pluginPanel.pluginBrowser().select(row.choice);
                addPlugin(row.instrument, row.choice);
                return;
            }
            applicationToolbar.menuItemSelected(id, 0);
        };
        palette.onDismiss = [this] {
            releaseNotes();
            if (paletteReturnFocus != nullptr && paletteReturnFocus->isShowing()) paletteReturnFocus->grabKeyboardFocus();
            paletteReturnFocus = nullptr;
        };
        hintTracker = std::make_unique<alien::HintTracker>(hintBar, *this);
        keyboardState.addListener(this);
        const auto monitorLayout = alien::loadSurroundMonitorLayout();
        engine.surroundMonitor.set(monitorLayout);
        engine.cueOutput.altPair.store(alien::loadAltSpeakers());   // REQ-27
        mixerPanel.master().onAltSpeakersChosen = [](int pair) { alien::saveAltSpeakers(pair); };
        const auto savedAudio = alien::loadAudioDeviceSettings(alien::audioDeviceSettingsFile());
        auto audioError = alien::initialiseStartupAudio(audio, savedAudio.get(),
                                                        alien::channel_layout::channelCount(monitorLayout));
        juce::String audioFallbackNote;
        if (audioError.isNotEmpty()) audioFallbackNote = tryOtherOutputDevices(audioError);
        audio.addChangeListener(this);
        audio.addAudioCallback(&engine);
        // Opt-in OSC remote control (OscRemote.xml in the application-data folder); off unless that file turns it on.
        oscRemote.trackCount = [this] { return controller.document().trackCount(); };
        oscRemote.onClock = [this](const alien::osc_control::ClockAction& clock) { applyOscClock(clock); };
        oscRemote.onAction = [this](const alien::osc_control::Action& action) { applyOscAction(action); };
        applyOscRuntime(alien::loadOscSettings(alien::oscSettingsFile()), false);
        loadDjModule();
        const auto oscStatus = oscRuntimeStatusText();
        syncViewButtons();
        startTimerHz(20);
        resized();
        const auto startupNote = (audioFallbackNote + " " + oscStatus).trim();
        if (startupNote.isNotEmpty()) statusBar.setProjectStatus(startupNote, startupNote);
        if (audioError.isNotEmpty())
            showAudioErrorWhenVisible(juce::Component::SafePointer<MainComponent>(this), audioError);
        if (alien::ProjectController::hasRecoverableSession())
            offerRecoveryWhenVisible(juce::Component::SafePointer<MainComponent>(this));
        controller.resumeBackups();
    }

    ~MainComponent() override {
        if (channelMacroWindow != nullptr) delete channelMacroWindow.getComponent();
        if (historyWindow != nullptr) delete historyWindow.getComponent();
        alien::stock::ExternalInstrument::midiLabel = nullptr;
        pluginHost.onParameterTouched = {};
        pluginHost.linkedRacks = {};
        stopTimer();
        if (keySource != nullptr) keySource->removeKeyListener(this);
        tabs.getTabbedButtonBar().removeChangeListener(this);
        audio.removeChangeListener(this);
        releaseNotes();
        keyboardState.removeListener(this);
        if (audioWorkCancellation) audioWorkCancellation->store(true);
        if (exportCancellation) exportCancellation->store(true);
        engine.bounce.store(nullptr);
        if (scanCancel) scanCancel->store(true);
        scanPool.removeAllJobs(true, 20000);
        audioWorkPool.removeAllJobs(true, -1);
        // The DJ window and audio use the module; they go before it does.
        if (djModuleWindow != nullptr) delete djModuleWindow.getComponent();
        if (sessionPlayersWindow != nullptr) delete sessionPlayersWindow.getComponent();   // its timer reads the project
        if (chordAssistantWindow != nullptr) delete chordAssistantWindow.getComponent();   // so does this one's
        if (djAudio) { audio.removeAudioCallback(djAudio.get()); djAudio.reset(); }
        djModule.unload();
        audio.removeAudioCallback(&engine);
        engine.capture.store(nullptr);
        padBankWindow.reset();
        padBankChooser.reset();
        audioSettingsWindow = nullptr;
        oscSettingsWindow = nullptr;
        oscFeedback.disconnect();
        oscRemote.stop();
        audio.closeAudioDevice();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
        setLookAndFeel(nullptr);
    }

    void resized() override {
        auto area = getLocalBounds();
        applicationToolbar.setBounds(area.removeFromTop(alien::ApplicationToolbar::height));
        topBar.setBounds(area.removeFromTop(alien::TopBar::height));
        statusBar.setBounds(area.removeFromBottom(alien::StatusBar::height));
        hintBar.setBounds(area.removeFromBottom(alien::HintBar::height));
        keyboardDock.setVisible(keyboardVisible);
        keyboardDock.setBounds(keyboardVisible ? area.removeFromBottom(getHeight() < 760 ? alien::KeyboardDock::compactHeight
                                                                                       : alien::KeyboardDock::fullHeight)
                                               : juce::Rectangle<int>{});
        workspace.setBounds(area);
        palette.setBounds(getLocalBounds());
    }

    void paint(juce::Graphics& g) override { g.fillAll(alien::ui::colours::window); }

    // Ask to save unsaved changes, then run "then" unless the user cancels.
    void confirmDiscardChanges(const juce::String& action, std::function<void()> then) {
        if (controller.isBusy() || projectBusy) return;
        if (pluginHost.changed.exchange(false)) controller.runtimePluginEdited();
        if (!controller.isDirty()) { then(); return; }
        const auto name = projectName();
        auto* window = new juce::AlertWindow("Save changes to \"" + name + "\"?",
            "Your changes will be lost if you " + action + " without saving.",
            juce::MessageBoxIconType::NoIcon, this);
        window->addButton("Save", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Don't Save", 2);
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MainComponent> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, then](int result) {
            if (safe == nullptr) return;
            if (result == 2) then();
            else if (result == 1) safe->controller.save([then](bool saved) { if (saved) then(); });
        }), true);
    }

    // Close the app, prompting for unsaved changes first.
    // Called once the main window is up (Main.cpp), so tests that build this component never scan.
    void startBackgroundWork() {
        startupPluginScan();
        if (!alien::ProjectController::hasRecoverableSession()
            && alien::ProjectController::hasDefaultTemplate()
            && !controller.isDirty()
            && controller.currentFile() == juce::File{}) {
            controller.openTemplate(alien::ProjectController::defaultTemplateFile());
        }
    }
    void requestQuit(std::function<void()> quit) {
        if (activeCapture) { closeAfterTake = true; finishRecording(); return; }
        if (controller.isRecording()) {
            // Let a MIDI take finish first so what was played is kept (and offered for saving).
            controller.stopRecording();
            juce::Component::SafePointer<MainComponent> safe(this);
            juce::Timer::callAfterDelay(250, [safe, quit] {
                if (safe == nullptr) return;
                safe->controller.pollRecording();
                if (safe->controller.isRecording()) safe->controller.abandonRecording(); // the audio engine is not answering
                safe->requestQuit(quit);
            });
            return;
        }
        if (projectBusy) { audioTools.setStatus("Finish saving the take or audio operation before closing."); showView(6); return; }

        confirmDiscardChanges("close Alien Studio", [this, quit] {
            controller.discardRecovery();
            quit();
        });
    }

    // Supplied by the native main window, whose tracker retains normal bounds
    // while maximized. Layout persistence never touches the song or its history.
    std::function<alien::layout::WindowState()> captureMainWindow;
    std::function<void(const alien::layout::WindowState&)> restoreMainWindow;
    alien::layout::State windowLayoutState() const {
        alien::layout::State state;
        if (captureMainWindow) state.mainWindow = captureMainWindow();
        state.selectedView = juce::jlimit(0, alien::layout::viewCount - 1, tabs.getCurrentTabIndex());
        state.devices = workspace.isDeviceView(); state.keyboard = keyboardVisible;
        for (std::size_t i = 0; i < detachableViews.size(); ++i)
            if (detachableViews[i]) state.panels[i] = detachableViews[i]->layoutState();
        return state;
    }
    void restoreWindowLayout(const alien::layout::State& state) {
        if (!alien::layout::valid(state)) return;
        releaseNotes();
        dockingAll = true;
        for (std::size_t i = 0; i < detachableViews.size(); ++i)
            if (detachableViews[i]) detachableViews[i]->restoreLayout(state.panels[i]);
        dockingAll = false;
        tabs.setCurrentTabIndex(state.selectedView, false);
        changeListenerCallback(nullptr); // the restored editor uses the ordinary view/playback routing
        workspace.showDevices(state.devices); keyboardVisible = state.keyboard;
        resized(); syncViewButtons(); applicationToolbar.refreshState();
        if (auto* current = currentWorkspace(); !state.devices && current && current->isDetached()) current->bringToFront();
        else if (auto* root = getTopLevelComponent(); root != this) root->toFront(true);
    }
    bool saveWindowLayout(bool report = true) {
        if (!captureMainWindow) return false;
        const bool saved = alien::layout::save(alien::layout::defaultFile(), windowLayoutState());
        if (report) statusBar.setProjectStatus(saved ? "Window layout saved" : "Could not save window layout",
                                              alien::layout::defaultFile().getFullPathName());
        return saved;
    }
    void resetWindowLayout() {
        const auto state = alien::layout::defaultState();
        if (restoreMainWindow) restoreMainWindow(state.mainWindow);
        restoreWindowLayout(state);
        saveWindowLayout();
    }

    // PARITY-23: menu actions, factory presets and the plugin catalog, then opens the palette.
    void openCommandPalette() {
        if (!palette.isOpen()) paletteReturnFocus = juce::Component::getCurrentlyFocusedComponent();
        auto entries = applicationToolbar.paletteEntries();
        const auto presets = alien::palette::factoryPresetEntries();
        entries.insert(entries.end(), presets.begin(), presets.end());
        palettePluginChoices = alien::PluginBrowser::entriesFor(knownPlugins, pluginPanel.isBlocked);
        const auto plugins = alien::palette::pluginPaletteEntries(palettePluginChoices);
        entries.insert(entries.end(), plugins.begin(), plugins.end());
        palette.setEntries(std::move(entries));
        palette.open();
    }

    void releaseNotes() {
        engine.factoryPresetPreview.stop(); engine.samplePreview.stop();
        pianoRoll.releaseAudition();
        drumPanel.releaseAuditions();
        typingInput.release();
        keyboardState.allNotesOff(0);
        devicesView.midi().resetTestButtons();
        engine.midi.requestReset();
        engine.notes.panic.store(true);
    }

    // Switching between our own main/detached windows must not reset live MIDI.
    // Defer until the new foreground window is established, then panic on app blur.
    void applicationWindowDeactivated() {
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::MessageManager::callAsync([safe]{if(safe&&!juce::Process::isForegroundProcess())safe->releaseNotes();});
    }

private:
    alien::mcu::Strip mcuStrip(int row) const {
        const auto& document = controller.document();
        if (row < 0 || row >= document.trackCount()) return {};
        const auto& track = document.tracks[static_cast<std::size_t>(row)];
        const auto& settings = track.settings;
        auto name = track.name.isNotEmpty() ? track.name : "Track " + juce::String(row + 1);
        if (name.startsWith("Track ")) {
            const auto suffix = name.substring(6);
            if (suffix.isNotEmpty() && suffix.containsOnly("0123456789")) name = "Trk " + suffix;
        }
        const auto level = settings.gain > 0 ? juce::String(juce::Decibels::gainToDecibels(settings.gain), 1) : juce::String("-inf");
        return {document.trackId(alien::TrackRole::session, row).value, name.toStdString(), level.toStdString(),
                settings.gain, settings.pan, settings.mute, settings.solo, document.selectedTrack == row};
    }

    // PARITY-19 slice 1: one accepted OSC message, on the message thread, through the same commands a mapped MIDI
    // control uses (a fader move within the history's coalescing time is one Undo step; transport and tempo are plain).
    bool oscClockFollowActive() const noexcept {
        return oscSettings.clockFollowEnabled
            && engine.syncSource.load(std::memory_order_acquire) == alien::SyncSource::osc;
    }

    // Message thread only: publish SyncCommands when Sync: OSC + clock follow are on.
    void applyOscClock(const alien::osc_control::ClockAction& clock) {
        if (!oscClockFollowActive()) return;
        using ClockKind = alien::osc_control::ClockKind;
        const auto generation = engine.externalSync.generation();
        if (generation == 0) return;
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const double tempo = engine.bpm.load(std::memory_order_relaxed);
        alien::SyncCommand command{generation, alien::SyncSource::osc, alien::SyncAction::stop, 0.0, tempo, 0, nowMs};
        switch (clock.kind) {
        case ClockKind::start:
            command.action = alien::SyncAction::start;
            break;
        case ClockKind::stop:
            command.action = alien::SyncAction::stop;
            break;
        case ClockKind::tempo:
            command.action = alien::SyncAction::setTempo;
            command.tempo = clock.value;
            break;
        case ClockKind::beat:
            command.action = alien::SyncAction::setBeatPhase;
            command.position = clock.value;
            break;
        }
        engine.externalSync.publish(command);
    }

    void applyOscAction(const alien::osc_control::Action& action) {
        using Kind = alien::osc_control::Kind;
        using namespace alien::command;
        // When OSC is the sync source, play/stop/tempo already go through applyOscClock → SyncCommand.
        if (oscClockFollowActive()
            && (action.kind == Kind::play || action.kind == Kind::stop || action.kind == Kind::tempo))
            return;
        const bool countIn = engine.recording.phase.load() == alien::RecordControls::countIn;
        CommandEngine commands(controller);
        const auto key = "OSC " + juce::String(static_cast<int>(action.kind)) + " " + juce::String(action.track);
        switch (action.kind) {
        case Kind::play: if (!engine.playing.load() && !countIn) togglePlay(); return;
        case Kind::stop: if (engine.playing.load() || countIn) togglePlay(); return;
        case Kind::tempo: commands.execute(SetTempo{static_cast<double>(action.value)}); return;
        case Kind::trackVolume: commands.execute(SetTrackVolume{action.track, action.value}, key); return;
        case Kind::trackPan: commands.execute(SetTrackPan{action.track, action.value}, key); return;
        case Kind::trackMute: commands.execute(SetTrackMute{action.track, action.value > 0.5}); return;
        case Kind::trackSolo: commands.execute(SetTrackSolo{action.track, action.value > 0.5}); return;
        case Kind::masterVolume: commands.execute(SetMasterVolume{action.value}, key); return;
        }
    }

    void performMcuAction(const alien::mcu::Action& action) {
        using Action = alien::mcu::Action;
        using namespace alien::command;
        const bool countIn = engine.recording.phase.load() == alien::RecordControls::countIn;
        switch (action.kind) {
        case Action::start: if (!engine.playing.load() && !countIn) togglePlay(); return;
        case Action::stop: if (engine.playing.load() || countIn) togglePlay(); return;
        case Action::record: toggleRecording(); return;
        default: break;
        }
        if (projectBusy) return;
        CommandEngine commands(controller);
        const auto gesture = [&] { return "MCU fader " + juce::String(static_cast<juce::uint64>(action.gesture)); };
        if (action.kind == Action::master) {
            commands.execute(SetMasterVolume{alien::mcu::faderGain(action.value, alien::maxMasterGain)}, gesture(), true);
            return;
        }
        const auto& document = controller.document();
        const int row = document.trackSlot(alien::TrackId{action.track}, alien::TrackRole::session);
        if (row < 0 || row >= document.trackCount()) return;
        const auto& settings = document.tracks[static_cast<std::size_t>(row)].settings;
        switch (action.kind) {
        case Action::fader:
            commands.execute(SetTrackVolume{row, alien::mcu::faderGain(action.value, 2.0)}, gesture(), true);
            break;
        case Action::pan:
            commands.execute(SetTrackPan{row, std::clamp(settings.pan + action.value * 0.02, -1.0, 1.0)},
                             "MCU pan " + juce::String(static_cast<juce::uint64>(action.track)));
            break;
        case Action::mute: commands.execute(SetTrackMute{row, !settings.mute}); break;
        case Action::solo: commands.execute(SetTrackSolo{row, !settings.solo}); break;
        case Action::select:
            if (row != document.selectedTrack) {
                controller.selectClip(row, document.selectedScene);
                rollTarget = {};
                loadSelectedClip();
            }
            break;
        default: break;
        }
    }

    alien::launchpad_x::ClipState surfaceClipState(int track, int scene) const {
        using State = alien::launchpad_x::ClipState;
        const auto& document = controller.document();
        if (!document.isValidCell(track, scene)) return State::empty;
        const auto& clip = document.clip(track, scene);
        if (clip.audioOffline()) return State::offline;
        if (clip.rackClip == 0 && !clip.hasAudio() && clip.notes().notes.empty() && !document.cellClip(track, scene))
            return State::empty;

        const auto index = static_cast<std::size_t>(track);
        if (clip.rackClip != 0) {
            if (engine.activeTrackRackClip[index].load() == clip.rackClip) return State::playing;
            if (engine.queuedTrackRackClip[index].load() == clip.rackClip) return State::queued;
        } else {
            if (engine.activePianoRollClip[index].load() == scene) return State::playing;
            if (engine.requestedPianoRollClip[index].load() == scene) return State::queued;
        }
        return State::ready;
    }

    void syncMidiFx() {
        std::array<alien::midifx::ChainSettings, alien::midiFxTracks> chains{};
        const auto& document = controller.document();
        for (int i = 0; i < std::min(document.trackCount(), static_cast<int>(chains.size())); ++i)
            chains[static_cast<std::size_t>(i)] = document.tracks[static_cast<std::size_t>(i)].settings.midiFx;
        devicesView.midiEffects().setChains(chains);
    }

    void syncMidiOutputTargets() {
        std::array<alien::MidiOutputTarget, alien::midiOutputTracks> targets{};
        const auto& document = controller.document();
        for (int i = 0; i < std::min(document.trackCount(), static_cast<int>(targets.size())); ++i)
            targets[static_cast<std::size_t>(i)] = document.tracks[static_cast<std::size_t>(i)].settings.midiOut;
        devicesView.midiOut().setTrackTargets(targets);
    }

    void addWorkspace(const juce::String& title,juce::Component& view) {
        static_assert(alien::ApplicationToolbar::viewCount == alien::layout::viewCount);
        const int index=tabs.getNumTabs();
        jassert(index<static_cast<int>(detachableViews.size()));
        auto panel=std::make_unique<alien::DetachableView>(title,view);
        panel->onWindowOpened=[this](juce::Component& window){window.addKeyListener(this);typingInput.addAuxiliaryRoot(window);};
        panel->onWindowClosed=[this](juce::Component& window){window.removeKeyListener(this);typingInput.removeAuxiliaryRoot(window);};
        panel->onWindowDeactivated=[this]{applicationWindowDeactivated();};
        panel->onDocked=[this,index]{
            if(!dockingAll){showView(index);if(auto* window=getTopLevelComponent())window->toFront(true);}
            applicationToolbar.refreshState();
        };
        tabs.addTab(title,alien::ui::colours::surface,panel.get(),false);
        detachableViews[static_cast<size_t>(index)]=std::move(panel);
    }
    alien::DetachableView* currentWorkspace() const {
        const int index=tabs.getCurrentTabIndex();
        return index>=0&&index<static_cast<int>(detachableViews.size())?detachableViews[static_cast<size_t>(index)].get():nullptr;
    }
    void wireApplicationToolbar() {
        using Menu=alien::ApplicationToolbar;
        applicationToolbar.queryState=[this] {
            Menu::State s;
            s.busy=projectBusy||controller.isBusy();
            s.pluginsOff=pluginHost.externalPluginsOff;
            s.djModuleFound=djModuleFound;
            s.recording=controller.isRecording()||activeCapture!=nullptr;
            s.playing=engine.playing.load();s.view=tabs.getCurrentTabIndex();
            s.deviceView=workspace.isDeviceView();s.keyboardVisible=keyboardVisible;
            s.metronome=controller.document().recording.metronome;s.songMode=songPlayback;
            s.hasSong=controller.timeline().hasRegions();
            s.hasLoop=controller.timeline().loopEnd>controller.timeline().loopStart;
            if(auto* current=currentWorkspace())s.viewDetached=current->isDetached();
            for(const auto& view:detachableViews)if(view&&view->isDetached())s.hasDetachedViews=true;
            if(controller.canUndo())s.undoLabel=controller.undoLabel();
            if(controller.canRedo())s.redoLabel=controller.redoLabel();
            return s;
        };
        applicationToolbar.queryVersions=[this] {
            Menu::Versions v;
            v.keep=alien::ProjectController::keepsVersionHistory();
            for(const auto& version:alien::ProjectController::projectVersions(controller.currentFile()))
                v.labels.add(alien::ProjectController::versionLabel(version));
            return v;
        };
        applicationToolbar.queryBackupFolder=[] { return alien::ProjectController::backupFolder().getFullPathName(); };
        applicationToolbar.queryRecentProjects=[this] {
            Menu::RecentProjects r;
            const auto files=alien::ProjectController::recentProjects();
            for(const auto& f:files) r.labels.add(alien::ProjectController::recentProjectLabel(f,files));
            return r;
        };
        applicationToolbar.queryTemplates=[this] {
            Menu::Templates t;
            t.hasDefault=alien::ProjectController::hasDefaultTemplate();
            for(const auto& f:alien::ProjectController::projectTemplates())
                t.labels.add(alien::ProjectController::templateLabel(f));
            return t;
        };
        applicationToolbar.onCommand=[this](int id) {
            using Menu=alien::ApplicationToolbar;
            if(id>=Menu::viewBase&&id<Menu::viewBase+Menu::viewCount){showView(id-Menu::viewBase);return;}
            if(id>=Menu::versionBase&&id<Menu::versionBase+Menu::versionCount){openProjectVersion(id-Menu::versionBase);return;}
            if(id>=Menu::recentBase&&id<Menu::recentBase+Menu::recentCount){openRecentProject(id-Menu::recentBase);return;}
            if(id>=Menu::templateBase&&id<Menu::templateBase+Menu::templateCount){openProjectTemplate(id-Menu::templateBase);return;}
            switch(id) {
                case Menu::newProject:newProject();break;
                case Menu::newEmptyProject:newEmptyProject();break;
                case Menu::openProject:openProject();break;
                case Menu::openPluginsOff:openProjectPluginsOff();break;
                case Menu::importTracks:importProjectTracks();break;
                case Menu::importForeignProject:importForeignProject();break;
                case Menu::exportForeignProject:exportForeignProject();break;
                case Menu::loadOffPlugins:loadSwitchedOffPlugins();break;
                case Menu::saveTemplate:controller.chooseTemplateToSave();break;
                case Menu::saveDefaultTemplate:controller.saveAsDefaultTemplate();break;
                case Menu::clearDefaultTemplate:clearDefaultTemplate();break;
                case Menu::clearRecentProjects:clearRecentProjects();break;
                case Menu::save:controller.save();break;
                case Menu::saveAs:controller.chooseSavePath(false);break;
                case Menu::savePortable:controller.chooseSavePath(true);break;
                case Menu::savePreview:savePreview();break;
                case Menu::publishSnapshot:chooseSharedSnapshot(true);break;
                case Menu::openSharedSnapshot:chooseSharedSnapshot(false);break;
                case Menu::chooseBackupFolder:chooseBackupFolder();break;
                case Menu::backUpNow:controller.backUpNow();break;
                case Menu::openBackupFolder: {
                    const auto folder=alien::ProjectController::backupFolder();
                    if(folder.isDirectory())folder.startAsProcess();
                    else if(folder!=juce::File{})statusBar.setProjectStatus("The backup folder is not available",folder.getFullPathName());
                    break;
                }
                case Menu::stopBackups:
                    if(alien::ProjectController::setBackupFolder({}))statusBar.setProjectStatus("Saves are no longer backed up. The backups already made stay where they are.",{});
                    else backupSettingFailed();
                    break;
                case Menu::keepVersionHistory: {
                    const bool keep=!alien::ProjectController::keepsVersionHistory();
                    if(!alien::ProjectController::setKeepVersionHistory(keep))
                        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,"Version history",
                            "Alien Studio could not store this setting.","OK",this);
                    break;
                }
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
                case Menu::separateAudioStems:chooseAudioForSeparation();break;
#endif
                case Menu::addStemsFromFolder:chooseStemFolder();break;
                case Menu::exportSong:showView(5);chooseWavExport();break;
                case Menu::exportLoop:showView(5);chooseWavExport(controller.timeline().loopStart,controller.timeline().loopEnd);break;
                case Menu::exportMidi:showView(5);chooseMidiSongExport();break;
                case Menu::quit:if(auto* app=juce::JUCEApplication::getInstance())app->systemRequestedQuit();break;
                case Menu::undo:undo();break;
                case Menu::redo:redo();break;
                case Menu::undoHistory:showUndoHistory();break;
                case Menu::fileNaming:showFileNaming();break;
                case Menu::devices:case Menu::midiSettings:workspace.showDevices(true);break;
                case Menu::keyboard:
                    // Release the UI's held notes without interrupting external MIDI or playback.
                    typingInput.release();keyboardState.allNotesOff(1);
                    keyboardVisible=!keyboardVisible;resized();break;
                case Menu::playStop:togglePlay();break;
                case Menu::record:if(activeCapture)finishRecording();else toggleRecording();break;
                case Menu::metronome: {
                    auto settings=controller.document().recording;settings.metronome=!settings.metronome;
                    changeRecordSettings(settings);break;
                }
                case Menu::songMode:setSongMode(!songPlayback);break;
                case Menu::audioSettings:showAudioSettings();break;
                case Menu::oscSettings:showOscSettings();break;
                case Menu::chordAssistant:showChordAssistant();break;
                case Menu::sessionPlayers:showSessionPlayers();break;
                case Menu::recordingOptions:topBar.openRecordingOptions();break;
                case Menu::plugins:showView(7);break;
                case Menu::sampleBrowser:workspace.showDevices(true);devicesView.samples().focusSearch();break;
                case Menu::presetBrowser:workspace.showDevices(true);devicesView.presets().focusSearch();break;
                case Menu::pluginBrowser:showView(7);pluginPanel.pluginBrowser().focusSearch();break;
                case Menu::detachView:if(auto* view=currentWorkspace())view->detach();break;
                case Menu::dockView:if(auto* view=currentWorkspace())view->dock();break;
                case Menu::dockAllViews:
                    dockingAll=true;for(auto& view:detachableViews)if(view)view->dock();dockingAll=false;break;
                case Menu::saveWindowLayout:saveWindowLayout();break;
                case Menu::resetWindowLayout:resetWindowLayout();break;
                case Menu::recoverTakes:showView(6);chooseTakeRecovery();break;
                case Menu::shortcuts: showAppearance(); break;
                case Menu::commandPalette:openCommandPalette();break;
                case Menu::userManual:openHelpDocument(alien::help::Document::userManual);break;
                case Menu::whatsNew:openHelpDocument(alien::help::Document::whatsNew);break;
                case Menu::scriptConsole:openScriptConsole();break;
                case Menu::djModule:openDjModule();break;
                case Menu::about:
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,"About Alien Studio",
                        "Alien Studio 0.1.0\nAn original, free and open-source digital audio workstation.\n\n"
                        "Create patterns, arrange songs, record audio and MIDI, and host VST3 instruments and effects.","OK",this);break;
                default:break;
            }
            applicationToolbar.refreshState();
        };
    }

    // The recording options, as one undo step that repeated changes share. A refused change puts the
    // top bar back to what the project holds.
    // MIDI-09: the project tuning is one Undo step; the built-in synths take it for their next notes.
    void setProjectTuning(const alien::ProjectTuning& tuning) {
        const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetProjectTuning{
            juce::String::fromUTF8(tuning.name.c_str(), static_cast<int>(tuning.name.size())), tuning.cents, tuning.mapping});
        topBar.setTuning(controller.document().tuning);
        const auto& m = tuning.mapping;
        const auto mapped = m.isDefault() ? juce::String(" notes per period, middle C unchanged)")
            : " notes per period; keyboard mapping " + juce::String::fromUTF8(m.name.c_str(), static_cast<int>(m.name.size())) + ": key "
              + juce::String(m.middle) + " plays the first note, key " + juce::String(m.reference) + " is " + juce::String(m.referenceHz, 2) + " Hz)";
        if (!result.ok) statusBar.setProjectStatus("The tuning was not changed: " + result.error, {});
        else statusBar.setProjectStatus(tuning.standard() ? juce::String("Tuning: standard 12-tone equal.")
            : "Tuning: " + juce::String::fromUTF8(tuning.name.c_str(), static_cast<int>(tuning.name.size())) + " (" + juce::String(static_cast<int>(tuning.cents.size()))
              + mapped + ". The built-in synths and Channel Rack samples play it; plugins, drum pads and audio clips do not.", {});
    }
    // MIDI-09 part 3: a Scala keyboard mapping for the current tuning (the standard one becomes 12-tone equal from a
    // list, since a mapping needs degrees). One Undo step; a mapping that does not fit the tuning is refused with why.
    void loadKeyboardMappingFile() {
        tuningChooser = std::make_unique<juce::FileChooser>("Load a Scala keyboard mapping", juce::File{}, "*.kbm");
        juce::Component::SafePointer<MainComponent> safe(this);
        const auto scope = controller.document().identityScope;
        tuningChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe, scope](const juce::FileChooser& chooser) {
            const auto file = chooser.getResult();
            if (!safe || file == juce::File{} || safe->controller.document().identityScope != scope) return;
            if (file.getSize() > 64 * 1024) { safe->statusBar.setProjectStatus("That file is too large to be a Scala keyboard mapping.", {}); return; }
            alien::KeyboardMapping mapping;
            std::string error;
            if (!alien::tuning::parseKeyboardMapping(file.loadFileAsString().toStdString(), mapping, error)) {
                safe->statusBar.setProjectStatus(file.getFileName() + ": " + juce::String(error), {});
                return;
            }
            mapping.name = file.getFileNameWithoutExtension().toStdString().substr(0, alien::ProjectTuning::maxNameLength);
            auto tuning = safe->controller.document().tuning;
            if (tuning.standard()) tuning = alien::tuning::equalDivisions(12, "12-tone equal");
            tuning.mapping = std::move(mapping);
            if (!tuning.valid()) { safe->statusBar.setProjectStatus(file.getFileName() + ": " + juce::String(tuning.problem()), {}); return; }
            safe->setProjectTuning(tuning);
        });
    }
    void loadTuningFile() {
        tuningChooser = std::make_unique<juce::FileChooser>("Load a Scala tuning", juce::File{}, "*.scl");
        juce::Component::SafePointer<MainComponent> safe(this);
        const auto scope = controller.document().identityScope;
        tuningChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe, scope](const juce::FileChooser& chooser) {
            const auto file = chooser.getResult();
            if (!safe || file == juce::File{} || safe->controller.document().identityScope != scope) return;
            if (file.getSize() > 256 * 1024) { safe->statusBar.setProjectStatus("That file is too large to be a Scala tuning.", {}); return; }
            alien::ProjectTuning tuning;
            std::string error;
            if (!alien::tuning::parseScala(file.loadFileAsString().toStdString(), tuning, error)) {
                safe->statusBar.setProjectStatus(file.getFileName() + ": " + juce::String(error), {});
                return;
            }
            safe->setProjectTuning(tuning);
        });
    }
    void changeRecordSettings(const alien::RecordSettings& settings) {
        const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetRecordSettings{settings}, "recordSettings");
        if (!result.ok) topBar.setRecordSettings(controller.document().recording);
    }

    // Wiring ------------------------------------------------------------------
    void wireTopBar() {
        topBar.onViewSelected = [this](int index) { showView(index); };
        topBar.onPlayToggled = [this] { togglePlay(); };
        topBar.onSyncSourceChanged = [this](int source) {
            using alien::SyncSource;
            const auto selected = static_cast<SyncSource>(juce::jlimit(0, static_cast<int>(SyncSource::osc), source));
            alien::SyncSettings settings;
            settings.source = selected;
            // P0 WS-2: the choice is a project setting (one Undo step, saved with the project); the live clock follows it.
            if (!alien::command::CommandEngine(controller).execute(alien::command::SetSyncSource{settings}, "syncSource").ok) {
                topBar.setSyncSource(static_cast<int>(engine.syncSource.load()));
                return;
            }
            if (engine.syncSource.load() != selected) applySyncSource(selected);
        };
        controllerDispatcher.launchScene = [this](int scene) { sessionView.handleControllerAction(scene); };
        controllerDispatcher.launchClip = [this](int track, int scene) { sessionView.handleControllerClip(track, scene); };
        controllerDispatcher.releaseClip = [this](int track, int scene) { sessionView.handleControllerClipRelease(track, scene); };
        controllerDispatcher.stopAll = [this] { sessionView.handleControllerAction(-1); };
        controllerDispatcher.isPlaying = [this] { return engine.playing.load(); };
        controllerDispatcher.togglePlay = [this] { togglePlay(); };
        controllerDispatcher.macrosChanged = [this] { applyMacros(false); };   // P0 WS-3 part 2
        controllerDispatcher.getCrossfadePosition = [this] { return engine.crossfadePosition.load(std::memory_order_relaxed); };
        controllerDispatcher.setCrossfadePosition = [this](float position) {
            if (!std::isfinite(position) || position < -1.0f || position > 1.0f) return false;
            engine.crossfadePosition.store(position, std::memory_order_relaxed);
            return true;
        };
        controllerDispatcher.setPluginParameter = [this](const alien::automation::ParameterTarget& target, float value) {   // part 3
            return pluginHost.setParameterFromControl(target, value);
        };
        controllerDispatcher.getPluginParameter = [this](const alien::automation::ParameterTarget& target) -> std::optional<float> {
            if (const auto touch = pluginHost.parameterTouch(target)) return touch->current;
            return std::nullopt;
        };
        sessionView.lastTouchedParameter = [this] { return pluginHost.lastTouchedParameter(); };
        sessionView.onControllerLearnArmed = [this] {
            stopHoverMap();
            cancelPluginMidiLearn();
            mixerPanel.cancelTalkbackLearn();
        };
        pluginHost.linkedRacks = [this](int rack) {
            std::vector<int> peers;
            const auto& d = controller.document();
            if (rack < 0 || rack >= d.trackCount()) return peers;
            const auto* folder = d.trackFolders.folderOf(d.trackId(alien::TrackRole::session, rack));
            if (folder == nullptr || !folder->linkParameters) return peers;
            for (int t = 0; t < d.trackCount(); ++t)
                if (t != rack && !d.tracks[static_cast<std::size_t>(t)].settings.frozen()
                    && d.trackFolders.folderOf(d.trackId(alien::TrackRole::session, t)) == folder) peers.push_back(t);
            return peers;
        };
        pluginHost.onParameterTouched = [this](const alien::automation::ParameterTarget& target) {
            if (pluginLearn.armed()) touchPluginMidiLearn(target);
            else sessionView.learnPluginParameter(target);
        };
        pluginHost.learnHooks.arm = [this](std::uint64_t instance) { armPluginMidiLearn(instance); };
        pluginHost.learnHooks.cancel = [this] { cancelPluginMidiLearn(); };
        pluginHost.learnHooks.clear = [this](std::uint64_t instance) { clearPluginMidiLearn(instance); };
        pluginHost.learnHooks.armed = [this](std::uint64_t instance) { return pluginLearn.armed() && pluginLearn.instance() == instance; };
        pluginHost.learnHooks.canClear = [this](std::uint64_t instance) { return pluginMappingOfLastTouched(instance) != nullptr; };
        pluginHost.learnHooks.status = [this](std::uint64_t instance) { return pluginMidiLearnStatus(instance); };
        topBar.onSongModeToggled = [this](bool on) { setSongMode(on); };
        topBar.onRecordToggled = [this] { toggleRecording(); };
        topBar.onMetronomeToggled = [this](bool on) {
            auto settings = controller.document().recording;
            settings.metronome = on;
            changeRecordSettings(settings);
        };
        topBar.onRecordSettingsChanged = [this](const alien::RecordSettings& settings) { changeRecordSettings(settings); };
        topBar.onNoteRepeat = [this](int rate) {   // MIDI-07
            engine.noteRepeatRate.store(rate);
            statusBar.setProjectStatus(rate == 0 ? juce::String("Note repeat is off.")
                                                 : "Note repeat: held keys repeat every " + juce::String(alien::NoteRepeat::rateNames[static_cast<std::size_t>(rate)]) + " note, in time with the transport.", {});
        };
        topBar.onMpe = [this](bool on) {   // MIDI-08
            engine.mpeMode.store(on);
            statusBar.setProjectStatus(on ? juce::String("MPE is on: each live note bends up to 48 semitones and follows its own pressure and slide on the built-in synths.")
                                          : juce::String("MPE is off: pitch bend spans 2 semitones and pressure and slide are ignored by the built-in synths."), {});
        };
        topBar.onArpeggiator = [this](int rate, int order, int octaves) {   // INTEL-01
            engine.arpOrder.store(order); engine.arpOctaves.store(octaves); engine.arpRate.store(rate);
            statusBar.setProjectStatus(rate == 0 ? juce::String("The arpeggiator is off.")
                : "Arpeggiator: held keys play one at a time, " + juce::String(alien::Arpeggiator::orderNames[static_cast<std::size_t>(order)]).toLowerCase()
                    + ", every " + juce::String(alien::NoteRepeat::rateNames[static_cast<std::size_t>(rate)]) + " note over "
                    + (octaves == 1 ? juce::String("1 octave") : juce::String(octaves) + " octaves") + ", in time with the transport.", {});
        };
        topBar.onPlayInKey = [this](int mode) {
            engine.liveScaleMask.store(alien::music::scaleClasses(controller.document().musicalScale));
            engine.liveKeyMode.store(mode);
            if (mode != 0 && !controller.document().musicalScale.defined)
                statusBar.setProjectStatus("Play in key: no project scale is set, so notes play as they are until you set one (or outside Song chords).", {});
        };
        topBar.onLoopRecordBars = [this](int bars) { controller.setLoopRecordBars(bars); };
        topBar.onTuning = [this](int choice) {   // MIDI-09
            if (choice == alien::TopBar::tuningLoadFile) { loadTuningFile(); return; }
            if (choice == alien::TopBar::tuningLoadMapping) { loadKeyboardMappingFile(); return; }
            if (choice == alien::TopBar::tuningClearMapping) {
                auto tuning = controller.document().tuning; tuning.mapping = {};
                setProjectTuning(tuning); return;
            }
            const auto& builtIns = alien::tuning::builtIns();
            if (choice == 0) setProjectTuning({});
            else if (choice >= 1 && choice <= static_cast<int>(builtIns.size())) setProjectTuning(builtIns[static_cast<std::size_t>(choice - 1)]);
        };
        topBar.onTempoChanged = [this](double bpm) {
            if (topBar.isTempoDragging()) controller.auditionTempo(bpm);
            else commitTempo(bpm);
        };
        topBar.onTempoCommitted = [this] { commitTempo(topBar.tempoValue()); };
        topBar.onNew = [this] { newProject(); };
        topBar.onOpen = [this] { openProject(); };
        topBar.onSave = [this] { controller.save(); };
        topBar.onSavePortable = [this] { controller.chooseSavePath(true); };
        topBar.onUndo = [this] { undo(); };
        topBar.onRedo = [this] { redo(); };
    }

    void commitTempo(double bpm) {
        const auto result = alien::command::setProjectTempo(controller, bpm);
        topBar.setTempo(controller.document().bpm);
        if (!result.ok) timelineView.setStatus(result.error);
    }

    void togglePlay() {
        if (engine.arrangementPreparing.load()) return;
        if (realtimeExport) { timelineView.setStatus("A real-time export is playing the Song. Click Cancel export to stop it."); return; }
        // During a count-in the transport has not started, so Play/Stop cancels the take instead.
        if (engine.recording.phase.load() == alien::RecordControls::countIn) { controller.stopRecording(); return; }
        if (engine.syncSource.load() == alien::SyncSource::mtc) {
            statusBar.setProjectStatus("The external MIDI Time Code source controls Song playback.", {});
            return;
        }
        releaseNotes();
        const bool starting = !engine.playing.load();
        // Playing the song with nothing on it is silent; say why instead of leaving the transport running for no reason.
        if (starting && engine.patternMode.load() == alien::songMode && !controller.timeline().hasRegions())
            statusBar.setProjectStatus("The Song is empty. Open the Song view and place a pattern or clip, then press Play.",
                                       "Song mode plays the arrangement. Drag a pattern or clip onto a lane in the Song view, or double-click a lane.");
        engine.playing.store(starting);
    }

    // "Song mode": Play plays the whole song from any view. Off, each view plays its own pattern or clips.
    void setSongMode(bool on) {
        on = on || engine.syncSource.load() == alien::SyncSource::mtc;
        songPlayback = on;
        topBar.setSongMode(on);
        const int mode = modeForTab(tabs.getCurrentTabIndex());
        if (engine.patternMode.exchange(mode) != mode) releaseNotes();
        if (on && !controller.timeline().hasRegions())
            statusBar.setProjectStatus("Song mode is on, but the Song is empty. Place patterns or clips in the Song view.",
                                       "Song mode plays the arrangement. Drag a pattern or clip onto a lane in the Song view, or double-click a lane.");
    }

    // The Arrangement screen: a click on the ruler (or a marker) picks where playback starts or jumps to, Space is
    // the transport, and double-clicking a clip opens what it plays.
    void wireTimeline() {
        timelineView.onExport = [this](std::int64_t from, std::int64_t to) { chooseWavExport(from, to); };
        timelineView.onExportStems = [this](std::int64_t from, std::int64_t to) { chooseStemExport(from, to); };
        timelineView.onExportMidi = [this](std::int64_t from, std::int64_t to) { chooseMidiSongExport(from, to); };
        timelineView.onShowVideo = [this] { showVideoWindow(); };   // PARITY-43
        timelineView.onExportVideo = [this] { chooseVideoExport(); };
        timelineView.onAddGrooveToPool = [this](const juce::String& name, const alien::groove::Template& groove) {
            return pianoRoll.addGrooveToPool(name, groove);
        };
        timelineView.onListGrooves = [this] { return pianoRoll.groovePool(); };
        timelineView.onFreezeTrack=[this](int track){startTrackFreeze(track);};
        // The automation editor offers the parameters of the plugins on the chosen track (T1-09).
        timelineView.trackAutomation().pluginParameters = [this](int track) {
            std::vector<alien::TrackAutomationEditor::PluginParameter> list;
            for (auto& choice : pluginHost.parameterChoices(track, 0, 0, true)) list.push_back({std::move(choice.target), choice.plugin, choice.parameter});
            return list;
        };
        // ...and on the master, the returns and buses in use, and the Channel Rack's instruments.
        timelineView.trackAutomation().pluginTargets = [this] { return alien::PluginHost::automationTargets(controller.document()); };
        timelineView.onUnfreezeTrack=[this](int track){
            const auto result=alien::command::CommandEngine(controller).execute(alien::command::UnfreezeTrack{track});
            if(result.ok && result.changed){refreshExtraViews();timelineView.setStatus("Track unfrozen; original clips and saved settings restored.");}
            else if(!result.ok)timelineView.setStatus(result.error);
        };
        timelineView.onTitleChanged = [this] { if (tabs.getCurrentTabIndex() == 5) updateEditorTitle(); };
        auto& canvas = timelineView.timelineCanvas();
        canvas.canSplitStereo = [this](std::uint32_t id) { return alien::stereo_split::refusal(controller.document(), id).isEmpty(); };
        canvas.onSplitStereo = [this](std::uint32_t id) {
            if (exportCancellation || projectBusy || controller.isBusy()) return;
            controller.splitStereoClip(id, songTakeFolder(), [this](const juce::String& error) {
                timelineView.setStatus(error.isNotEmpty() ? error : juce::String("Split into two mono tracks. The original clip is muted."));
            });
        };
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
        canvas.onSeparateRange = [this](const alien::timeline::Ids& clips, std::int64_t from, std::int64_t to) { separateTimeRange(clips, from, to); };
#endif
        canvas.canEditInPlugin = [this](int row) {
            const auto inserts = pluginHost.araInserts();
            return std::any_of(inserts.begin(), inserts.end(), [&](const auto& insert) { return insert.track == row; });
        };
        canvas.onEditInPlugin = [this](int row, std::uint32_t region) {
            const auto problem = pluginHost.openEditor(row, alien::fxSlotCode(0), region);
            if (problem.isNotEmpty()) timelineView.setStatus(problem);
        };
        canvas.onNotesFromPlugin = [this](int row, std::uint32_t region) {
            if (exportCancellation || projectBusy || controller.isBusy()) return;
            juce::String problem;
            const auto notes = pluginHost.araNotes(row, alien::fxSlotCode(0), region, problem);   // waits for the plug-in's analysis
            if (problem.isEmpty()) problem = alien::ara_notes::toNewTrack(controller, region, notes);
            refreshAll();
            timelineView.setStatus(problem.isNotEmpty() ? problem : juce::String("The plug-in's notes are on a new track. Give it an instrument to hear them."));
        };
        canvas.onConsolidate = [this](const alien::timeline::Ids& clips, std::int64_t from, std::int64_t to) {
            if (exportCancellation || projectBusy || controller.isBusy()) return;
            if (!controller.canEditMidiClips()) {
                timelineView.setStatus("Stop recording before consolidating Song clips.");
                return;
            }
            if (!controller.document().canAddTrack()) {
                timelineView.setStatus("Consolidation needs a free track.");
                return;
            }
            const auto folder = songTakeFolder();
            if (const auto result = folder.createDirectory(); result.failed()) {
                timelineView.setStatus("Cannot create the Song takes folder. " + result.getErrorMessage());
                return;
            }
            alien::ExportFileSettings settings;
            settings.bitDepth = 32;
            settings.dither = false;
            exportWav(folder.getChildFile("Consolidated-" + juce::Uuid().toString() + ".wav"),
                      from, to, false, false, settings, clips);
        };
        // The audio callback receives only the enabled inputs, in order; a track's input counts among those.
        canvas.inputNames = [this] {
            juce::StringArray names;
            if (auto* device = audio.getCurrentAudioDevice()) {
                const auto all = device->getInputChannelNames();
                const auto active = device->getActiveInputChannels();
                for (int i = 0; i < all.size(); ++i) if (active[i]) names.add(all[i]);
            }
            return names;
        };
        canvas.onSeek = [this](std::int64_t tick) {
            if (engine.syncSource.load() == alien::SyncSource::mtc) return;
            if (engine.playing.load() && engine.patternMode.load() == 2) devicesView.samples().transportSeek();
            engine.timelineSeek.store(tick);
        };
        canvas.onPlayToggle = [this] { togglePlay(); };
        canvas.onOpenSource = [this](int row, int source) { openTimelineSource(row, source); };
        canvas.onOpenPlacement = [this](std::uint32_t region) { openPlacementClip(region); };
        canvas.onRackSampleCreated = [this] { rackView.refresh(); };
        // A double-click on an empty lane made a new clip (and a Session scene for it when every cell of the track was taken).
        canvas.onClipCreated = [this](int, int, bool sceneAdded) {
            if (sceneAdded) sessionView.rebuildGrid();
            sessionView.refreshFromDocument();
            loadSelectedClip();
        };
    }

    // Double-click on a clip: edit what it plays (the piano roll or Session for a clip, the Channel Rack for a pattern).
    void openTimelineSource(int row, int source) {
        if (!alien::timeline::isPatternRow(row) && controller.document().isValidCell(row, source))
            if (const auto id = controller.document().clip(row, source).rackClip; id != 0) {
                controller.selectRackPattern(controller.rackPatternForClip(id)); rackView.refresh();
                showView(alien::rackTabIndex); return;
            }
        if (alien::timeline::isPatternRow(row)) {
            controller.selectRackPattern(source);
            rackView.refresh();
            showView(alien::rackTabIndex);
            return;
        }
        controller.selectClip(row, source);
        rollTarget = {};
        loadSelectedClip();
        sessionView.refreshFromDocument();
        if (controller.document().selectedClip().isAudioClip()) showView(2);
        else { showView(1); pianoRoll.grabKeyboardFocus(); }
    }

    // Double-click on a placement clip: edit its notes in the piano roll. Every region that plays it follows.
    void openPlacementClip(std::uint32_t id) {
        const auto* region = controller.timeline().find(id);
        if (!region || !region->ownsClip()) return;
        const auto clip = region->clip;
        pianoRoll.setSongChordAvailable(false);
        controller.selectClip(region->row, controller.document().selectedScene);
        rollTarget = {false, 0, clip, id};
        loadSelectedClip();
        sessionView.refreshFromDocument();
        showView(1);
        pianoRoll.grabKeyboardFocus();
    }

    void wireController() {
        pianoRoll.songChordAtCursor = [this](std::int64_t cursor, std::int64_t loop) -> std::optional<alien::timeline::SongChord> {
            if (const auto* chord = controller.timeline().chordForPlacementCursor(
                    rollTarget.region, rollTarget.placement, cursor, loop)) return *chord;
            return std::nullopt;
        };
        controller.onProjectStatus = [this](const juce::String& text, const juce::String& tip) {
            statusBar.setProjectStatus(text, tip);
            updateStatusState();
        };
        controller.onImportStatus = [this](const juce::String& text, const juce::String& tip) {
            sessionView.setImportStatus(text, tip);
            drumPanel.setStatus(text);
            devicesView.samples().setStatus(text);
            timelineView.setStatus(text);
        };
        controller.onBusyChanged = [this](bool busy) {
            topBar.setBusy(busy);
            sessionView.setBusy(busy || projectBusy);
            drumPanel.setBusy(busy || projectBusy);
            updateStatusState();
        };
        controller.beforeDocumentReplaced = [this] {
            ++impulseRequest;
            releaseNotes();
            rollTarget = {};
            sessionView.cancelControllerLearn();
            devicesView.controlSurface().resetMcuSession();
        };
        controller.onDocumentReplaced = [this] {
            // Plugins stay off only for the project that was chosen that way.
            pluginHost.externalPluginsOff = pluginsOffFile != juce::File{} && controller.currentFile() == pluginsOffFile;
            pluginsOffFile = juce::File{};
            restorePlugins(true);
            refreshAll();
            tabs.setCurrentTabIndex(controller.document().selectedClip().isAudioClip() ? 2 : 1);
        };
        controller.onDocumentRestored = [this] { restorePlugins(); refreshAll(); };
        controller.installedPluginVersion = [this](std::uint64_t instance, const juce::String& description) {
            return pluginHost.installedVersion(instance, description, knownPlugins);
        };
        controller.onPluginVersionChanges = [this] { refreshLibrary(); };
        controller.onRackPluginsChanged = [this] { restorePlugins(false, true); };
        controller.onHistoryChanged = [this] { updateUndoState(); };
        controller.onRecordingFinished = [this](const alien::ProjectController::RecordingOutcome& outcome) {
            finishedRecording(outcome);
        };
        controller.onSongTakeFinished = [this](const alien::ProjectController::SongTakeOutcome& outcome) {
            finishedSongTake(outcome);
        };
        controller.onClipContentChanged = [this](int track, int scene) {
            sessionView.refreshSelectedClip();
            if (multiClip.active()) loadSelectedClip();   // a clip being edited changed underneath: merge it again
            else refreshGhostNotes();
            const auto& d = controller.document();
            if (track == d.selectedTrack && scene == d.selectedScene) tabs.setCurrentTabIndex(2);
        };
    }

    void wireEditors() {
        pianoRoll.onProjectScaleRequested = [this](int root, alien::ScaleType type, std::uint32_t scope) {
            // The piano roll asks for the project it is showing; a project replaced since then is not changed.
            return alien::command::setProjectScale(controller, root, type, scope);
        };
        controller.onMusicalScaleChanged = [this] {
            const auto& d = controller.document();
            pianoRoll.setProjectScaleContext(d.musicalScale, d.identityScope);
            engine.liveScaleMask.store(alien::music::scaleClasses(d.musicalScale));   // INTEL-01 Play in key
            alien::stock::projectScaleClasses.store(d.musicalScale.defined ? alien::music::scaleClasses(d.musicalScale) : std::uint16_t{0});   // INTEL-01 Pitch Correct
            devicesView.samples().setProjectScale(d.musicalScale);
            rackView.graphEditor().repaint();
            updateEditorTitle();
        };
        pianoRoll.onChange = [this] {
            if (rollTarget.rack) {
                if (loadingClip) return;
                const auto& rack = controller.channelRack();
                const auto result = alien::command::CommandEngine(controller).execute(
                    alien::command::SetRackChannelNotes{rack.selectedPattern, rollTarget.channel, std::make_shared<const alien::PianoRollPattern>(pianoRoll.getPattern())},
                    "rack-roll-" + juce::String(rollGesture));
                if (!result.ok) { rollEditRefused = true; statusBar.setProjectStatus(result.error, {}); }
                rackView.refresh();
                return;
            }
            // Loading a clip into the roll reports the notes it already has: not an edit.
            if (loadingClip) return;
            const auto notes = std::make_shared<const alien::PianoRollPattern>(pianoRoll.getPattern());
            if (rollTarget.placement != 0) { runRollNotes({alien::command::SetPlacementClipNotes{rollTarget.placement, notes}}); return; }
            if (multiClip.active()) { writeMultiClipEdit(); return; }
            const auto& d = controller.document();
            runRollNotes({alien::command::SetClipNotes{d.selectedTrack, d.selectedScene, notes}});
            sessionView.refreshSelectedClip();
        };
        pianoRoll.onEditCommitted = [this] {
            if (suppressPianoRollCommit) return;
            multiClip.commit();   // controller lanes follow the next gesture from here
            if (rollTarget.rack) {
                // The stored note sequence is authoritative; do not reload a lossy step conversion.
                ++rollGesture;
                // Except after a refusal: the roll is showing notes the project did not take.
                if (rollEditRefused) { rollEditRefused = false; loadSelectedClip(); }
                return;
            }
            // Each change ran as a note command under this gesture's key, so the gesture is already one Undo step.
            ++rollGesture;
            if (rollEditRefused) { rollEditRefused = false; loadSelectedClip(); }
            if (rollTarget.placement != 0) timelineView.refresh();
        };
        pianoRoll.onEditArticulations = [this] { editArticulations(); };
        pianoRoll.onTrackGroove = [this](const alien::ClipGroove& groove) {   // MIDI-05: a groove for the whole track
            if (projectBusy || controller.isBusy() || controller.isRecording() || activeCapture || rollTarget.rack) return;
            const int track = controller.document().selectedTrack;
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetTrackGroove{track, groove});
            const auto note = !result.ok ? result.error
                : !result.changed ? juce::String("The track already plays that groove.")
                : groove.on() ? "Every MIDI clip on track " + juce::String(track + 1) + " now plays the groove (from its next start); its notes are as written."
                              : "Track " + juce::String(track + 1) + " no longer has a groove.";
            statusBar.setProjectStatus(note, note);
        };
        pianoRoll.selectionControllers = [this](const alien::PianoRollSelection& s) -> std::optional<std::vector<alien::MidiControllerPoint>> {
            if (!multiClip.active()) return std::nullopt;
            return multiClip.selectionControllers(s);
        };
        pianoRoll.onGhostSourceChanged = [this](alien::GhostNoteSource) {
            if (pianoRoll.isMultiClipEditing() || multiClip.active()) loadSelectedClip();   // a different set of clips to edit
            else refreshGhostNotes();
        };
        pianoRoll.onMultiClipChanged = [this](bool) { loadSelectedClip(); };
        pianoRoll.noteTint = [this](std::uint32_t id) -> std::optional<juce::Colour> {
            if (!multiClip.active()) return std::nullopt;
            const int owner = multiClip.ownerOf(id);
            if (owner <= 0) return std::nullopt;
            const auto& source = multiClip.sources()[static_cast<std::size_t>(owner)];
            const auto& tracks = controller.document().tracks;
            // Other tracks' clips in their track's colour; this track's other scenes in a colour per scene.
            const int colour = source.track != controller.document().selectedTrack && source.track < static_cast<int>(tracks.size())
                ? tracks[static_cast<std::size_t>(source.track)].colour : source.scene + 1;
            return alien::ui::trackColour(colour).withSaturation(0.55f).brighter(0.15f);
        };
        pianoRoll.onStepRecordingChanged = [this](bool on) { devicesView.midi().stepNotes().setArmed(on); };
        pianoRoll.onAudition = [this](int note, float velocity) { auditionPianoRoll(note, velocity); };
        stepsView.noteGrid().onAudition = [this](int note, float velocity) { engine.notes.push(note, velocity); };
        // Edit > Import MIDI clip: the notes go in at the cursor through the editor, so the import is one edit of
        // whichever clip, placement or rack channel is open, and one project undo step (onChange, onEditCommitted).
        pianoRoll.onImportMidiFile = [this](const juce::File& file) {
            const auto clip = alien::midi_import::read(file);
            if (!clip.ok()) { pianoRoll.showStatus("No changes: " + clip.error); return; }
            const auto notes = alien::midi_import::pianoRollNotes(clip);
            // A Session clip grows to hold the import. A rack channel's notes are as long as its rack pattern, and a
            // Song placement's length is laid out on the timeline, so those keep their length and cut the clip.
            const bool growable = !rollTarget.rack && rollTarget.placement == 0 && !multiClip.active();
            const auto growth = alien::midi_import::loopGrowth(clip);
            int controllerCount = 0;
            const auto result = pianoRoll.importNotes(notes, growable ? &growth : nullptr, clip.controllers, &controllerCount);
            pianoRoll.showStatus(alien::midi_import::describe(clip, result, file.getFileNameWithoutExtension(), controllerCount));
        };
        pianoRoll.queryExportName = [this]() -> juce::String {
            const auto& d = controller.document();
            if (rollTarget.rack) {
                const auto& rack = controller.channelRack();
                const auto& ch = rack.info[static_cast<std::size_t>(rollTarget.channel)].name;
                const auto& pat = rack.patternNames[static_cast<std::size_t>(rack.selectedPattern)];
                return juce::String::fromUTF8(ch.c_str(), static_cast<int>(ch.size())) + " - "
                     + juce::String::fromUTF8(pat.c_str(), static_cast<int>(pat.size()));
            }
            const auto trackName = d.selectedTrack >= 0 && d.selectedTrack < d.trackCount()
                ? d.tracks[static_cast<std::size_t>(d.selectedTrack)].name : juce::String("Track");
            if (rollTarget.placement != 0) {
                const auto placement = d.placementName(rollTarget.placement);
                return trackName + " - " + (placement.isNotEmpty() ? placement : juce::String("Song clip"));
            }
            const auto sceneName = d.selectedScene >= 0 && d.selectedScene < d.sceneCount()
                ? d.scenes[static_cast<std::size_t>(d.selectedScene)].name : juce::String("Scene");
            return trackName + " - " + sceneName;
        };
        pianoRoll.onExportMidiFile = [this](const juce::File& file) {
            const auto target = alien::midi_export::ensureMidiExtension(file);
            const auto& d = controller.document();
            const auto meter = d.timeline.meterMap().meterAtBar(0);
            alien::midi_export::ClipExportOptions opts;
            opts.trackName = pianoRoll.queryExportName ? pianoRoll.queryExportName() : juce::String("Clip");
            opts.bpm = static_cast<double>(d.bpm);
            opts.numerator = meter.numerator;
            opts.denominator = meter.denominator;
            const bool isDrumTrack = !rollTarget.rack && d.selectedTrack >= 0 && d.selectedTrack < d.trackCount()
                && d.tracks[static_cast<std::size_t>(d.selectedTrack)].settings.instrument == 1;
            opts.channel = isDrumTrack ? alien::midi_export::gmDrumChannel : 1;
            const auto result = alien::midi_export::exportClipToFile(target, pianoRoll.getPattern(), opts);
            const auto msg = alien::midi_export::describeExport(result, target);
            pianoRoll.showStatus(msg);
            statusBar.setProjectStatus(msg, result.ok ? target.getFullPathName() : result.error);
        };
        // Edit > Import/Export MusicXML clip (C1): note data only, same insert path as MIDI import.
        pianoRoll.onImportMusicXmlFile = [this](const juce::File& file) {
            const auto clip = alien::musicxml::read(file);
            if (!clip.ok()) { pianoRoll.showStatus("No changes: " + clip.error); return; }
            const auto notes = alien::musicxml::pianoRollNotes(clip);
            const bool growable = !rollTarget.rack && rollTarget.placement == 0 && !multiClip.active();
            const auto growth = alien::musicxml::loopGrowth(clip);
            const auto result = pianoRoll.importNotes(notes, growable ? &growth : nullptr);
            pianoRoll.showStatus(alien::musicxml::describe(clip, result, file.getFileNameWithoutExtension()));
        };
        pianoRoll.onExportMusicXmlFile = [this](const juce::File& file) {
            const auto target = alien::musicxml::ensureMusicXmlExtension(file);
            const auto& d = controller.document();
            const auto meter = d.timeline.meterMap().meterAtBar(0);
            alien::musicxml::ClipOptions opts;
            opts.partName = pianoRoll.queryExportName ? pianoRoll.queryExportName() : juce::String("Clip");
            opts.bpm = static_cast<double>(d.bpm);
            opts.numerator = meter.numerator;
            opts.denominator = meter.denominator;
            const auto result = alien::musicxml::exportClipToFile(target, pianoRoll.getPattern(), opts);
            const auto msg = alien::musicxml::describeExport(result, target);
            pianoRoll.showStatus(msg);
            statusBar.setProjectStatus(msg, result.ok ? target.getFullPathName() : result.error);
        };
        // Edit > Capture MIDI: the last phrase played live goes in at the cursor the same way, as one undo step.
        pianoRoll.onCaptureMidi = [this] {
            captureHistory.drain(engine.capturedNotes);
            const auto phrase = captureHistory.capture(engine.captureClockNow.load(std::memory_order_relaxed));
            const bool growable = !rollTarget.rack && rollTarget.placement == 0 && !multiClip.active();
            const auto growth = alien::capture::loopGrowth(phrase);
            const auto result = phrase.empty() ? alien::NoteInsertResult{} : pianoRoll.importNotes(phrase.notes, growable ? &growth : nullptr);
            pianoRoll.showStatus(juce::String(alien::capture::describe(phrase, result)));
        };
        sessionView.onSelectionChanged = [this] { rollTarget = {}; loadSelectedClip(); };
        // Launching a clip plays it. With Song mode on, Play plays the Song instead, so say so rather than stay silent.
        sessionView.onLaunched = [this](bool) {
            if (songPlayback && !engine.playing.load())
                statusBar.setProjectStatus("Song mode is on, so Play plays the Song, not Session clips.",
                                           "Turn Song mode off in the top bar to hear Session clips as you launch them.");
        };
        sessionView.onEditRackClip = [this](std::uint64_t clip) {
            const int pattern = controller.rackPatternForClip(clip);
            if (pattern < 0) return;
            controller.selectRackPattern(pattern);
            rackView.refresh();
            showView(alien::rackTabIndex);
        };
        sessionView.onEditClip = [this](int track, int scene) {
            if (const auto id = controller.document().clip(track, scene).rackClip; id != 0) {
                controller.selectRackPattern(controller.rackPatternForClip(id)); rackView.refresh();
                showView(alien::rackTabIndex); return;
            }
            rollTarget = {};
            controller.selectClip(track, scene);
            loadSelectedClip();
            if (controller.document().selectedClip().isAudioClip()) tabs.setCurrentTabIndex(2);
            else {
                tabs.setCurrentTabIndex(1);
                pianoRoll.grabKeyboardFocus();
            }
        };
        sessionView.onClearClip = [this] {
            rollTarget = {};
            loadSelectedClip(false); // refresh only this cell, without publishing an editor edit
            refreshExtraViews();
        };
        sessionView.onCellContentChanged = [this] {
            if (!rollTarget.rack && rollTarget.placement == 0) loadSelectedClip();
            sessionView.refreshFromDocument();
            refreshExtraViews();
        };
        sessionView.onRelinkAudio = [this] { chooseRelinkFolder(); };
        sessionView.onTitleChanged = [this] { updateEditorTitle(); };
        sessionView.onStructureChanged = [this] {
            mixerPanel.rebuild();
            restorePlugins();
            refreshExtraViews();
            loadSelectedClip();
        };
        mixerPanel.onMasterCommandExecuted = [this] { updateEditorTitle(); };
        mixerPanel.onTalkbackLearnRequest = [this] {
            stopHoverMap();
            sessionView.cancelControllerLearn();
            cancelPluginMidiLearn();
            mixerPanel.beginTalkbackLearn(&engine.controllerMappings);
        };
        mixerPanel.onStripCommandExecuted = [this] { updateEditorTitle(); };
        mixerPanel.beforeBusDeleted = [this] { snapshotPlugins(SnapshotReason::whenEdited); };
        mixerPanel.beforeReturnDeleted = [this] { snapshotPlugins(SnapshotReason::whenEdited); };
        mixerPanel.onTrackOutputCommandExecuted = [this] {
            restorePlugins();
            timelineView.refresh();
        };
        mixerPanel.onReturnCommandExecuted = [this] {
            restorePlugins();
            timelineView.refresh();   // the automation editor offers only the sends that exist
        };
        // A deleted bus takes its FX with it, so the plugin racks follow.
        mixerPanel.onBusCommandExecuted = [this] {
            restorePlugins();
            timelineView.refresh();
        };

        mixerPanel.onTrackMixCommandExecuted = [this](int) { sessionView.repaint(); };
        mixerPanel.onHoverMapToggled = [this](bool on) { setHoverMap(on); };   // REQ-23
        mixerPanel.onTrackControlHover = [this](alien::controller_map::Kind kind, int track, bool inside) {
            if (inside) hoverMap.hover({kind, track}); else hoverMap.leave({kind, track});
            armHoverMap();
        };
        mixerPanel.deviceSampleRate = [this] { return engine.deviceRate(); };   // PARITY-26
        mixerPanel.trackPluginCosts = [this](int t) { return engine.plugins->pluginCosts(t); };   // REQ-22
        mixerPanel.trackLatencyMs = [this](int t) { return alien::track_load::latencyMs(engine.plugins->reportedLatency(t), engine.deviceRate()); };   // REQ-17
        // Session mixer commands own their history; the host only refreshes the Mixer.
        sessionView.onTrackMixCommandExecuted = [this](int) {
            mixerPanel.refreshSettings();
            sessionView.repaint();
        };
        devicesView.samples().onDragStarted = [this](bool song) {
            if (isDragAndDropActive()) showView(song ? 5 : 2);
        };
        // A dragged MIDI clip opens where it can land: a drum groove the Channel Rack, anything else the piano roll.
        devicesView.samples().onMidiDragStarted = [this](const juce::File& file) {
            if (!isDragAndDropActive()) return;
            const auto clip = alien::midi_import::read(file);
            showView(clip.ok() && clip.drums() ? 8 : 1);
        };
        devicesView.samples().onPreview = [this](const alien::SessionAudioClip& clip, bool matchTempo) {
            engine.factoryPresetPreview.stop();
            if (!engine.samplePreview.request(clip.left.data(), clip.channels == 2 ? clip.right.data() : nullptr, static_cast<int>(clip.frames), clip.sampleRate, matchTempo && engine.playing.load()))
                devicesView.samples().setStatus("Preview is busy. Try again.");
        };
        devicesView.samples().onStop = [this] { engine.samplePreview.stop(); };
        devicesView.samples().tempoForPreview = [this] { return samplePreviewTempoTarget(); };
        devicesView.samples().previewSounding = [this] { return engine.samplePreview.sounding(); };
        devicesView.samples().onImport = [this](const juce::File& file, bool song) {
            const auto& d = controller.document();
            if (projectBusy || controller.isBusy() || controller.isRecording() || activeCapture || (!song && d.cellClip(d.selectedTrack, d.selectedScene)) || controller.isTrackFrozen(d.selectedTrack)) return;
            if (song) alien::command::importSampleToSong(controller, file, d.selectedTrack, timelineView.timelineCanvas().cursorTick());
            else alien::command::importSampleToCell(controller, file, d.selectedTrack, d.selectedScene);
        };
        devicesView.presets().onAudition = [this](int preset) { if (workspace.isDeviceView()) { devicesView.samples().stop(); engine.factoryPresetPreview.request(preset); } };
        devicesView.presets().setUserPatchFile(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Alien Studio").getChildFile("SynthPresets.json"));
        devicesView.presets().setFavouritesFile(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Alien Studio").getChildFile("SynthPresetFavourites.json"));
        devicesView.presets().onPatchAudition = [this](alien::Patch patch, bool retrigger) {
            if (workspace.isDeviceView()) {
                devicesView.samples().stop();
                engine.factoryPresetPreview.requestPatch(patch, retrigger);
            }
        };
        devicesView.presets().onStop = [this] { engine.factoryPresetPreview.stop(); };
        // INST-06 / INST-05: the live synth's drum or string settings, each one Undo step.
        const auto liveSound = [this](const alien::command::Command& edit) {
            if (projectBusy || controller.isBusy() || controller.isRecording() || activeCapture) return;
            if (!alien::command::CommandEngine(controller).execute(edit).changed) return;
            const auto& d = controller.document();
            devicesView.presets().setSoundSettings(d.liveDrum, d.liveStrings);
        };
        devicesView.presets().onDrumSettings = [liveSound](const alien::DrumSettings& s) {
            liveSound(alien::command::SetLiveDrum{s.tune, s.decay, s.punch, s.noise, s.tone});
        };
        devicesView.presets().onStringSettings = [liveSound](const alien::StringSettings& s) {
            liveSound(alien::command::SetLiveStrings{s.position, s.brightness, s.ring, s.stiffness, s.pressure, s.speed});
        };
        devicesView.onPresetChanged = [this](int preset) {
            const auto& live = controller.document();
            if (projectBusy || controller.isBusy() || controller.isRecording() || activeCapture
                || (preset == live.livePreset && !live.liveUsesCustom)) return;
            releaseNotes();
            if (!alien::command::CommandEngine(controller).execute(alien::command::SetLivePreset{preset}).changed) return;
            devicesView.setPreset(preset);
            stepsView.repaint();
            updateEditorTitle();
        };
        devicesView.onUserPatchChanged = [this](alien::user_synth::Preset preset) {
            const auto& live = controller.document();
            if (projectBusy || controller.isBusy() || controller.isRecording() || activeCapture
                || (live.liveUsesCustom && live.livePreset == preset.base
                    && alien::user_synth::sameEditable(live.liveCustomPatch, preset.patch))) return;
            releaseNotes();
            if (!alien::command::CommandEngine(controller)
                     .execute(alien::command::SetLiveUserPatch{preset.base, preset.patch})
                     .changed)
                return;
            devicesView.setUserPatch(preset);
            stepsView.repaint();
            updateEditorTitle();
        };
        devicesView.onRackUserPatch = [this](alien::user_synth::Preset preset) {
            if (projectBusy || controller.isBusy() || controller.isRecording() || activeCapture) return;
            const int channel = rackView.rackGrid().selectedChannel();
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetRackChannelSynth{channel, preset.base, preset.patch});
            if (!result.ok) { statusBar.setProjectStatus(result.error, result.error); return; }
            if (!result.changed) return;
            rackView.refresh();
            const auto note = "Channel " + juce::String(channel + 1) + " plays the patch " + preset.name + ".";
            statusBar.setProjectStatus(note, note);
        };
        devicesView.onTrackUserPatch = [this](alien::user_synth::Preset preset) {   // PARITY-15
            if (projectBusy || controller.isBusy() || controller.isRecording() || activeCapture) return;
            const auto& d = controller.document();
            const int track = d.selectedTrack;
            const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetTrackUserPatch{track, preset.base, preset.patch});
            if (!result.ok) { statusBar.setProjectStatus(result.error, result.error); return; }
            if (!result.changed) return;
            mixerPanel.rebuild();
            const auto note = "Track " + juce::String(track + 1) + " plays the patch " + preset.name + ".";
            statusBar.setProjectStatus(note, note);
        };
        keyboardDock.onOctaveShift = [this](int delta) { typingInput.typing.shift(delta); updateOctave(); };
    }

    // P0 WS-2: switch the live transport to a sync source (a click on the dropdown, an opened project, an undo).
    void applySyncSource(alien::SyncSource selected) {
        using alien::SyncSource;
        const auto previous = engine.syncSource.load();
        topBar.setSyncSource(static_cast<int>(selected));
        engine.externalSync.advanceGeneration();
        engine.syncSource.store(selected, std::memory_order_release);
        midiClockSync.reset();
        mtcSync.reset();
        engine.timecodePosition.store(-1);
        mtcSelectedAt = juce::Time::getMillisecondCounterHiRes();
        engine.linkSession->enable(selected == SyncSource::abletonLink);
        engine.linkSession->enableStartStopSync(selected == SyncSource::abletonLink);
        if (previous == SyncSource::mtc || selected == SyncSource::mtc)
            engine.playing.store(false);
        if (selected == SyncSource::mtc) {
            engine.bpm.store(controller.document().bpm);
            setSongMode(true);
            statusBar.setProjectStatus("MTC / SMPTE sync enabled. Waiting for MIDI Time Code.", {});
        } else if (selected == SyncSource::abletonLink)
            statusBar.setProjectStatus("Ableton Link sync enabled. Waiting for a Link peer.", {});
        else if (selected == SyncSource::midiClock)
            statusBar.setProjectStatus("MIDI Clock sync enabled. Waiting for MIDI clock input.", {});
        else if (selected == SyncSource::osc) {
            refreshOscSettingsPanelStatus();
            if (!oscSettings.clockFollowEnabled)
                statusBar.setProjectStatus("OSC sync selected, but clock follow is off in OSC settings.", {});
            else if (!oscRemote.isListening())
                statusBar.setProjectStatus("OSC sync enabled. Turn on listen in OSC settings; waiting for clock messages.", {});
            else
                statusBar.setProjectStatus("OSC sync enabled. Waiting for /tempo, /beat, or /transport play|stop.", {});
        } else statusBar.setProjectStatus("External sync is off.", {});
    }

    // Views -----------------------------------------------------------------
    void refreshAll() {
        const auto& d = controller.document();
        topBar.setTempo(d.bpm);
        topBar.setRecordSettings(d.recording);
        if (engine.syncSource.load() != d.sync.source) applySyncSource(d.sync.source);   // P0 WS-2: a project reopens on its sync source
        if (d.liveUsesCustom)
            devicesView.setUserPatch(alien::user_synth::Preset{"Custom", d.livePreset, d.liveCustomPatch});
        else
            devicesView.setPreset(d.livePreset);
        devicesView.presets().setSoundSettings(d.liveDrum, d.liveStrings);
        showMasteringSettings();
        mixerPanel.rebuild();
        stepsView.refresh();
        rackView.refresh();
        sessionView.rebuildGrid();
        sessionView.refreshFromDocument();
        loadSelectedClip();
        updateEditorTitle();
        refreshExtraViews();
    }

    int articulationTrack() const {   // REQ-10
        if (rollTarget.rack) return -1;
        return rollTarget.placement != 0 ? controller.placementTrack(rollTarget.placement) : controller.document().selectedTrack;
    }
    void refreshArticulations() {
        const int t = articulationTrack();
        const bool ok = t >= 0 && t < controller.document().trackCount();
        pianoRoll.setArticulations(ok ? controller.document().tracks[static_cast<std::size_t>(t)].articulations : std::vector<alien::Articulation>{}, ok);
    }
    void editArticulations() {
        const int track = articulationTrack();
        if (track < 0 || track >= controller.document().trackCount()) return;
        auto window = std::make_shared<juce::AlertWindow>("Articulations",
            "One per entry as name=key, separated by commas; the key is the instrument's key switch, 0 to 127 (middle C is 60).",
            juce::MessageBoxIconType::NoIcon);
        window->addTextEditor("list", alien::articulations::text(controller.document().tracks[static_cast<std::size_t>(track)].articulations));
        window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MainComponent> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, track](int result) {
            if (safe == nullptr || result != 1) return;
            std::vector<alien::Articulation> list;
            if (!alien::articulations::parse(window->getTextEditorContents("list"), list)) {
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Articulations",
                                                       "That list was not saved: each entry needs a name, =, and a key from 0 to 127.");
                return;
            }
            alien::command::CommandEngine(safe->controller).execute(alien::command::SetTrackArticulations{track, list});
            safe->refreshArticulations();
        }));
    }

    void loadSelectedClip(bool allowMultiClip = true) {
        pianoRoll.setProjectScaleContext(controller.document().musicalScale, controller.document().identityScope);
        topBar.setTuning(controller.document().tuning);   // MIDI-09
        engine.liveScaleMask.store(alien::music::scaleClasses(controller.document().musicalScale));   // INTEL-01 Play in key
        alien::stock::projectScaleClasses.store(controller.document().musicalScale.defined ? alien::music::scaleClasses(controller.document().musicalScale) : std::uint16_t{0});
        devicesView.samples().setProjectScale(controller.document().musicalScale);
        if (rollTarget.rack && !controller.channelRack().validChannel(rollTarget.channel)) rollTarget = {};
        if (rollTarget.placement != 0 && controller.placementTrack(rollTarget.placement) < 0) rollTarget = {};   // no region plays it any more
        pianoRoll.setSongChordAvailable(rollTarget.region != 0);
        if (rollTarget.rack || rollTarget.placement != 0) multiClip.end();   // only Session clips are edited together
        loadingClip = true;
        if (rollTarget.placement != 0) {
            pianoRoll.setPattern(controller.document().contentOf(alien::library::ClipId{rollTarget.placement}).notes());
        } else if (rollTarget.rack) {
            const auto& rack = controller.channelRack();
            pianoRoll.setPattern(alien::rack::channelNotes(rack.pattern(rack.selectedPattern), rollTarget.channel));
        } else if (!loadMultiClip(allowMultiClip)) pianoRoll.setPattern(controller.document().selectedClip().notes());
        pianoRoll.setControllerLanesAvailable(!rollTarget.rack && !multiClip.active());
        refreshArticulations();
        pianoRoll.setEnabled(rollTarget.rack || ((rollTarget.placement != 0 || controller.document().selectedClip().rackClip == 0) && !controller.isTrackFrozen(rollTarget.placement != 0 ? controller.placementTrack(rollTarget.placement)
                                                                                                 : controller.document().selectedTrack)));
        refreshGhostNotes();
        loadingClip = false;
        sessionView.refreshSelectedClip();
        updateEditorTitle();
    }

    // Piano-roll key previews (PROD-06) play on what the piano roll edits: its Channel Rack channel, or the Session
    // track of its clip (a Song clip's track), on that track's own instrument. A note-off goes where its note-on went,
    // so a preview still held when the editor changes target cannot be left sounding.
    void auditionPianoRoll(int note, float velocity) {
        const auto& d = controller.document();
        alien::PianoRollAuditionRouter::Target current;
        if (rollTarget.rack) current = {true, rollTarget.channel};
        else if (const int track = rollTarget.placement != 0 ? controller.placementTrack(rollTarget.placement) : d.selectedTrack;
                 track >= 0 && track < d.trackCount()) current = {false, track};
        auditions.play(note, velocity, current, [this](alien::PianoRollAuditionRouter::Target target, int pitch, float level) {
            if (target.rack) controller.previewRackChannel(target.index, level, pitch - alien::rack::channelRootPitch, true);
            else engine.trackAuditions.push(ToneEngine::trackAuditionEvent(target.index, pitch), level);
        });
    }
    // Other clips' notes, shown dimmed behind a Session clip (none for a Channel Rack channel or a Song clip).
    // Clips being edited with it are not ghosts.
    void refreshGhostNotes() {
        const auto& d = controller.document();
        auto ghosts = rollTarget.rack || rollTarget.placement != 0 ? std::vector<alien::PianoRollGhostClip> {}
            : alien::ghostClipsFor(d, d.selectedTrack, d.selectedScene, pianoRoll.getGhostSource());
        if (multiClip.active())
            std::erase_if(ghosts, [&](const alien::PianoRollGhostClip& g) {
                for (const auto& s : multiClip.sources()) if (s.track == g.track && s.scene == g.scene) return true;
                return false;
            });
        pianoRoll.setGhostClips(std::move(ghosts));
        pianoRoll.setEditingClipCount(multiClip.active() ? static_cast<int>(multiClip.sources().size()) : 1);
    }
    // Multi-clip editing (PROD-05): with Edit > Ghost notes > Edit them with this clip on, the piano roll edits the
    // selected Session clip together with the shown clips of its loop length. Returns whether it merged any.
    bool loadMultiClip(bool allowed) {
        multiClip.end();
        if (!allowed || !pianoRoll.isMultiClipEditing() || pianoRoll.getGhostSource() == alien::GhostNoteSource::off) return false;
        const auto& d = controller.document();
        const auto editable = [this](int track, int scene) {
            return !controller.isTrackFrozen(track) && !(controller.isRecording() && controller.recordingTrack() == track
                                                         && controller.recordingScene() == scene);
        };
        if (!multiClip.begin(alien::multiClipSourcesFor(d, d.selectedTrack, d.selectedScene, pianoRoll.getGhostSource(), editable))) return false;
        pianoRoll.setPattern(multiClip.combined());
        return true;
    }
    // Writes one edit of the merged notes back into each clip, as one batch of note commands under the gesture's key,
    // so the whole edit, across every clip, is one Undo step. A clip whose notes did not change is left as it is.
    void writeMultiClipEdit() {
        std::vector<std::shared_ptr<const alien::PianoRollPattern>> parts;
        if (!multiClip.split(pianoRoll.getPattern(), parts, pianoRoll.editDetails())) { loadSelectedClip(); return; }   // could not split: show what is there
        const auto& sources = multiClip.sources();
        std::vector<alien::command::Command> changes;
        for (std::size_t i = 0; i < sources.size() && i < parts.size(); ++i)
            changes.push_back(alien::command::SetClipNotes{sources[i].track, sources[i].scene, parts[i]});
        runRollNotes(std::move(changes));
        sessionView.refreshClips();
        sessionView.refreshSelectedClip();
    }
    // A piano-roll change to a Session or Song clip runs as note commands under the gesture's key, so the gesture is
    // one Undo step named "Edit notes". A refusal is said, and the roll is put back when the gesture ends.
    bool runRollNotes(std::vector<alien::command::Command> changes) {
        const auto result = alien::command::CommandEngine(controller).batch(changes, "Edit notes", "roll-notes-" + juce::String(rollGesture));
        if (!result.ok) { rollEditRefused = true; statusBar.setProjectStatus(result.error, {}); }
        return result.ok;
    }

    // Recording --------------------------------------------------------------
    void toggleRecording() {
        if (controller.isRecording()) { controller.stopRecording(); return; }
        if (projectBusy || controller.isBusy()) return;
        if (rollTarget.rack || rollTarget.placement != 0) { rollTarget = {}; loadSelectedClip(); }   // takes go into Session clips
        // In the Song view (or with Song mode on) Record records audio from the armed tracks onto the timeline.
        if (!workspace.isDeviceView() && engine.patternMode.load() == alien::songMode) { startSongTake(); return; }
        // MIDI recording plays Session clips, so it needs the clip mode that Song mode would replace.
        if (songPlayback) {
            setSongMode(false);
            statusBar.setProjectStatus("Song mode is off while recording MIDI into a clip.", "Turn Song mode on again after the take.");
        }
        // Recording plays Session clips, so make sure the view that does so is showing.
        if (workspace.isDeviceView() || (tabs.getCurrentTabIndex() != 1 && tabs.getCurrentTabIndex() != 2)) {
            showView(1);
            engine.patternMode.store(1); // the tab change reaches the engine only a moment later
            releaseNotes();
        }
        const auto start = controller.startRecording();
        if (!start.started) statusBar.setProjectStatus(start.reason, start.reason);
    }

    // Takes go next to the saved project (in "<project> takes"), or in Documents for an unsaved one.
    juce::File songTakeFolder() const {
        const auto project = controller.currentFile();
        if (project.existsAsFile())   // REQ-24: the project's own folder layout, "<project> takes" unless changed
            return alien::file_naming::folderBelow(project.getParentDirectory(), controller.document().fileNaming.takesFolder,
                                                   "{project} takes", controller.namingValues());
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Alien Studio takes");
    }
    // REQ-08: pick a project, tick the tracks to bring in, import them as one Undo step.
    void importProjectTracks() {
        controller.chooseProjectToImportFrom([this](std::shared_ptr<const alien::project_import::Request> loaded, const juce::String& error) {
            if (loaded == nullptr) { statusBar.setProjectStatus("Could not read that project: " + error, error); return; }
            struct Ticks : juce::Component {
                juce::OwnedArray<juce::ToggleButton> boxes;
                juce::Viewport view;
                juce::Component list;
            };
            auto ticks = std::make_shared<Ticks>();
            const auto& tracks = loaded->source->tracks;
            constexpr int row = 24, width = 320;
            for (std::size_t t = 0; t < tracks.size(); ++t) {
                auto* box = ticks->boxes.add(new juce::ToggleButton(tracks[t].name));
                box->setBounds(0, static_cast<int>(t) * row, width - 20, row);
                ticks->list.addAndMakeVisible(box);
            }
            ticks->list.setSize(width - 20, static_cast<int>(tracks.size()) * row);
            ticks->view.setViewedComponent(&ticks->list, false);
            ticks->view.setBounds(0, 0, width, std::min(12, static_cast<int>(tracks.size())) * row);
            ticks->addAndMakeVisible(ticks->view);
            ticks->setSize(width, ticks->view.getHeight());
            auto* window = new juce::AlertWindow("Import tracks", "Tick the tracks to add to this project.", juce::MessageBoxIconType::NoIcon, this);
            window->addCustomComponent(ticks.get());
            window->addButton("Import", 1, juce::KeyPress(juce::KeyPress::returnKey));
            window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
            juce::Component::SafePointer<MainComponent> safe(this);
            window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, ticks, loaded](int result) {
                window->removeCustomComponent(0);
                if (result != 1 || safe == nullptr) return;
                auto request = std::make_shared<alien::project_import::Request>(*loaded);
                for (int t = 0; t < ticks->boxes.size(); ++t) if (ticks->boxes[t]->getToggleState()) request->tracks.push_back(t);
                juce::StringArray notes;
                auto preview = safe->controller.document();
                const auto refused = alien::project_import::apply(preview, *request, &notes);
                const auto done = refused.isEmpty()
                    ? alien::command::CommandEngine(safe->controller).execute(alien::command::ImportProjectTracks{request})
                    : alien::command::Result{};
                if (refused.isNotEmpty() || !done.ok) {
                    const auto why = refused.isNotEmpty() ? refused : done.error;
                    safe->statusBar.setProjectStatus(why, why);
                    return;
                }
                const auto message = "Imported " + juce::String(static_cast<int>(request->tracks.size()))
                    + (request->tracks.size() == 1 ? " track. " : " tracks. ") + notes.joinIntoString(" ");
                safe->statusBar.setProjectStatus(message, message);
                safe->refreshAll();
            }), true);
        });
    }

    void startSongTake() {
        if (activeCapture) { statusBar.setProjectStatus("Finish the Audio lab take first.", {}); return; }
        auto* device = audio.getCurrentAudioDevice();
        if (device == nullptr) { statusBar.setProjectStatus("No audio device is open. Choose one in Audio settings.", {}); return; }
        releaseNotes();
        const auto start = controller.startSongTake(songTakeFolder(), device->getCurrentSampleRate(),
                                                    device->getActiveInputChannels().countNumberOfSetBits());
        if (!start.started) { statusBar.setProjectStatus(start.reason, start.reason); return; }
        const auto& rec = controller.document().recording;
        if (controller.songTakeTracks().empty()) {   // REQ-01: a MIDI take
            statusBar.setProjectStatus("Recording MIDI. Press Record or Stop to finish.", {});
            return;
        }
        statusBar.setProjectStatus(juce::String("Recording ") + juce::String(static_cast<int>(controller.songTakeTracks().size()))
                                       + (controller.songTakeTracks().size() == 1 ? " track" : " tracks")
                                       + (rec.punch ? " between the loop markers" : "") + ". Press Record or Stop to finish.",
                                   "Takes are saved in " + songTakeFolder().getFullPathName());
    }
    void finishedSongTake(const alien::ProjectController::SongTakeOutcome& outcome) {
        juce::String message;
        if (outcome.refused) message = "Recording could not start. Open the Song view and try again.";
        else if (outcome.recorded == 0) message = "Nothing was recorded" + juce::String(outcome.ended == 0 || outcome.ended == alien::SongTakeCapture::stopped
                                                     ? "." : " (the playhead never reached the punch-in).");
        else if (outcome.abandoned) message = "The project changed while recording, so the takes were kept on disk only.";
        else {
            message = "Recorded " + juce::String(outcome.placed) + (outcome.placed == 1 ? " take" : " takes") + " onto the Song";
            if (outcome.passes > 1) message += ", " + juce::String(outcome.passes) + " loop passes each; the last full pass plays, the others are in Takes";
            if (outcome.ended == alien::SongTakeCapture::punchedOut) message += " (stopped at the punch-out)";
            else if (outcome.ended == alien::SongTakeCapture::loopWrapped) message += " (stopped after the most loop passes a take can hold)";
            else if (outcome.ended == alien::SongTakeCapture::jumped) message += " (stopped where the playhead jumped)";
            message += ".";
        }
        if (outcome.problems.isNotEmpty()) message += " " + outcome.problems.trim();
        juce::String detail = message;
        for (const auto& file : outcome.kept) detail += "\n" + file.getFullPathName();
        statusBar.setProjectStatus(message, detail);
        sessionView.rebuildGrid();
        sessionView.refreshFromDocument();
        refreshExtraViews();
    }

    void finishedRecording(const alien::ProjectController::RecordingOutcome& outcome) {
        const auto where = "Track " + juce::String(outcome.track + 1) + ", Scene " + juce::String(outcome.scene + 1);
        juce::String message;
        if (outcome.song) {   // REQ-01
            message = outcome.refused ? juce::String("Recording could not start. Open the Song view and try again.")
                : outcome.error.isNotEmpty() ? "The take was not kept: " + outcome.error
                : outcome.notesAdded <= 0 ? juce::String("Nothing was recorded.")
                : "Recorded " + juce::String(outcome.notesAdded) + (outcome.notesAdded == 1 ? " note" : " notes") + " onto the Song, track " + juce::String(outcome.track + 1);
            if (outcome.droppedEvents > 0) message += ". Some played notes could not be captured";
            statusBar.setProjectStatus(message, message);
            refreshExtraViews();
            return;
        }
        if (outcome.refused) message = "Recording could not start. Open the Piano Roll or Session view and try again.";
        else if (outcome.error.isNotEmpty()) message = "The take was not kept: " + outcome.error;
        else if (outcome.discarded) message = "The clip changed while recording, so the take was not kept.";
        else if (outcome.notesAdded <= 0) message = outcome.noteLimitReached ? where + " is full (" + juce::String(static_cast<int>(alien::PianoRollPattern::maxNotes)) + " notes), so nothing was added."
                                                                           : juce::String("Nothing was recorded.");
        else {
            message = "Recorded " + juce::String(outcome.notesAdded) + (outcome.notesAdded == 1 ? " note" : " notes") + " on " + where
                + (outcome.replaced ? " (replaced the earlier notes)" : "");
            if (outcome.noteLimitReached) message += ". The clip is full, so later notes were left out";
        }
        if (outcome.droppedEvents > 0) message += ". Some played notes could not be captured";
        statusBar.setProjectStatus(message, message);
        sessionView.setImportStatus(message, {});
        sessionView.refreshFromDocument();
        loadSelectedClip();
    }

    void chooseRelinkFolder() {
        if (projectBusy || controller.isBusy()) return;
        if (controller.missingMedia().empty()) { sessionView.setImportStatus("No audio is missing.", {}); return; }
        const auto start = controller.currentFile().getParentDirectory();
        relinkChooser = std::make_unique<juce::FileChooser>("Choose the folder that contains the missing audio",
                                                           start.isDirectory() ? start : juce::File{});
        juce::Component::SafePointer<MainComponent> safe(this);
        relinkChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser) {
                if (safe && chooser.getResult().isDirectory())
                    alien::command::relinkMissingAudio(safe->controller, chooser.getResult());
            });
    }

    // The engine plays what the view shows; the piano roll editing a rack channel plays the rack's pattern.
    int modeForTab(int tab) const {
        if (tab == 1 && rollTarget.rack && !songPlayback && !engine.rackPerformMode.load()) return alien::rackMode;
        return alien::patternModeForTab(tab, engine.patternMode.load(), songPlayback, engine.rackPerformMode.load());
    }
    // FL Studio's channel piano roll: the piano roll edits a rack channel's steps in the selected pattern as notes.
    void openRackChannel(int channel) {
        if (!controller.channelRack().validChannel(channel) || controller.isRecording()) return;
        rollTarget = {true, channel};
        rollEditRefused = false;
        loadSelectedClip();
        showView(1);
        const int mode = modeForTab(1);
        if (engine.patternMode.exchange(mode) != mode) releaseNotes();
        pianoRoll.grabKeyboardFocus();
        statusBar.setProjectStatus("Editing " + juce::String(controller.channelRack().info[static_cast<std::size_t>(channel)].name)
                                       + " as notes. Each note is one step; pick a Session clip to edit clips again.", {});
    }

public:
    // Only a file over a part of the window that cannot take it gets here: the views that can are asked first. Open
    // one that can, as a drag out of the browser does, and the next move lands on it.
    bool isInterestedInFileDrag(const juce::StringArray& files) override { return alien::filedrop::anySample(files) || alien::filedrop::anyMidi(files) || alien::filedrop::anyWithExtension(files, "mp4;mov;m4v"); }
    void fileDragEnter(const juce::StringArray& files, int, int) override {
        const int tab = alien::filedrop::landingTab(files, tabs.getCurrentTabIndex(), workspace.isDeviceView(), [](const juce::File& file) {
            const auto clip = alien::midi_import::read(file);
            return clip.ok() && clip.drums();
        });
        if (tab >= 0) showView(tab);
    }
    void filesDropped(const juce::StringArray& files, int, int) override {
        statusBar.setProjectStatus(files.size() == 1 ? juce::String("Drop audio on a Session cell or a Song lane, and MIDI on the piano roll or Channel Rack. Nothing was imported.")
                                                     : juce::String(alien::filedrop::oneFileMessage), {});
    }
private:
    void showView(int index) {
        if (workspace.isDeviceView()) workspace.showDevices(false);
        tabs.setCurrentTabIndex(index);
        syncViewButtons();
        if(auto* view=currentWorkspace();view&&view->isDetached())view->bringToFront();
    }

    void syncViewButtons() {
        topBar.setActiveView(workspace.isDeviceView() ? -1 : tabs.getCurrentTabIndex());
        updateEditorTitle();
    }

    void updateEditorTitle() {
        const auto& d = controller.document();
        const auto dot = juce::String(juce::CharPointer_UTF8("  \xc2\xb7  "));
        switch (tabs.getCurrentTabIndex()) {
        case 0: workspace.setEditorTitle("Step Sequencer", stepsView.subtitle()); break;
        case 1:
            if (rollTarget.rack) {
                const auto& rack = controller.channelRack();
                const auto& name = rack.info[static_cast<std::size_t>(rollTarget.channel)].name;
                const auto& pattern = rack.patternNames[static_cast<std::size_t>(rack.selectedPattern)];
                workspace.setEditorTitle("Piano Roll", "Channel Rack" + dot + juce::String::fromUTF8(name.c_str(), static_cast<int>(name.size()))
                                         + dot + juce::String::fromUTF8(pattern.c_str(), static_cast<int>(pattern.size())));
            } else if (rollTarget.placement != 0) {
                const auto name = d.placementName(rollTarget.placement);
                workspace.setEditorTitle("Piano Roll", d.tracks[static_cast<std::size_t>(d.selectedTrack)].name + dot + "Song clip"
                                         + (name.isNotEmpty() ? dot + name : juce::String{}));
            } else workspace.setEditorTitle("Piano Roll", d.tracks[static_cast<std::size_t>(d.selectedTrack)].name + dot
                                            + d.scenes[static_cast<std::size_t>(d.selectedScene)].name);
            break;
        case 2: workspace.setEditorTitle("Session", sessionView.subtitle()); break;
        case 3: workspace.setEditorTitle("Mixer", juce::String(d.trackCount()) + " channels"); break;
        case 4: workspace.setEditorTitle("Drum Sampler", "128 sample pads per track"); break;
        case 5: workspace.setEditorTitle("Song", timelineView.subtitle()); break;
        case 6: workspace.setEditorTitle("Audio Lab", "Record a take or render a tempo match"); break;
        case 7: workspace.setEditorTitle("Plugin Rack", "VST3 instruments and ordered track / master FX"); break;
        case 8: workspace.setEditorTitle("Channel Rack", rackView.subtitle()); break;
        default: break;
        }
    }

    void updateOctave() { keyboardDock.setOctave(typingInput.typing.octave()); }

    // Undo / redo / file commands --------------------------------------------
    void undo() { if (projectBusy || controller.isBusy() || controller.isRecording()) return; snapshotPlugins(SnapshotReason::whenEdited); releaseNotes(); controller.undo(); }
    void redo() { if (projectBusy || controller.isBusy() || controller.isRecording()) return; snapshotPlugins(SnapshotReason::whenEdited); releaseNotes(); controller.redo(); }
    // REQ-26: the history list, in a window of its own.
    juce::Component::SafePointer<juce::DialogWindow> historyWindow;
    void showUndoHistory() {
        if (historyWindow != nullptr) delete historyWindow.getComponent();
        const juce::Component::SafePointer<MainComponent> safe(this);
        auto panel = std::make_unique<alien::HistoryPanel>();
        panel->rows = [safe] { return safe != nullptr ? safe->controller.historyRows() : std::vector<alien::DocumentHistory::Row>{}; };
        panel->jump = [safe](std::uint64_t node) {
            if (safe == nullptr || safe->projectBusy || safe->controller.isBusy() || safe->controller.isRecording()) return;
            safe->snapshotPlugins(SnapshotReason::whenEdited);
            safe->releaseNotes();
            safe->controller.jumpToHistory(node);
        };
        panel->name = [safe](const juce::String& name) { if (safe != nullptr) safe->controller.nameHistoryState(name); };
        panel->refresh();
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "Undo history";
        options.dialogBackgroundColour = alien::ui::colours::window;
        options.content.setOwned(panel.release());
        options.useNativeTitleBar = true;
        options.resizable = true;
        historyWindow = alien::ui::launchThemedDialog(options);
    }
    void newProject() { confirmDiscardChanges("start a new session", [this] { controller.newProjectFromDefault(); }); }
    void newEmptyProject() { confirmDiscardChanges("start an empty session", [this] { controller.newProject(); }); }
    void openProject() { confirmDiscardChanges("open another session", [this] { controller.chooseProjectToOpen(); }); }
    // REQ-30: File > Export to DAWproject. Loaded plugins are asked for their presets here, on the message thread.
    void exportForeignProject() {
        if (exportCancellation || projectBusy || controller.isBusy() || controller.isRecording()) return;
        foreignExportChooser = std::make_unique<juce::FileChooser>("Export to DAWproject",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("AlienStudioSession.dawproject"),
            alien::foreign_export::wildcard);
        const juce::Component::SafePointer<MainComponent> safe(this);
        foreignExportChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting, [safe](const juce::FileChooser& chooser) {
            if (safe != nullptr && chooser.getResult() != juce::File{})
                safe->writeForeignExport(chooser.getResult().withFileExtension("dawproject"));
        });
    }
    void writeForeignExport(const juce::File& file) {
        alien::SessionProjectData data;
        if (!controller.snapshotSession(data)) return;
        alien::foreign_export::PluginIdentities identities;
        const auto identify = [&](const alien::PluginState& state) {
            alien::foreign_export::PluginIdentity found;
            if (state.instanceId != 0 && pluginHost.exportIdentity(state.instanceId, found.format, found.id, found.preset))
                identities[state.instanceId] = std::move(found);
        };
        const auto rack = [&](const alien::PluginRackState& r) {
            identify(r.instrument);
            for (const auto& effect : r.effects) identify(effect);
        };
        for (const auto& r : data.plugins) rack(r);
        rack(data.masterPlugins);
        for (const auto& r : data.returnPlugins) rack(r);
        for (const auto& r : data.busPlugins) rack(r);
        controller.writeForeignProject(file, std::move(data), std::move(identities),
            [](const juce::StringArray& notes, const juce::String& error) {
                if (error.isNotEmpty() || notes.isEmpty()) return;   // the status line has said it
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Exported, with some things left out",
                                                       notes.joinIntoString("\n"));
            });
    }
    void importForeignProject() {
        confirmDiscardChanges("import a project", [this] {
            controller.onImportReport = [](const juce::File& file, const juce::StringArray& notes) {
                if (notes.isEmpty()) return;
                juce::StringArray shown = notes;
                if (shown.size() > 20) { shown.removeRange(20, shown.size() - 20); shown.add("...and " + juce::String(notes.size() - 20) + " more."); }
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "Imported " + file.getFileName(),
                    "Some things changed or did not come across:\n\n" + shown.joinIntoString("\n"));
            };
            controller.chooseForeignProject(knownPlugins.getTypes());
        });
    }
    void openProjectPluginsOff() {
        confirmDiscardChanges("open another session", [this] {
            pluginsOffChooser = std::make_unique<juce::FileChooser>("Open a session with plugins off",
                controller.currentFile().getParentDirectory(), "*.alienstudio");
            pluginsOffChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [safe = juce::Component::SafePointer<MainComponent>(this)](const juce::FileChooser& chooser) {
                    if (safe == nullptr || !chooser.getResult().existsAsFile()) return;
                    safe->pluginsOffFile = chooser.getResult();
                    safe->controller.openProject(safe->pluginsOffFile);
                });
        });
    }
    void loadSwitchedOffPlugins() {
        if (projectBusy || controller.isBusy() || !pluginHost.externalPluginsOff) return;
        snapshotPlugins(SnapshotReason::always);   // what was edited in the stock plugins is kept
        pluginHost.externalPluginsOff = false;
        restorePlugins(true);
    }
    // CLOUD-01: a synced folder, a network share or another drive. Choosing it backs up the open project at once.
    void chooseBackupFolder() {
        const auto now = alien::ProjectController::backupFolder();
        backupFolderChooser = std::make_unique<juce::FileChooser>("Choose a folder on another drive, or one that a cloud service syncs", now);
        backupFolderChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe = juce::Component::SafePointer<MainComponent>(this)](const juce::FileChooser& chooser) {
                const auto folder = chooser.getResult();
                if (!safe || folder == juce::File{}) return;
                if (!alien::ProjectController::setBackupFolder(folder)) { safe->backupSettingFailed(); return; }
                safe->statusBar.setProjectStatus("Each save is now also backed up", folder.getFullPathName());
                safe->controller.backUpSaved();
            });
    }
    void backupSettingFailed() {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Backup folder", "Alien Studio could not store this setting.", "OK", this);
    }

    void chooseSharedSnapshot(bool publish) {
        if (projectBusy || activeCapture || !controller.canEditMidiClips()) return;
        auto safe = juce::Component::SafePointer<MainComponent>(this);
        const auto scope = controller.document().identityScope;
        sharedSnapshotChooser = std::make_unique<juce::FileChooser>(
            publish ? "Choose a shared or cloud-synced folder" : "Choose Session.alienstudio inside a shared snapshot",
            lastSharedFolder, publish ? juce::String{} : juce::String("Session.alienstudio"));
        sharedSnapshotChooser->launchAsync(juce::FileBrowserComponent::openMode
            | (publish ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles),
            [safe, publish, scope](const juce::FileChooser& chooser) {
                if (!safe || safe->projectBusy || safe->activeCapture || !safe->controller.canEditMidiClips()
                    || safe->controller.document().identityScope != scope || chooser.getResult() == juce::File{}) return;
                const auto file = chooser.getResult();
                if (publish) {
                    safe->lastSharedFolder = file;
                    safe->controller.publishSharedSnapshot(file);
                } else {
                    safe->confirmDiscardChanges("open a shared snapshot", [safe, file, scope] {
                        if (!safe || safe->projectBusy || safe->activeCapture || safe->controller.document().identityScope != scope) return;
                        safe->controller.openSharedSnapshot(file);
                    });
                }
            });
    }

    void openRecentProject(int index) {
        if (projectBusy || controller.isBusy() || controller.isRecording()) return;
        const auto recent = alien::ProjectController::recentProjects();
        if (index < 0 || index >= static_cast<int>(recent.size())) return;
        const auto file = recent[static_cast<std::size_t>(index)];
        if (!file.existsAsFile()) {
            alien::ProjectController::removeRecentProject(file);
            statusBar.setProjectStatus("Recent project not found: " + file.getFileName(), file.getFullPathName());
            return;
        }
        confirmDiscardChanges("open a recent session", [this, file] { controller.openProject(file); });
    }
    void openProjectTemplate(int index) {
        if (projectBusy || controller.isBusy() || controller.isRecording()) return;
        const auto templates = alien::ProjectController::projectTemplates();
        if (index < 0 || index >= static_cast<int>(templates.size())) return;
        const auto file = templates[static_cast<std::size_t>(index)];
        if (!file.existsAsFile()) {
            statusBar.setProjectStatus("Template not found: " + file.getFileName(), file.getFullPathName());
            return;
        }
        confirmDiscardChanges("start a session from a template", [this, file] { controller.openTemplate(file); });
    }
    void clearDefaultTemplate() {
        if (projectBusy || controller.isBusy() || controller.isRecording()) return;
        const bool cleared = alien::ProjectController::clearDefaultTemplate();
        statusBar.setProjectStatus(cleared ? "Default template cleared" : "Could not clear default template",
                                   alien::ProjectController::defaultTemplateFile().getFullPathName());
    }
    void clearRecentProjects() {
        if (projectBusy || controller.isBusy() || controller.isRecording()) return;
        const bool cleared = alien::ProjectController::clearRecentProjects();
        statusBar.setProjectStatus(cleared ? "Recent projects cleared" : "Could not clear recent projects",
                                   alien::ProjectController::recentProjectsFile().getFullPathName());
    }
    // CLOUD-01: open the project's kept version `index` (newest first) in its place, unsaved.
    void openProjectVersion(int index) {
        const auto versions=alien::ProjectController::projectVersions(controller.currentFile());
        if(index<0||index>=static_cast<int>(versions.size()))return;
        const auto version=versions[static_cast<size_t>(index)];
        confirmDiscardChanges("open an earlier version", [this,version] { controller.openVersion(version); });
    }

    juce::String projectName() const {
        const auto& file = controller.currentFile();
        return file != juce::File{} ? file.getFileNameWithoutExtension() : juce::String("Untitled");
    }

    void updateUndoState() {
        topBar.setUndoState(controller.canUndo() ? controller.undoLabel() : juce::String{},
                            controller.canRedo() ? controller.redoLabel() : juce::String{});
        const bool dirty = controller.isDirty();
        if (auto* window = getTopLevelComponent(); window != nullptr && window != this)
            window->setName((dirty ? "*" : "") + projectName() + juce::String(" - Alien Studio"));
        if (dirty && !wasDirty)
            statusBar.setProjectStatus(projectName() + juce::String(juce::CharPointer_UTF8("  \xc2\xb7  unsaved changes")),
                                       "Autosaved every minute; use Save to keep your work.");
        wasDirty = dirty;
        updateStatusState();
    }

    void parentHierarchyChanged() override {
        auto* window = getTopLevelComponent();
        if (window == this || window == keySource.getComponent()) return;
        if (keySource != nullptr) keySource->removeKeyListener(this);
        keySource = window;
        if (window != nullptr) window->addKeyListener(this);
        updateUndoState();
    }

    // Window-level shortcuts. Text fields and the piano roll handle their own
    // Ctrl+Z first; this only sees keys nothing else used.
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (key.getKeyCode()==juce::KeyPress::escapeKey && controller.cancelWarpPreparation()) return true;
        // PARITY-40: the keymap supplies these chords. Ctrl+K still toggles the palette, and while it is open
        // nothing else acts, so typing in the palette does not trigger the other bindings.
        if (keymap.matches(alien::keys::Action::commandPalette, key)) {
            if (palette.isOpen()) palette.close(); else { releaseNotes(); openCommandPalette(); }
            return true;
        }
        if (palette.isOpen()) return false;
        if (keymap.matches(alien::keys::Action::openMenus, key)) { releaseNotes(); applicationToolbar.openMenus(); return true; }
        if (keymap.matches(alien::keys::Action::audioSettings, key)) { applicationToolbar.menuItemSelected(alien::ApplicationToolbar::audioSettings, 4); return true; }
        if (keymap.matches(alien::keys::Action::undo, key)) { undo(); return true; }
        if (keymap.matches(alien::keys::Action::redo, key)) { redo(); return true; }
        if (keymap.matches(alien::keys::Action::saveAs, key)) { controller.chooseSavePath(false); return true; }
        if (keymap.matches(alien::keys::Action::save, key)) { controller.save(); return true; }
        if (keymap.matches(alien::keys::Action::openProject, key)) { openProject(); return true; }
        if (keymap.matches(alien::keys::Action::newProject, key)) { newProject(); return true; }
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() && !mods.isAltDown() && !mods.isShiftDown() && alien::keys::normalizeKey(key) == 'J'
            && timelineView.isShowing()
            && dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) == nullptr)
            return timelineView.timelineCanvas().consolidateSelection();
        return false;
    }

    void updateStatusState() {
        using State = alien::StatusBar::State;
        statusBar.setState(controller.isBusy() ? State::busy
                           : !controller.currentFile().existsAsFile() ? State::unsaved
                           : controller.isDirty() ? State::edited : State::saved);
    }

    void updateEngineStatus() {
        if (auto* current = audio.getCurrentAudioDevice()) deviceDropouts.store(std::max(0, current->getXRunCount()));
        const auto dot = juce::String(juce::CharPointer_UTF8("  \xc2\xb7  "));
        juce::String text = "No audio device";
        if (auto* device = audio.getCurrentAudioDevice()) {
            auto name = device->getName();
            if (name.length() > 28) name = name.substring(0, 27) + "...";
            text = name + dot + juce::String(device->getCurrentSampleRate() / 1000.0, 1) + " kHz" + dot
                + juce::String(device->getCurrentBufferSizeSamples()) + " smp" + dot + "CPU "
                + juce::String(juce::roundToInt(audio.getCpuUsage() * 100.0)) + "%";
        }
        statusBar.setEngineStatus(text);
        if (auto* device = audio.getCurrentAudioDevice(); device != nullptr && device->getCurrentSampleRate() > 0)
            topBar.setOutputLatencyMs(1000.0 * device->getOutputLatencyInSamples() / device->getCurrentSampleRate());
    }

    // The default or saved output could not be opened: try the other output devices (current driver first) and keep
    // the first that works. Returns a status line when one opened (and clears the error), empty when none did.
    juce::String tryOtherOutputDevices(juce::String& error) {
        juce::AudioDeviceManager::AudioDeviceSetup failed;
        audio.getAudioDeviceSetup(failed);
        std::vector<alien::audio_fallback::TypeDevices> types;
        for (auto* type : audio.getAvailableDeviceTypes()) {
            type->scanForDevices();
            alien::audio_fallback::TypeDevices group{type->getTypeName().toStdString(), {}};
            for (const auto& name : type->getDeviceNames(false)) group.devices.push_back(name.toStdString());
            types.push_back(std::move(group));
        }
        const auto current = audio.getCurrentAudioDeviceType().toStdString();
        const auto list = alien::audio_fallback::candidates(current, failed.outputDeviceName.toStdString(), types);
        const auto chosen = alien::audio_fallback::openFirstWorking(list, [this](const alien::audio_fallback::Candidate& c) {
            audio.setCurrentAudioDeviceType(juce::String(c.type), true);
            juce::AudioDeviceManager::AudioDeviceSetup setup;
            audio.getAudioDeviceSetup(setup);
            setup.outputDeviceName = juce::String(c.device);
            setup.inputDeviceName = {};
            setup.useDefaultInputChannels = false;
            setup.inputChannels.clear();
            setup.useDefaultOutputChannels = true;
            const auto result = audio.setAudioDeviceSetup(setup, true);
            return audio.getCurrentAudioDevice() != nullptr ? std::string() : (result.isNotEmpty() ? result.toStdString() : std::string("no device"));
        });
        if (chosen < 0) return {};
        error = {};
        return "The saved or default audio output could not be opened, so Alien Studio is using " + juce::String(list[static_cast<std::size_t>(chosen)].device) + ". Change it in Audio settings.";
    }

    // The main window stays hidden while the startup splash is up, so wait
    // until it is on screen before showing the audio error.
    static void showAudioErrorWhenVisible(juce::Component::SafePointer<MainComponent> safeThis, juce::String error) {
        juce::Timer::callAfterDelay(250, [safeThis, error] {
            if (safeThis == nullptr) return;
            if (!safeThis->isShowing()) { showAudioErrorWhenVisible(safeThis, error); return; }
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                "Audio initialization failed",
                "Alien Studio could not open the default audio output device.\n\n" + error,
                "OK", safeThis.getComponent());
        });
    }

    // After a crash the previous session's autosave is offered once the main
    // window is on screen.
    static void offerRecoveryWhenVisible(juce::Component::SafePointer<MainComponent> safeThis) {
        juce::Timer::callAfterDelay(300, [safeThis] {
            if (safeThis == nullptr) return;
            if (!safeThis->isShowing()) { offerRecoveryWhenVisible(safeThis); return; }
            const auto when = alien::ProjectController::recoveryFile().getLastModificationTime();
            const auto original = alien::ProjectController::recoveredOriginalFile();
            auto* window = new juce::AlertWindow("Recover unsaved work?",
                "Alien Studio did not close normally. An autosave of "
                    + (original != juce::File{} ? "\"" + original.getFileNameWithoutExtension() + "\"" : juce::String("your session"))
                    + " from " + when.toString(true, true, false) + " is available.",
                juce::MessageBoxIconType::NoIcon, safeThis.getComponent());
            window->addButton("Recover", 1, juce::KeyPress(juce::KeyPress::returnKey));
            window->addButton("Discard", 0);
            window->enterModalState(true, juce::ModalCallbackFunction::create([safeThis](int result) {
                if (safeThis == nullptr) return;
                if (result == 1) safeThis->controller.recoverSession();
                else safeThis->controller.discardRecovery();
            }), true);
        });
    }

    // Callbacks ---------------------------------------------------------------
    void changeListenerCallback(juce::ChangeBroadcaster* source) override {
        if (source == &audio) {   // the user changed the audio setup: remember it
            alien::saveAudioDeviceSettings(alien::audioDeviceSettingsFile(), audio.createStateXml().get());
            return;
        }
        const int tab = tabs.getCurrentTabIndex();
        const int newMode = modeForTab(tab);
        if (tab == 1 && rollTarget.rack) loadSelectedClip();   // the rack may have changed while another view showed
        if (engine.patternMode.exchange(newMode) != newMode) releaseNotes();
        else pianoRoll.releaseAudition();
        syncViewButtons();
    }

    alien::sample_preview::TempoTarget samplePreviewTempoTarget() {
        const auto& d = controller.document();
        return alien::sample_preview::tempoTarget(d.timeline, d.bpm, engine.patternMode.load() == alien::songMode,
            engine.playing.load(), engine.timelinePosition.load(), timelineView.timelineCanvas().cursorTick());
    }

    void timerCallback() override {
        const auto syncSource = engine.syncSource.load(std::memory_order_acquire);
        const auto generation = engine.externalSync.generation();
        const auto publishSync = [this](const alien::SyncCommand& command) { engine.externalSync.publish(command); };
        alien::MidiInputPipe::SystemEvent event{};
        for (int i = 0; i < 128 && engine.midi.popSystem(event); ++i) {
            if (syncSource == alien::SyncSource::midiClock && event.size == 1)
                midiClockSync.process(event.bytes[0], event.timestampMs, generation, publishSync);
            else if (syncSource == alien::SyncSource::mtc && event.timestampMs >= mtcSelectedAt)
                mtcSync.process(std::span(event.bytes).first(event.size), event.timestampMs, event.token,
                                generation, publishSync);
        }
        if (syncSource == alien::SyncSource::mtc)
            mtcSync.poll(juce::Time::getMillisecondCounterHiRes(), generation, publishSync);
        if (!projectBusy) { controller.runFollowActions(); controller.runClipFollowActions(); controller.runRepeatingClips(); }   // T2-05: scene and clip follow actions
        // T2-05: Record to Song notes what each track plays; a stop after playing ends the recording.
        if (controller.performanceRecording()) {
            if (controller.performanceHeard() && engine.sessionBeat.load() < 0.0) sessionView.finishRecordingToSong();
            else controller.observePerformance();
        }
        const auto& sampleDestination = controller.document();
        devicesView.samples().setTransportTempo(samplePreviewTempoTarget());
        devicesView.samples().setImportEnabled(!projectBusy && !controller.isBusy() && !controller.isRecording() && !activeCapture
            && !sampleDestination.cellClip(sampleDestination.selectedTrack, sampleDestination.selectedScene) && !controller.isTrackFrozen(sampleDestination.selectedTrack),
            !projectBusy && !controller.isBusy() && !controller.isRecording() && !activeCapture && !controller.isTrackFrozen(sampleDestination.selectedTrack));
        devicesView.presets().setApplyEnabled(!projectBusy && !controller.isBusy() && !controller.isRecording() && !activeCapture);
        applicationToolbar.refreshState();
        pluginPanel.setLoudness({engine.masterLoudness.momentary(), engine.masterLoudness.shortTerm(), engine.masterLoudness.integrated()});
        // T2-03: keep the compare level matched to the difference Master FX make, short-term, as the music changes.
        {
            const float match = alien::MasterCompare::matchFor(engine.masterLoudness.shortTerm(), engine.masterCompare.before().shortTerm());
            if (engine.playing.load() && std::isfinite(engine.masterLoudness.shortTerm())) engine.masterCompare.setMatchDb(match);
            if (engine.masterCompare.comparing.load()) pluginPanel.setCompareMaster(true, engine.masterCompare.matchDbNow());
        }
        pluginPanel.setStereo({engine.masterStereo.correlation(), engine.masterStereo.width(), engine.masterStereo.balanceDb()});
        // T2-03: the Master spectrum, only while Master FX is on screen (the FFT runs here, not in the callback).
        if (pluginPanel.showsMaster()) {
            spectrumSamples.resize(alien::spectrum::fftSize);
            if (engine.masterSpectrum.latest(spectrumSamples.data(), alien::spectrum::fftSize))
            {
                const auto frame = alien::spectrum::analyse(spectrumSamples.data(), deviceRate());
                pluginPanel.spectrumView().setSpectrum(frame);
                // The mix's long-term balance: only while the mix itself plays and is not silent.
                const bool sounding = std::any_of(frame.db.begin(), frame.db.end(), [](float db) { return db > -100.0f; });
                if (engine.playing.load() && !engine.referenceListening.load() && sounding) mixSpectrumAverage.add(frame);
                pluginPanel.spectrumView().setAverages(mixSpectrumAverage.empty() ? alien::spectrum::Bands{} : mixSpectrumAverage.result(),
                    referenceAudio && !referenceSpectrum.db.empty()
                        ? alien::spectrum::shifted(referenceSpectrum, juce::Decibels::gainToDecibels(referenceGain())) : alien::spectrum::Bands{});
            }
        }
        controller.pollRecording();
        controller.pollAudioLoop();   // T2-05
        controller.releaseReplacedAudio();   // audio of a replaced project, once the engine has let go of it
        controller.releaseUnreachableAudio();   // audio no edit can bring back, while stopped (T1-04 D16)
        // Channel Rack hits and track MIDI the engine had no room for (T1-04 D10, D11), then streamed audio that
        // dropped out or could not be read (D12); one message a tick, so neither hides the other.
        if (!controller.reportDroppedNotes()) controller.reportStreamProblems();
        captureHistory.drain(engine.capturedNotes);   // keeps the engine's ring from filling between captures
        const int recordPhase = engine.recording.phase.load();
        // A take the engine has not picked up yet already shows as recording.
        topBar.setRecordState(controller.isRecording() && recordPhase == alien::RecordControls::idle
                                  ? static_cast<int>(alien::RecordControls::recording) : recordPhase);
        pianoRoll.setLocked(!rollTarget.rack && rollTarget.placement == 0 && controller.isRecording() && controller.recordingTrack() == controller.document().selectedTrack
                            && controller.recordingScene() == controller.document().selectedScene);
        const bool isPlaying = engine.playing.load();
        topBar.setPlaying(isPlaying);
        tickOscFeedback();
        const bool stepMode = engine.patternMode.load() == 0;
        const int currentStep = stepMode && isPlaying ? engine.currentStep.load() : -1;
        stepsView.setPlayhead(currentStep);
        const auto& d = controller.document();
        const bool rackMode = engine.patternMode.load() == 3;
        const int rackStep = rackMode && isPlaying ? engine.rackStep.load() : -1;
        const bool rackEditorPlaying = isPlaying && engine.activeRackClip.load() != 0
            && engine.activeRackClip.load() == d.channelRack.clips[static_cast<std::size_t>(d.channelRack.selectedPattern)];
        rackView.setPlayhead(rackEditorPlaying ? engine.rackStep.load() : -1);
        int displayStep = rackMode ? rackStep : currentStep;
        if (!stepMode && !rackMode) {
            const int position = engine.sessionTrackPositions[static_cast<std::size_t>(d.selectedTrack)].load();
            displayStep = position >= 0 ? position / 1000 : -1;
        }
        const bool songShown = engine.patternMode.load() == alien::songMode;
        juce::String songPosition, songMeter = "4/4";
        if (songShown) {
            // The whole song: show where the playhead is on the song's own bars, beats (of each bar's time
            // signature) and sixteenths.
            const auto position = engine.timelinePosition.load();
            displayStep = isPlaying && position >= 0 ? static_cast<int>(position / alien::timeline::ticksPerStep) : -1;
            const auto bar = controller.timeline().meterMap().barAt(static_cast<double>(std::max<std::int64_t>(0, displayStep >= 0 ? position : 0)));
            const auto into = std::max<std::int64_t>(0, (displayStep >= 0 ? position : 0) - bar.start);
            songMeter = juce::String(bar.meter.numerator) + "/" + juce::String(bar.meter.denominator);
            if (displayStep >= 0)
                songPosition = juce::String(bar.index + 1) + " . " + juce::String(into / bar.meter.beatTicks() + 1) + " . "
                             + juce::String((into % bar.meter.beatTicks()) / alien::timeline::ticksPerStep + 1);
        }
        topBar.setPosition(displayStep, isPlaying || displayStep >= 0, songShown ? "Song" : rackMode ? "Rack" : stepMode ? "Steps" : "Session",
                           songPosition, songMeter);
        devicesView.midi().tick();
        updatePadBank();
        devicesView.midiOut().tick();
        devicesView.controlSurface().tick(d.trackCount(), d.sceneCount());
        syncMidiOutputTargets();
        syncMidiFx();
        mixerPanel.tick();
        controllerDispatcher.sync(controller.document(), engine.controllerMappings);   // P0 WS-3
        controllerDispatcher.drain(engine.controllerEvents, controller);
        // P0 WS-5: armed lanes record the mixer's, macros' and plugins' moves while the Song plays; the engine plays the
        // control meanwhile.
        if (automationWriter.update(controller, {engine.playing.load() && engine.patternMode.load() == alien::songMode, engine.timelinePosition.load()},
                                    juce::Time::getMillisecondCounterHiRes(),
                                    [this](const alien::automation::ParameterTarget& target) { return pluginHost.parameterTouch(target); }) > 0) {
            applyMacros(false);   // a recorded macro's knob was put back; its parameters follow
            timelineView.refresh();
        }
        for (std::size_t t = 0; t < ToneEngine::sessionTracks; ++t)
            engine.automationWriting[t].store(automationWriter.writingMask(static_cast<int>(t)), std::memory_order_relaxed);
        engine.mixWriting.store(automationWriter.mixWriting(), std::memory_order_relaxed);
        const auto channels = automationWriter.channelsWriting();
        for (std::size_t p = 0; p < channels.size(); ++p) engine.channelWriting[p].store(channels[p], std::memory_order_relaxed);
        engine.setMacrosWriting(automationWriter.macrosWriting());
        engine.setParametersWriting(automationWriter.pluginsWriting());
        sessionView.tick();
        tickPluginMidiLearn();
        tickHoverMap();
        const auto stoppedTimecode = syncSource == alien::SyncSource::mtc ? engine.timecodePosition.load() : -1;
        timelineView.setPlayhead(engine.patternMode.load() == alien::songMode
            ? (isPlaying ? engine.timelinePosition.load() : stoppedTimecode) : -1);
        tickVideo(engine.patternMode.load() == alien::songMode ? (isPlaying ? engine.timelinePosition.load() : stoppedTimecode) : -1);
        if (timelineView.isShowing()) timelineView.timelineCanvas().updateInputMeters();
        audioTools.setDestination(d.selectedTrack, d.selectedScene);
        if (activeCapture) {
            audioTools.setMeter(activeCapture->level.load());
            audioTools.setStatus("Recording " + juce::String(activeCapture->frames.load() / activeCapture->sampleRate, 1) + " s / " + juce::String(activeCapture->writtenFrames.load() / activeCapture->sampleRate, 1) + " s written to disk");
            if (activeCapture->done.load()) finishRecording();
        }
        if (pianoRoll.isStepRecording())
            for (const auto& key : devicesView.midi().stepNotes().take())
                if (pianoRoll.isShowing()) pianoRoll.stepNote(key.pitch, key.velocity);
        for (int note = 0; note < 128; ++note) {
            const bool on = engine.midi.isNoteOn(note);
            if (on != keyboardState.isNoteOn(4, note)) {
                if (on) keyboardState.noteOn(4, note, 0.8f);
                else keyboardState.noteOff(4, note, 0.0f);
            }
        }
        if (rollTarget.rack) pianoRoll.setPlayheadStep(rackEditorPlaying ? engine.rackStep.load() : -1.0);
        else pianoRoll.setPlayheadStep(engine.sessionTrackPositions[static_cast<std::size_t>(d.selectedTrack)].load() / 1000.0);
        pluginHost.poll();   // plugins that failed on the audio thread are reported here, never from it
        if (pluginHost.changed.exchange(false)) controller.runtimePluginEdited();
        {   // PARITY-38: an ARA insert that came, went, was bypassed or failed changes who plays its track.
            std::vector<std::uint64_t> loaded;
            for (const auto& insert : pluginHost.araInserts()) loaded.push_back(insert.instance);
            if (loaded != araInstances && !projectBusy) { araInstances = std::move(loaded); controller.republishSong(); }
        }
        if (workspace.isFxDockVisible()) {
            const int destination = fxDockTarget();
            if (!isCurrentFxDock(destination) || fxDockEditable != fxDockCanEdit(destination))
                refreshFxDock();
            if (statusTicks % 4 == 0)
                fxDock.updateReadings([this](std::uint64_t instance, const juce::String& id) -> std::optional<alien::FxDock::Reading> {
                    const auto reading = pluginHost.parameterReading({instance, id.toStdString()});
                    if (!reading) return std::nullopt;
                    return alien::FxDock::Reading{reading->value, reading->text};
                });
        }
        if (++statusTicks % 10 == 0) updateEngineStatus();
        if (statusTicks % (20 * 60) == 0) controller.autosaveIfNeeded(); // Once a minute.
    }

    void handleNoteOn(juce::MidiKeyboardState*, int channel, int note, float velocity) override {
        if (channel == 4) return; // MIDI highlight only; sound uses its own audio pipe.
        if (pianoRoll.isShowing()) pianoRoll.stepNote(note, velocity);
        if (!keyboardState.isNoteOnForChannels(0x7 & ~(1 << (channel - 1)), note))
            engine.notes.push(note, velocity);
    }
    void handleNoteOff(juce::MidiKeyboardState*, int channel, int note, float) override {
        if (channel == 4) return;
        if (!keyboardState.isNoteOnForChannels(0x7, note)) {
            engine.notes.push(note, 0);
            pianoRoll.stepNote(note, 0.0f);
        }
    }

    void applyUserAppearance(const alien::prefs::Appearance& nextAppearance, const alien::keys::Keymap& nextKeymap) {
        appearance = nextAppearance;
        appearance.scale = alien::prefs::snapUiScale(appearance.scale);
        keymap = nextKeymap;
        alien::locale::setLanguage(appearance.language);
        alien::prefs::saveAppearance(appearance, alien::prefs::appearanceFile());
        alien::keys::saveKeymap(keymap, alien::keys::keymapFile());
        alien::ui::wheelMovesControls = appearance.wheelMovesControls;
        alien::ui::noteColours = appearance.noteColours;
        if (pluginHost.tabbedEditors != appearance.tabbedPluginEditors) {
            pluginHost.closeEditorWindows();   // open ones belong to the other arrangement
            pluginHost.tabbedEditors = appearance.tabbedPluginEditors;
        }
        if (const bool faces = alien::prefs::showsStationFaces(appearance); alien::ui::stationFaces != faces) {
            pluginHost.closeEditorWindows();   // an open effect window keeps the face it was opened with
            alien::ui::stationFaces = faces;
        }
        alien::ui::applyPalette(alien::prefs::resolveTheme(appearance).palette);
        studioLookAndFeel.applyCurrentColours();
        juce::Desktop::getInstance().setGlobalScaleFactor(appearance.scale);
        for (int i = 0; i < juce::Desktop::getInstance().getNumComponents(); ++i)
            if (auto* component = juce::Desktop::getInstance().getComponent(i)) {
                if (auto* doc = dynamic_cast<juce::DocumentWindow*>(component))
                    doc->setBackgroundColour(alien::ui::colours::window);
                alien::ui::applyBrandTitleBar(*component);
                component->sendLookAndFeelChange();
                component->repaint();
            }
        applicationToolbar.setKeymap(keymap);
        applicationToolbar.applyLanguageLabels();
        pianoRoll.applyLanguage();
        if (appearanceWindow != nullptr)
            appearanceWindow->setName(alien::locale::tr(alien::locale::Id::appearanceTitle));
    }

    static juce::File padBankSettingsFile() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Alien Studio/PadBank.xml");
    }

    void loadPadBankSettings() {
        auto& bank = devicesView.midi().pads();
        const auto file = padBankSettingsFile();
        const auto data = file.getSize() <= 8192 ? juce::parseXML(file) : nullptr;
        if (data == nullptr || !data->hasTagName("PadBank")) return;
        bank.setCount(data->getIntAttribute("count", alien::MidiPadBank::defaultCount));
        for (const auto* pad : data->getChildIterator()) {
            const int index = pad->getIntAttribute("index", -1);
            if (!pad->hasTagName("Pad") || index < 0 || index >= alien::MidiPadBank::size) continue;
            bank.setBinding(index, pad->getIntAttribute("note", -1));
            padBankColours[index] = juce::jlimit(0, 7, pad->getIntAttribute("colour", index % 8));
        }
    }

    void savePadBankSettings() {
        const auto& bank = devicesView.midi().pads();
        juce::XmlElement data("PadBank");
        data.setAttribute("count", bank.count());
        for (int pad = 0; pad < alien::MidiPadBank::size; ++pad) {
            auto* entry = data.createNewChildElement("Pad");
            entry->setAttribute("index", pad);
            entry->setAttribute("note", bank.binding(pad));
            entry->setAttribute("colour", padBankColours[pad]);
        }
        const auto file = padBankSettingsFile();
        if (file.getParentDirectory().createDirectory().wasOk()) {
            juce::TemporaryFile temporary(file);
            if (data.writeTo(temporary.getFile()) && temporary.overwriteTargetFileWithTemporary()) return;
        }
        statusBar.setProjectStatus("Could not save Pad Bank colors and MIDI assignments.", {});
    }

    void showPadBank() {
        if (padBankWindow == nullptr) {
            auto panel = std::make_unique<alien::MidiPadBankPanel>(devicesView.midi().pads(), padBankColours);
            panel->onMode = [this, padPanel = panel.get()](alien::MidiPadBank::Mode mode) {
                auto& bank = devicesView.midi().pads();
                if (bank.getMode() == alien::MidiPadBank::Mode::drums && mode != alien::MidiPadBank::Mode::drums
                    && engine.liveDrumTrack.load() == padBankDrumTrack) drumPanel.onRoute(-1);
                if (mode == alien::MidiPadBank::Mode::drums) {
                    padBankDrumTrack = controller.document().selectedTrack;
                    drumPanel.onRoute(padBankDrumTrack);
                } else if (mode == alien::MidiPadBank::Mode::clips) {
                    padPanel->setFirstScene(controller.document().selectedScene);
                }
                bank.setMode(mode);
                updatePadBank();
            };
            panel->onFirstScene = [this](int offset) {
                padBankSceneOffset = offset;
                devicesView.midi().pads().clearPending();
            };
            panel->onUseSelectedScene = [this, padPanel = panel.get()] {
                padPanel->setFirstScene(controller.document().selectedScene);
                updatePadBank();
            };
            panel->onBrowse = [this](int pad) { browsePadSample(pad); };
            panel->onPlay = [this](int pad) {
                const auto mode = devicesView.midi().pads().getMode();
                if (mode == alien::MidiPadBank::Mode::clips) launchPadClip(pad);
                else if (mode == alien::MidiPadBank::Mode::synth) playSynthPad(pad, 0.8f);
                else if (mode == alien::MidiPadBank::Mode::drums && controller.isRecording()) recordMousePad(pad);
                else drumPanel.onHit(controller.document().selectedTrack, pad);
            };
            panel->onSave = [this] { savePadBankSettings(); };
            panel->onConnectMpk = [this] { return devicesView.midi().connectMpkPads(); };
            panel->onConnectMpd = [this] { return devicesView.midi().connectMpd218Pads(); };
            panel->onConnectFlkey = [this] { return devicesView.midi().connectFlkeyPads(); };
            const auto& project = controller.document();
            using Mode = alien::MidiPadBank::Mode;
            using ClipState = alien::launchpad_x::ClipState;
            const auto selected = surfaceClipState(project.selectedTrack, project.selectedScene);
            const auto initial = selected != ClipState::empty && selected != ClipState::offline ? Mode::clips
                : project.tracks[project.selectedTrack].settings.instrument == 1 ? Mode::drums : Mode::synth;
            panel->setMode(initial);
            panel->onMode(initial);
            juce::DialogWindow::LaunchOptions options;
            options.dialogTitle = "MIDI Pad Bank";
            options.dialogBackgroundColour = alien::ui::colours::surface;
            options.componentToCentreAround = this;
            options.useNativeTitleBar = true;
            options.escapeKeyTriggersCloseButton = true;
            options.resizable = false;
            options.content.setOwned(panel.release());
            padBankWindow.reset(options.create());
        }
        padBankWindow->setVisible(true);
        alien::ui::applyBrandTitleBar(*padBankWindow);
        padBankWindow->toFront(true);
        updatePadBank();
    }

    void browsePadSample(int pad) {
        if (projectBusy || controller.isBusy() || controller.isRecording()) return;
        const auto& doc = controller.document();
        const auto scope = doc.identityScope;
        const auto track = doc.trackId(alien::TrackRole::session, doc.selectedTrack);
        const auto mode = devicesView.midi().pads().getMode();
        if (mode == alien::MidiPadBank::Mode::synth) return;
        const bool clipMode = mode == alien::MidiPadBank::Mode::clips;
        const int row = doc.selectedTrack, scene = padBankSceneOffset + pad;
        if (clipMode && (!doc.isValidCell(row, scene) || doc.cellClip(row, scene))) {
            statusBar.setProjectStatus("Choose a pad assigned to an empty Session slot.", {});
            return;
        }
        const auto sceneId = clipMode ? doc.scenes[scene].id : 0;
        padBankChooser = std::make_unique<juce::FileChooser>("Load audio into pad " + juce::String(pad + 1),
            juce::File{}, alien::audio_import::wildcard);
        juce::Component::SafePointer<MainComponent> safe(this);
        padBankChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe, scope, track, pad, clipMode, sceneId](const juce::FileChooser& chooser) {
                if (!safe || !chooser.getResult().existsAsFile()) return;
                const auto& current = safe->controller.document();
                const int row = current.trackSlot(track, alien::TrackRole::session);
                if (current.identityScope != scope || row < 0) return;
                if (!clipMode) { safe->controller.loadDrum(chooser.getResult(), row, pad); return; }
                const auto target = std::find_if(current.scenes.begin(), current.scenes.end(),
                    [sceneId](const auto& item) { return item.id == sceneId; });
                if (target != current.scenes.end())
                    alien::command::importSampleToCell(safe->controller, chooser.getResult(), row,
                        static_cast<int>(target - current.scenes.begin()));
            });
    }

    void recordMousePad(int pad) {
        const int note = alien::drumBaseNote + pad;
        auto& generation = padBankMouseNotes[pad];
        if (generation != 0) engine.notes.push(note, 0.0f);
        generation = ++padBankMouseGeneration;
        engine.notes.push(note, 0.8f);
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::Timer::callAfterDelay(65, [safe, pad, note, pressed = generation] {
            if (safe && safe->padBankMouseNotes[pad] == pressed) {
                safe->padBankMouseNotes[pad] = 0;
                safe->engine.notes.push(note, 0.0f);
            }
        });
    }

    void releaseSynthPad(int pad) {
        const auto voice = std::exchange(padBankSynthVoices[pad], {});
        if (voice.sequence == 0 || voice.scope != controller.document().identityScope) return;
        const int row = controller.document().trackSlot(voice.track, alien::TrackRole::session);
        if (row >= 0) engine.trackAuditions.push(ToneEngine::trackAuditionEvent(row, alien::MidiPadBank::synthNote(pad)), 0.0f);
    }

    void playSynthPad(int pad, float velocity) {
        if (projectBusy || controller.isBusy() || pad < 0 || pad >= devicesView.midi().pads().count()) return;
        const auto& doc = controller.document();
        const int row = doc.selectedTrack;
        if (row < 0 || row >= doc.trackCount()) return;
        releaseSynthPad(pad);
        const auto sequence = ++padBankMouseGeneration;
        padBankSynthVoices[pad] = {doc.trackId(alien::TrackRole::session, row), doc.identityScope, sequence};
        engine.trackAuditions.push(ToneEngine::trackAuditionEvent(row, alien::MidiPadBank::synthNote(pad)), velocity);
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::Timer::callAfterDelay(180, [safe, pad, sequence] {
            if (safe && safe->padBankSynthVoices[pad].sequence == sequence) safe->releaseSynthPad(pad);
        });
    }

    void launchPadClip(int pad) {
        if (projectBusy || controller.isBusy() || pad < 0 || pad >= devicesView.midi().pads().count()) return;
        const int track = controller.document().selectedTrack;
        const int scene = padBankSceneOffset + pad;
        using State = alien::launchpad_x::ClipState;
        const auto state = surfaceClipState(track, scene);
        if (state == State::empty || state == State::offline) {
            statusBar.setProjectStatus(state == State::empty ? "This pad has an empty Session slot." : "This pad's audio is offline.", {});
            return;
        }
        if (tabs.getCurrentTabIndex() != 2) showView(2);
        setSongMode(false);
        sessionView.handleControllerClip(track, scene);
    }

    // Direct plug-in MIDI learn (from a plug-in window's bar): arm, touch a control in that plug-in, move a MIDI
    // control. The capture comes from the audio thread's lock-free learn; the binding is the MapController command, so
    // it is one Undo step and saved with the project. Only one learn is armed at a time (the Session view's is dropped).
    static std::int64_t learnClockMs() { return static_cast<std::int64_t>(juce::Time::getMillisecondCounterHiRes()); }
    void armPluginMidiLearn(std::uint64_t instance) {
        stopHoverMap();
        sessionView.cancelControllerLearn();
        mixerPanel.cancelTalkbackLearn();
        engine.controllerMappings.cancelLearn();
        pluginLearn.arm(learnClockMs(), instance);
        pluginLearnMessage = {}; pluginLearnName = {}; pluginLearnMessageInstance = instance;
    }
    void cancelPluginMidiLearn() {
        if (!pluginLearn.armed()) return;
        engine.controllerMappings.cancelLearn();
        pluginLearn.cancel();
        pluginLearnMessage = "Learn cancelled";
    }
    void touchPluginMidiLearn(const alien::automation::ParameterTarget& target) {
        if (!pluginLearn.parameterTouched(target, learnClockMs())) return;
        if (const auto touched = pluginHost.lastTouchedParameter(); touched && touched->first == target) pluginLearnName = touched->second;
        engine.controllerMappings.beginLearn(alien::MidiControllerMappings::Learn::cc);
    }
    const alien::controller_map::Mapping* pluginMappingOfLastTouched(std::uint64_t instance) {
        const auto touched = pluginHost.lastTouchedParameter();
        if (!touched || touched->first.instance != instance) return nullptr;
        return alien::controller_map::mappingFor(controller.document().controllerMappings,
            alien::controller_map::Target{alien::controller_map::Kind::pluginParameter, 0, -1, instance, touched->first.parameterId});
    }
    void clearPluginMidiLearn(std::uint64_t instance) {
        const auto* mapping = pluginMappingOfLastTouched(instance);
        if (mapping == nullptr) return;
        const auto result = alien::command::CommandEngine(controller).execute(alien::command::ClearControllerMapping{mapping->channel, mapping->controller, mapping->source});
        pluginLearnMessage = result.ok ? "Link cleared" : result.error;
        pluginLearnMessageInstance = instance;
    }
    juce::String pluginMidiLearnStatus(std::uint64_t instance) {
        if (pluginLearn.armed() && pluginLearn.instance() == instance)
            return pluginLearn.wantsControl() ? "Move a knob or fader for " + pluginLearnName.fromFirstOccurrenceOf(": ", false, false) + juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6"))
                                              : juce::String("Touch a control in this plug-in") + juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6"));
        if (pluginLearnMessage.isNotEmpty() && pluginLearnMessageInstance == instance) return pluginLearnMessage;
        if (const auto* m = pluginMappingOfLastTouched(instance)) {
            const auto touched = pluginHost.lastTouchedParameter();
            return touched->second.fromFirstOccurrenceOf(": ", false, false) + " linked to CC " + juce::String(m->controller) + ", channel " + juce::String(m->channel + 1);
        }
        return {};
    }
    void tickPluginMidiLearn() {
        if (!pluginLearn.armed()) return;
        if (pluginLearn.tick(learnClockMs())) {
            engine.controllerMappings.cancelLearn();
            pluginLearnMessage = "Learn timed out";
            return;
        }
        if (!pluginLearn.wantsControl()) return;
        const int code = engine.controllerMappings.takeLearned();
        if (code < 0) return;
        const auto instance = pluginLearn.instance();
        const auto name = pluginLearnName.fromFirstOccurrenceOf(": ", false, false);
        const auto result = pluginLearn.controlLearned(code, controller.document().controllerMappings);
        pluginLearnMessageInstance = instance;
        if (!result) { pluginLearnMessage = "That control cannot be linked (mapping table full)"; return; }
        const auto& m = result->mapping;
        const auto done = alien::command::CommandEngine(controller).execute(alien::command::MapController{
            alien::controller_map::Kind::pluginParameter, -1, -1, m.channel, m.controller, m.target.instance, m.target.parameterId, m.source, m.options});
        if (!done.ok) { pluginLearnMessage = done.error; return; }
        pluginLearnMessage = name + " linked to CC " + juce::String(m.controller) + ", channel " + juce::String(m.channel + 1)
            + (result->displacedByControl ? " (that control moved from another target)" : result->displacedByTarget ? " (its old control was replaced)" : "");
    }

    // REQ-23: hover-to-map. While the mode is on, the control under the pointer is the learn target. The audio thread's
    // learn is armed for the hovered control (a CC for a fader or knob, any control for a button) and read back on the
    // timer; the binding is the MapController command, one Undo step per mapping, and the mode stays on for the next.
    void setHoverMap(bool on) {
        if (on) {
            sessionView.cancelControllerLearn();
            mixerPanel.cancelTalkbackLearn();
            cancelPluginMidiLearn();
        }
        hoverMap.setEnabled(on);
        hoverMapArmed = false;
        engine.controllerMappings.cancelLearn();
        mixerPanel.setHoverMap(on);
        mixerPanel.setHoverMapStatus(on ? juce::String("Point at a control, then move a knob or pad") : juce::String());
    }
    void stopHoverMap() { if (hoverMap.enabled()) setHoverMap(false); }
    void armHoverMap() {
        using Listen = alien::HoverMidiMap::Listen;
        const auto listen = hoverMap.listen();
        if (listen == Listen::none) {
            if (hoverMapArmed) engine.controllerMappings.cancelLearn();
            hoverMapArmed = false;
            return;
        }
        engine.controllerMappings.beginLearn(listen == Listen::cc ? alien::MidiControllerMappings::Learn::cc : alien::MidiControllerMappings::Learn::any);
        hoverMapArmed = true;
    }
    static juce::String hoverControlName(alien::controller_map::Kind kind, int track) {
        using K = alien::controller_map::Kind;
        return juce::String("track ") + juce::String(track + 1) + (kind == K::trackVolume ? " volume" : kind == K::trackPan ? " pan" : kind == K::trackMute ? " mute" : " solo");
    }
    void tickHoverMap() {
        if (!hoverMap.enabled() || !hoverMapArmed) return;
        const int code = engine.controllerMappings.takeLearned();
        if (code < 0) return;
        const auto hovered = hoverMap.hovered();
        const auto& d = controller.document();
        if (!hovered || hovered->track >= d.trackCount()) { armHoverMap(); return; }
        const auto result = hoverMap.controlLearned(code, d.trackId(alien::TrackRole::session, hovered->track).value, d.controllerMappings);
        if (!result) { mixerPanel.setHoverMapStatus("That control cannot be linked (mapping table full)"); armHoverMap(); return; }
        const auto& m = result->mapping;
        const auto done = alien::command::CommandEngine(controller).execute(alien::command::MapController{
            hovered->kind, hovered->track, -1, m.channel, m.controller, 0, {}, m.source, m.options});
        const auto control = juce::String(m.source == alien::controller_map::Source::note ? "note " : "CC ") + juce::String(m.controller) + ", channel " + juce::String(m.channel + 1);
        mixerPanel.setHoverMapStatus(done.ok ? hoverControlName(hovered->kind, hovered->track) + " linked to " + control
                                               + (result->displacesOtherTarget ? " (moved from another target)" : result->replacesOldControl ? " (old control replaced)" : "")
                                             : juce::String(done.error));
        armHoverMap();
    }

    void updatePadBank() {
        using Mode = alien::MidiPadBank::Mode;
        auto& bank = devicesView.midi().pads();
        auto* panel = padBankWindow == nullptr ? nullptr
            : static_cast<alien::MidiPadBankPanel*>(padBankWindow->getContentComponent());
        if (bank.takeLearned()) {
            savePadBankSettings();
            if (panel != nullptr) panel->learned();
        }
        const auto& doc = controller.document();
        const int track = doc.selectedTrack;
        if (padBankProjectScope != doc.identityScope) {
            padBankProjectScope = doc.identityScope;
            padBankSceneOffset = doc.selectedScene;
            bank.clearPending();
            if (panel != nullptr) panel->setFirstScene(padBankSceneOffset);
        }
        if (bank.getMode() == Mode::drums && track != padBankDrumTrack) {
            padBankDrumTrack = track;
            drumPanel.onRoute(track);
        }
        const int pending = bank.takeClip();
        if (pending >= 0 && bank.getMode() == Mode::clips) launchPadClip(pending);
        for (int pad = 0; pad < alien::MidiPadBank::size; ++pad) {
            const int velocity = bank.takeSynth(pad);
            if (velocity > 0 && bank.getMode() == Mode::synth) playSynthPad(pad, static_cast<float>(velocity) / 127.0f);
        }
        const auto hits = bank.takeHits();
        if (panel == nullptr || !padBankWindow->isVisible()) return;
        std::array<juce::String, alien::MidiPadBank::size> labels;
        for (int pad = 0; pad < alien::MidiPadBank::size; ++pad) {
            const int scene = padBankSceneOffset + pad;
            if (bank.getMode() == Mode::clips) {
                if (scene < doc.sceneCount()) {
                    const auto& clip = doc.clip(track, scene);
                    labels[pad] = clip.audioFileName.isNotEmpty() ? clip.audioFileName : doc.scenes[scene].name;
                }
            } else if (bank.getMode() == Mode::synth) {
                labels[pad] = juce::MidiMessage::getMidiNoteName(alien::MidiPadBank::synthNote(pad), true, true, 4);
            } else {
                const auto& path = doc.tracks[track].drumPaths[pad];
                if (path.isNotEmpty()) labels[pad] = juce::File(path).getFileNameWithoutExtension();
            }
        }
        panel->update(doc.tracks[track].name, labels, doc.sceneCount(),
                      !projectBusy && !controller.isBusy() && !controller.isRecording()
                          && !controller.isTrackFrozen(track), hits);
    }

    // DJ-01: the optional DJ module. Absent is normal (the menu entry stays hidden); a file that is there but
    // will not load keeps the entry so the user can read why and what to do.
    static void djModuleLog(int level, const char* message) {
        alien::DiagnosticLog(alien::DiagnosticLog::defaultFile("dj-module.log")).write(level == 2 ? "error" : level == 1 ? "warn" : "info", message);
    }
    void loadDjModule() {
        const auto exeDir = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
        const auto dataDir = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
        const auto override = juce::SystemStats::getEnvironmentVariable("ALIEN_DJ_MODULE_DIR", {});
        const auto settingsDir = dataDir.getChildFile("Alien Studio").getChildFile("DJ").getFullPathName().toStdString();
        AlienDjHost host{};
        host.structSize = sizeof(AlienDjHost);
        host.abiVersion = ALIEN_DJ_ABI_VERSION;
        host.settingsDirUtf8 = settingsDir.c_str();
        host.log = &MainComponent::djModuleLog;
        const auto paths = alien::dj::candidatePaths(exeDir.getFullPathName().toStdString(),
                                                     dataDir.getFullPathName().toStdString(), override.toStdString());
        djLoad = djModule.loadFirst(paths, host);
        djModuleFound = djLoad.status != alien::dj::LoadStatus::notFound;
        if (djModuleFound && djLoad.status != alien::dj::LoadStatus::loaded) djModuleLog(1, djLoad.message.c_str());
        if (djModule.loaded()) {
            // DJ-02: the module's audio joins the device next to the engine; JUCE sums every registered callback.
            // DJ-05: the deck effects run inside the module's render through this hook, set before audio starts.
            if (djModule.api().setInsert) djModule.api().setInsert(djModule.instance(), &alien::dj::DjFxChain::insert, &djFx);
            djAudio = std::make_unique<alien::dj::DjHostAudio>(djModule.api(), djModule.instance(), engine.cueOutput, &djFx, &djRecorder);
            audio.addAudioCallback(djAudio.get());
        }
    }
    void openDjModule() {
        if (djModuleWindow) { djModuleWindow->toFront(true); return; }
        alien::dj::DjPanelServices services{&djModule, djAudio.get(), &djDecoder};
        services.fx = &djFx;
        services.recorder = &djRecorder;
        services.midi = &engine.djMidi;   // DJ-06
        devicesView.midi().setDjTap(&engine.djMidi);
        services.controlsFile = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio/dj-controls.json");
        services.midiInputs = [this] { return devicesView.midi().connectedInputs(); };
        services.hostedEffects = [this] {
            std::vector<juce::PluginDescription> found;
            for (const auto& d : knownPlugins.getTypes())
                if (!d.isInstrument && alien::isHostedPluginFormat(d.pluginFormatName) && !(pluginPanel.isBlocked && pluginPanel.isBlocked(d))) found.push_back(d);
            return found;
        };
        services.loadHosted = [this](const juce::PluginDescription& description, juce::String& error) {
            const auto xml = description.createXml();
            alien::PluginState state(xml ? xml->toString() : juce::String(), {});
            const double rate = djAudio ? djAudio->sampleRate() : 48000.0;
            return alien::instantiatePlugin(state, false, rate, error);   // in this process, behind the fault guard
        };
        djModuleWindow = new alien::dj::DjWindow(std::make_unique<alien::dj::DjModulePanel>(djLoad, services), *this);
    }

    void openScriptConsole() {
        if (scriptConsoleWindow) { scriptConsoleWindow->toFront(true); return; }
        auto* panel = new alien::ScriptConsole([safe = juce::Component::SafePointer<MainComponent>(this)] {
            if (!safe || safe->projectBusy || safe->activeCapture) return static_cast<alien::ProjectController*>(nullptr);
            return &safe->controller;
        });
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(panel);
        options.dialogTitle = "Script Console";
        options.dialogBackgroundColour = alien::ui::colours::surface;
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = false;
        scriptConsoleWindow = alien::ui::launchThemedDialog(options);
    }

    void showAppearance() {
        if (appearanceWindow != nullptr) { appearanceWindow->toFront(true); return; }
        auto* panel = new alien::AppearancePanel(appearance, keymap);
        panel->onChanged = [this](const alien::prefs::Appearance& nextAppearance, const alien::keys::Keymap& nextKeymap) {
            applyUserAppearance(nextAppearance, nextKeymap);
        };
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(panel);
        options.dialogTitle = alien::locale::tr(alien::locale::Id::appearanceTitle);
        options.dialogBackgroundColour = alien::ui::colours::surface;
        options.useNativeTitleBar = true;
        options.resizable = false;
        appearanceWindow = alien::ui::launchThemedDialog(options);
    }

    juce::String oscRuntimeStatusText() const {
        juce::StringArray parts;
        if (oscRemote.isListening())
            parts.add("Listening on UDP " + juce::String(oscRemote.port()) + " (no password)");
        else if (oscSettings.enabled)
            parts.add("Listen failed on UDP " + juce::String(oscSettings.port));
        else
            parts.add("Listen off");
        if (oscFeedback.isConnected())
            parts.add("Feedback to " + oscFeedback.host() + ":" + juce::String(oscFeedback.port()));
        else if (oscSettings.feedbackEnabled)
            parts.add("Feedback failed (" + oscSettings.feedbackHost + ":" + juce::String(oscSettings.feedbackPort) + ")");
        else
            parts.add("Feedback off");
        if (!oscSettings.clockFollowEnabled)
            parts.add("Clock follow off");
        else if (engine.syncSource.load(std::memory_order_acquire) == alien::SyncSource::osc)
            parts.add(oscRemote.isListening() ? "Clock sync: Sync OSC active" : "Clock sync: Sync OSC (listen off)");
        else
            parts.add("Clock follow ready (choose Sync: OSC)");
        return parts.joinIntoString(" · ");
    }

    void refreshOscSettingsPanelStatus() {
        if (auto* panel = dynamic_cast<alien::OscSettingsPanel*>(oscSettingsWindow != nullptr ? oscSettingsWindow->getContentComponent() : nullptr))
            panel->setRuntimeStatus(oscRuntimeStatusText());
    }

    // Start/stop listen + feedback from machine-local settings. Message thread only.
    void applyOscRuntime(const alien::OscSettings& next, bool announce) {
        oscSettings = next;
        oscFeedbackSnapshot = {};
        oscRemote.stop();
        oscRemote.addressMap = oscSettings.addressMap;   // PARITY-19: custom addresses
        oscFeedback.disconnect();
        oscFeedback.addressMap = oscSettings.addressMap;
        if (oscSettings.enabled) {
            if (!oscRemote.start(oscSettings.port))
                /* keep enabled flag so the status can say the bind failed */;
        }
        if (oscSettings.feedbackEnabled)
            oscFeedback.connect(oscSettings.feedbackHost, oscSettings.feedbackPort);
        refreshOscSettingsPanelStatus();
        if (announce) {
            const auto note = oscRuntimeStatusText();
            statusBar.setProjectStatus(note, note);
        }
    }

    void tickOscFeedback() {
        if (!oscFeedback.isConnected()) return;
        const auto& doc = controller.document();
        const int tracks = doc.trackCount();
        const bool playing = engine.playing.load();
        const double bpm = doc.bpm;
        const bool first = !oscFeedbackSnapshot.valid;
        if (first || oscFeedbackSnapshot.playing != playing)
            oscFeedback.send(alien::osc_control::playingFeedback(playing));
        if (first || oscFeedbackSnapshot.bpm != bpm)
            if (const auto tempo = alien::osc_control::tempoFeedback(bpm))
                oscFeedback.send(*tempo);
        const int sendTracks = juce::jmin(tracks, 64);
        if (static_cast<int>(oscFeedbackSnapshot.mute.size()) != sendTracks
            || static_cast<int>(oscFeedbackSnapshot.solo.size()) != sendTracks) {
            // 255 = unknown; forces a full mute/solo dump after track-count changes.
            oscFeedbackSnapshot.mute.assign(static_cast<std::size_t>(sendTracks), 255);
            oscFeedbackSnapshot.solo.assign(static_cast<std::size_t>(sendTracks), 255);
        }
        for (int i = 0; i < sendTracks; ++i) {
            const bool mute = doc.tracks[static_cast<std::size_t>(i)].settings.mute;
            const bool solo = doc.tracks[static_cast<std::size_t>(i)].settings.solo;
            const auto muteBit = static_cast<std::uint8_t>(mute ? 1 : 0);
            const auto soloBit = static_cast<std::uint8_t>(solo ? 1 : 0);
            if (first || oscFeedbackSnapshot.mute[static_cast<std::size_t>(i)] != muteBit)
                if (const auto msg = alien::osc_control::trackMuteFeedback(i, mute, tracks))
                    oscFeedback.send(*msg);
            if (first || oscFeedbackSnapshot.solo[static_cast<std::size_t>(i)] != soloBit)
                if (const auto msg = alien::osc_control::trackSoloFeedback(i, solo, tracks))
                    oscFeedback.send(*msg);
            oscFeedbackSnapshot.mute[static_cast<std::size_t>(i)] = muteBit;
            oscFeedbackSnapshot.solo[static_cast<std::size_t>(i)] = soloBit;
        }
        oscFeedbackSnapshot.valid = true;
        oscFeedbackSnapshot.playing = playing;
        oscFeedbackSnapshot.bpm = bpm;
    }

    // INTEL-01: the chord idea board, with an optional online assistant that is off until the user turns it on.
    void showChordAssistant() {
        if (projectBusy || activeCapture) return;
        if (chordAssistantWindow != nullptr) { chordAssistantWindow->toFront(true); return; }
        juce::Component::SafePointer<MainComponent> safe(this);
        auto* panel = new alien::assistant::Panel(
            alien::assistant::projectHost(controller, engine, [safe] { if (safe != nullptr) safe->timelineView.refresh(); },
                [safe] { return safe == nullptr || safe->exportCancellation || safe->projectBusy || safe->activeCapture != nullptr; }),
            juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio").getChildFile("Assistant.json"));
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(panel);
        options.dialogTitle = "Chord assistant";
        options.dialogBackgroundColour = alien::ui::colours::surface;
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = false;
        chordAssistantWindow = alien::ui::launchThemedDialog(options);
    }

    // PLAYER-01: a drummer, a bassist and a keyboard player who follow the Song's chords, bars and sections.
    void showSessionPlayers() {
        if (projectBusy || activeCapture) return;
        if (sessionPlayersWindow != nullptr) { sessionPlayersWindow->toFront(true); return; }
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::DialogWindow::LaunchOptions options;
        auto* panel = new alien::session_player::Panel(controller, [safe] { if (safe != nullptr) safe->refreshAll(); });
        panel->blocked = [safe] { return safe == nullptr || safe->exportCancellation || safe->projectBusy || safe->activeCapture != nullptr; };
        options.content.setOwned(panel);
        options.dialogTitle = "Session players";
        options.dialogBackgroundColour = alien::ui::colours::surface;
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = false;
        sessionPlayersWindow = alien::ui::launchThemedDialog(options);
    }

    void showOscSettings() {
        if (projectBusy || activeCapture) return;
        if (oscSettingsWindow != nullptr) { oscSettingsWindow->toFront(true); refreshOscSettingsPanelStatus(); return; }
        auto* panel = new alien::OscSettingsPanel(oscSettings);
        panel->onApplied = [this](const alien::OscSettings& next) { applyOscRuntime(next, true); };
        panel->setRuntimeStatus(oscRuntimeStatusText());
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(panel);
        options.dialogTitle = alien::locale::tr(alien::locale::Id::oscSettingsTitle);
        options.dialogBackgroundColour = alien::ui::colours::surface;
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = false;
        oscSettingsWindow = alien::ui::launchThemedDialog(options);
    }

    void showAudioSettings() {
        if(projectBusy || activeCapture) return;
        if(audioSettingsWindow){audioSettingsWindow->toFront(true);return;}
        struct Panel final : juce::Component {
            Panel(juce::AudioDeviceManager& manager, ToneEngine& engineRef)
                : audio(manager), engine(engineRef),
                  selector(manager, 0, alien::maxTrackInputs, 0, alien::physicalOutputLimit, false, false, true, false) {
                layoutLabel.setText("Monitor layout", juce::dontSendNotification);
                layoutLabel.attachToComponent(&layout, true);
                for (const auto& info : alien::channel_layout::infos)
                    layout.addItem(info.label, static_cast<int>(info.id) + 1);
                layout.setSelectedId(static_cast<int>(engine.surroundMonitor.get()) + 1, juce::dontSendNotification);
                layout.onChange = [this] {
                    const auto id = alien::channel_layout::clamp(layout.getSelectedId() - 1);
                    engine.surroundMonitor.set(id);
                    alien::saveSurroundMonitorLayout(id);
                    const auto error = alien::applySurroundMonitorOutputs(audio, id);
                    if (error.isNotEmpty()) status.setText(error, juce::dontSendNotification);
                    else status.setText(alien::channel_layout::isSurround(id)
                                            ? "Front L/R carry the stereo mix; other speakers stay silent until multichannel buses ship."
                                            : juce::String{},
                                        juce::dontSendNotification);
                };
                status.setJustificationType(juce::Justification::centredLeft);
                status.setColour(juce::Label::textColourId, alien::ui::colours::textDim);
                addAndMakeVisible(layout);
                addAndMakeVisible(status);
                addAndMakeVisible(selector);
                setSize(560, 480);
            }
            void resized() override {
                auto area = getLocalBounds().reduced(12);
                auto row = area.removeFromTop(28);
                row.removeFromLeft(110);
                layout.setBounds(row.removeFromLeft(160));
                status.setBounds(area.removeFromTop(36).reduced(0, 4));
                selector.setBounds(area);
            }
            juce::AudioDeviceManager& audio;
            ToneEngine& engine;
            juce::Label layoutLabel, status;
            juce::ComboBox layout;
            juce::AudioDeviceSelectorComponent selector;
        };
        auto* panel = new Panel(audio, engine);
        juce::DialogWindow::LaunchOptions options; options.content.setOwned(panel);
        options.dialogTitle = "Audio input & output"; options.dialogBackgroundColour = alien::ui::colours::surface;
        options.useNativeTitleBar = true; options.resizable = false; audioSettingsWindow = alien::ui::launchThemedDialog(options);
    }
    void chooseRecording() {
        if(activeCapture){finishRecording();return;}
        if(projectBusy || controller.isBusy() || audioWorkCancellation)return;
        const int track=controller.document().selectedTrack,scene=controller.document().selectedScene;
        takeFileChooser=std::make_unique<juce::FileChooser>("Save new recording",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getNonexistentChildFile("AlienTake",".wav"),"*.wav");
        juce::Component::SafePointer<MainComponent> safe(this);
        takeFileChooser->launchAsync(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles,
            [safe,track,scene](const juce::FileChooser& chooser){if(safe && chooser.getResult()!=juce::File{})safe->beginRecording(chooser.getResult().withFileExtension("wav"),track,scene);});
    }
    void beginRecording(const juce::File& file,int track,int scene) {
        if(projectBusy || controller.isBusy() || activeCapture || !controller.document().isValidCell(track,scene))return;
        auto* device=audio.getCurrentAudioDevice();
        if(!device || device->getActiveInputChannels().countNumberOfSetBits()<audioTools.inputChannels()) {
            audioTools.setStatus("Enable the required input channels in Audio settings, then Record take.");return;
        }
        const double rate=device->getCurrentSampleRate();const int channels=audioTools.inputChannels();
        setProjectBusy(true);audioTools.setBusy(true);audioTools.setStatus("Preparing disk recording...");
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job=[safe,file,track,scene,rate,channels] {
            juce::String error;auto take=alien::DiskRecording::start(file,rate,channels,error);
            juce::MessageManager::callAsync([safe,take,track,scene,rate,channels,error] {
                if(!safe)return;
                if(!take){safe->setProjectBusy(false);safe->audioTools.setBusy(false);safe->audioTools.setStatus(error);return;}
                // Preparation may outlive a device change. Never attach a take
                // at the wrong rate; an empty abandoned take is cleaned up.
                auto* device=safe->audio.getCurrentAudioDevice();
                if(!device || device->getCurrentSampleRate()!=rate || device->getActiveInputChannels().countNumberOfSetBits()<channels){safe->setProjectBusy(false);safe->audioTools.setBusy(false);safe->audioTools.setStatus("Audio device changed while preparing. Start a new take.");return;}
                safe->activeCapture=take;safe->takeTrack=track;safe->takeScene=scene;
                safe->audioTools.setBusy(true,true);safe->audioTools.setDestination(track,scene);
                safe->engine.capture.store(take.get(),std::memory_order_release);
                safe->audioTools.setStatus("Recording to disk. Input monitoring is off. Stop & save take when finished.");
            });return juce::ThreadPoolJob::jobHasFinished;
        };audioWorkPool.addJob(std::move(job));
    }
    void finishRecording() {
        if(!activeCapture)return;
        { const juce::ScopedLock lock(audio.getAudioCallbackLock());engine.capture.store(nullptr); }
        const auto take=std::move(activeCapture);const int track=takeTrack,scene=takeScene;
        const auto available=controller.availableAudioBytes();
        audioTools.setBusy(true);audioTools.setMeter(0);audioTools.setStatus("Finalizing recorded WAV...");
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job=[safe,take,track,scene,available] {
            auto result=std::make_shared<alien::RecordingResult>(take->finish());
            auto decoded=std::make_shared<alien::AudioClipImportResult>();
            const auto frames=result->writtenFrames;
            if(result->file.existsAsFile() && frames<=std::min<std::size_t>(available,alien::SessionAudioClip::maxDecodedBytes)/(take->channels*sizeof(float)))
                *decoded=alien::decodeSessionAudioClip(result->file);
            juce::MessageManager::callAsync([safe,result,decoded,track,scene]{if(safe)safe->recordingFinished(*result,*decoded,track,scene);});
            return juce::ThreadPoolJob::jobHasFinished;
        };audioWorkPool.addJob(std::move(job));
    }
    void recordingFinished(const alien::RecordingResult& result,const alien::AudioClipImportResult& decoded,int track,int scene) {
        setProjectBusy(false);audioTools.setBusy(false);
        if(result.file.existsAsFile()) {
            const bool installed=decoded.clip && alien::command::installDecodedAudio(controller,result.file,track,scene,decoded.clip).ok;
            juce::String message="Saved take: "+result.file.getFullPathName();
            if(!installed)message+=". Kept on disk; this take could not be loaded into the RAM-based Session player.";
            if(result.error.isNotEmpty())message+=" "+result.error;
            audioTools.setStatus(message);
            if(closeAfterTake && !result.interrupted && result.error.isEmpty()){closeAfterTake=false;juce::JUCEApplication::getInstance()->systemRequestedQuit();}
            else closeAfterTake=false;
        } else {
            closeAfterTake=false;
            audioTools.setStatus(result.error+" Unfinished file: "+result.partialFile.getFullPathName()+". Use Recover takes after resolving disk problems.");
        }
    }
    void chooseTakeRecovery() {
        if(projectBusy || controller.isBusy())return;
        const auto files=alien::RecordingFile::unfinished();
        if(files.isEmpty()){audioTools.setStatus("No unfinished recording takes were found.");return;}
        juce::PopupMenu menu;
        for(int i=0;i<files.size();++i)menu.addItem(i+1,alien::RecordingFile::recoveryName(files[i]));
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&audioTools),[safe,files](int selected){
            if(safe && selected>0 && selected<=files.size())safe->recoverTake(files[selected-1]);
        });
    }
    void recoverTake(const juce::File& journal) {
        if(projectBusy || controller.isBusy())return;
        const int track=controller.document().selectedTrack,scene=controller.document().selectedScene;
        const auto available=std::min<std::size_t>(controller.availableAudioBytes(),alien::SessionAudioClip::maxDecodedBytes);
        setProjectBusy(true);audioTools.setBusy(true);audioTools.setStatus("Recovering unfinished recording...");
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job=[safe,journal,track,scene,available] {
            auto result=std::make_shared<alien::RecordingResult>(alien::RecordingFile::recover(journal));
            auto decoded=std::make_shared<alien::AudioClipImportResult>();
            if(result->file.existsAsFile() && static_cast<std::uint64_t>(result->file.getSize())<=available/4*3+alien::RecordingFile::headerSize)
                *decoded=alien::decodeSessionAudioClip(result->file);
            juce::MessageManager::callAsync([safe,result,decoded,track,scene]{if(safe)safe->recordingFinished(*result,*decoded,track,scene);});
            return juce::ThreadPoolJob::jobHasFinished;
        };audioWorkPool.addJob(std::move(job));
    }
    void chooseTempoWarp() {
        if(audioWorkCancellation){audioWorkCancellation->store(true);audioTools.setStatus("Cancelling tempo render...");return;}
        if(projectBusy || controller.isBusy())return;
        const int track=controller.document().selectedTrack,scene=controller.document().selectedScene;
        const auto& clip=controller.document().clip(track,scene);
        const double ratio=audioTools.sourceBpm()/engine.bpm.load();
        if(!std::isfinite(ratio) || ratio<0.5 || ratio>2){audioTools.setStatus("Use a duration ratio between 0.5 and 2.");return;}
        warpSourceChooser=std::make_unique<juce::FileChooser>("Choose source audio (including long recordings)",
            juce::File(clip.audioFilePath),alien::audio_import::wildcard);
        juce::Component::SafePointer<MainComponent> safe(this);
        warpSourceChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,
            [safe,track,scene,ratio](const juce::FileChooser& chooser){
                if(!safe || chooser.getResult()==juce::File{})return;
                const auto source=chooser.getResult();
                safe->warpFileChooser=std::make_unique<juce::FileChooser>("Save tempo-matched audio as a new WAV",
                    source.getSiblingFile(source.getFileNameWithoutExtension()+"-warped.wav"),"*.wav");
                safe->warpFileChooser->launchAsync(juce::FileBrowserComponent::saveMode|juce::FileBrowserComponent::canSelectFiles,
                    [safe,source,track,scene,ratio](const juce::FileChooser& output){if(safe && output.getResult()!=juce::File{})safe->startTempoWarp(output.getResult().withFileExtension("wav"),source,track,scene,ratio);});
            });
    }
    void startTempoWarp(const juce::File& file,const juce::File& source,int track,int scene,double ratio) {
        if(projectBusy || controller.isBusy())return;
        if(file.exists()){audioTools.setStatus("Choose a new filename to preserve existing audio.");return;}
        const auto available=std::min<std::size_t>(controller.availableAudioBytes(),alien::SessionAudioClip::maxDecodedBytes);
        setProjectBusy(true);audioTools.setBusy(true,false,true);audioTools.setStatus("Streaming pitch-preserving tempo match to disk...");
        audioWorkCancellation=std::make_shared<std::atomic<bool>>(false);auto cancel=audioWorkCancellation;
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job=[safe,file,source,track,scene,ratio,cancel,available]{
            auto result=std::make_shared<alien::RecordingResult>();
            auto decoded=std::make_shared<alien::AudioClipImportResult>();
            try {
                *result=alien::warpTempoFile(source,file,ratio,*cancel);
                if(result->file.existsAsFile() && static_cast<std::uint64_t>(result->file.getSize())<=available/4*3+alien::RecordingFile::headerSize)
                    *decoded=alien::decodeSessionAudioClip(result->file);
            } catch(const std::exception& e){result->error="Tempo render failed: "+juce::String(e.what());}
            juce::MessageManager::callAsync([safe,track,scene,result,decoded]{if(!safe)return;
                safe->audioWorkCancellation.reset();safe->setProjectBusy(false);safe->audioTools.setBusy(false);
                if(result->file.existsAsFile()) {
                    const bool installed=decoded->clip && alien::command::installDecodedAudio(safe->controller,result->file,track,scene,decoded->clip).ok;
                    safe->audioTools.setStatus("Tempo match saved: "+result->file.getFullPathName()+". Source preserved."+
                        (installed?juce::String{}:juce::String(" Kept on disk; could not load into the RAM-based Session player.")));
                } else safe->audioTools.setStatus(result->error);
            });return juce::ThreadPoolJob::jobHasFinished;
        };audioWorkPool.addJob(std::move(job));
    }

    void setProjectBusy(bool busy) {
        projectBusy = busy;
        controller.setExternalBusy(busy);
        topBar.setBusy(busy); sessionView.setBusy(busy); drumPanel.setBusy(busy);
        mixerPanel.setEnabled(!busy);   // the Arrangement stays usable (playing, scrolling); the controller refuses edits while busy
    }
    void refreshExtraViews() {
        const auto& d = controller.document();
        audioTools.setDestination(d.selectedTrack, d.selectedScene);
        juce::StringArray names;
        // 128 pads on each of 32 tracks: these tables are too large for the stack.
        auto paths = std::make_unique<std::array<std::array<juce::String, alien::drumPadCount>, alien::maxSessionTracks>>();
        auto slices = std::make_unique<std::array<std::array<alien::DrumSlice, alien::drumPadCount>, alien::maxSessionTracks>>();
        for (int t = 0; t < d.trackCount(); ++t) { names.add(d.tracks[t].name); (*paths)[t] = d.tracks[t].drumPaths; (*slices)[t] = d.tracks[t].drumSlices; }
        auto targets = std::make_unique<std::array<std::array<alien::DrumSliceTarget, alien::drumPadCount>, alien::maxSessionTracks>>();
        for (int t = 0; t < d.trackCount(); ++t) for (int p = 0; p < alien::drumPadCount; ++p) (*targets)[t][p] = controller.drumSliceTarget(t, p);
        auto sounds = std::make_unique<std::array<alien::DrumPadBank, alien::maxSessionTracks>>();
        for (int t = 0; t < d.trackCount(); ++t) (*sounds)[t] = d.tracks[t].drumPads;
        drumPanel.setPadSounds(*sounds);
        drumPanel.setTrackNames(names); drumPanel.setPaths(*paths, *slices); drumPanel.setSliceTargets(*targets);
        refreshPlugins();
        timelineView.refresh();
        // Where the song will start playing is the view's play position; tell the engine unless it is playing (a jump is not wanted here).
        if (!engine.playing.load() && engine.syncSource.load() != alien::SyncSource::mtc)
            engine.timelineSeek.store(timelineView.timelineCanvas().cursorTick());
    }
    // `from` and `to` are timeline ticks; to == -1 renders through the end of the song. While a render runs, asking again cancels it.
    void chooseWavExport(std::int64_t from = 0, std::int64_t to = -1) {
        if (exportCancellation) { exportCancellation->store(true); return; }
        if (projectBusy || controller.isBusy()) return;
        // P0-04: format, bit depth, dither and sample rate first, then where to save. The project keeps the choice
        // (SetExportSettings, one Undo step, saved with it), so the next export offers it again.
        const juce::String about = "Compressed copies share the same render. Title, artist and album are written to WAV and compressed files; copyright to WAV, MP3 and M4A.";
        auto* window = new juce::AlertWindow("Export song", about, juce::MessageBoxIconType::NoIcon, this);
        juce::StringArray rates;
        for (const int rate : alien::ExportFileSettings::sampleRates) rates.add(alien::ExportFileSettings::rateName(rate));
        window->addComboBox("format", {"WAV", "FLAC", "AIFF"}, "Lossless format");
        window->addComboBox("copies", {"Lossless only", "Lossless + Ogg", "Lossless + MP3", "Lossless + Ogg + MP3",
                                      "Lossless + M4A", "Lossless + Ogg + M4A", "Lossless + MP3 + M4A",
                                      "Lossless + Ogg + MP3 + M4A"}, "Deliverables");
        window->addComboBox("channels", {"Stereo", "Mono", "Split mono (left and right files)"}, "Channels");
        window->addComboBox("mp3rate", {"320 kbps", "256 kbps", "192 kbps", "128 kbps", "Variable, V0 (best)", "Variable, V2", "Variable, V4"}, "MP3 bit rate");
        window->addComboBox("bpmtag", {"No tempo tag", "Write the project tempo (MP3, M4A)"}, "Tempo tag");
        window->addComboBox("bits", {"16-bit", "24-bit", "32-bit float (WAV only)"}, "Bit depth");
        window->addComboBox("dither", {"Dither", "No dither"}, "Dither");
        window->addComboBox("rate", rates, "Sample rate");
        juce::StringArray levelling{"No normalizing", "Normalize to -1 dBTP"};
        for (const int lufs : alien::ExportFileSettings::loudnessTargets) levelling.add("Normalize to " + juce::String(lufs) + " LUFS (peaks under -1 dBTP)");
        window->addComboBox("normalize", levelling, "Normalize");
        // Hardware (External Instrument, External Audio Effect) only runs on the audio device, so a project that uses any
        // is exported in real time: the Song plays once through the device while the mix is recorded.
        const auto hardware = alien::externalDeviceBlockingRender(alien::toProjectData(controller.document()), -1);
        window->addComboBox("mode", {"Offline (faster than real time)", "Real time (plays through the audio device)"}, "Render");
        window->getComboBoxComponent("mode")->setSelectedItemIndex(hardware.isNotEmpty() ? 1 : 0, juce::dontSendNotification);
        // P0-04 part 3: the range, in bars, starting from what was chosen (the whole song, the loop or a section).
        const auto offeredBars = alien::export_range::barsOf(controller.timeline(), from, to);
        window->addTextEditor("fromBar", juce::String(offeredBars.from), "From bar");
        window->addTextEditor("toBar", juce::String(offeredBars.to), "To bar (included)");
        window->addTextEditor("title", {}, "Title");
        window->addTextEditor("artist", {}, "Artist");
        window->addTextEditor("album", {}, "Album");
        window->addTextEditor("copyright", {}, "Copyright");
        for (const char* tag : {"title", "artist", "album", "copyright"})
            window->getTextEditor(tag)->setInputRestrictions(alien::SongExportDelivery::maxTagLength);
        window->getComboBoxComponent("copies")->setSelectedItemIndex(0, juce::dontSendNotification);
        window->getComboBoxComponent("channels")->setSelectedItemIndex(0, juce::dontSendNotification);
        const auto last = controller.document().exportSettings;
        const auto& offered = alien::ExportFileSettings::sampleRates;
        window->getComboBoxComponent("format")->setSelectedItemIndex(static_cast<int>(last.format), juce::dontSendNotification);
        window->getComboBoxComponent("bits")->setSelectedItemIndex(last.bitDepth == 16 ? 0 : last.bitDepth == 24 ? 1 : 2, juce::dontSendNotification);
        window->getComboBoxComponent("dither")->setSelectedItemIndex(last.dither ? 0 : 1, juce::dontSendNotification);
        const auto& targets = alien::ExportFileSettings::loudnessTargets;   // item 2 on: one per loudness target
        const auto lastTarget = std::find(targets.begin(), targets.end(), last.loudnessTarget);
        window->getComboBoxComponent("normalize")->setSelectedItemIndex(!last.normalize ? 0
            : lastTarget == targets.end() ? 1 : 2 + static_cast<int>(lastTarget - targets.begin()), juce::dontSendNotification);
        window->getComboBoxComponent("rate")->setSelectedItemIndex(static_cast<int>(std::find(offered.begin(), offered.end(), last.sampleRate) - offered.begin()),
                                                                     juce::dontSendNotification);
        window->addButton("Choose destination...", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        alien::layout::twoColumns(*window, about, 620);   // 16 fields in one column do not fit a screen
        juce::Component::SafePointer<MainComponent> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, from, to, offeredBars](int result) {
            if (safe == nullptr || result != 1) return;
            // Bars left as offered keep the exact range chosen (a section need not start on a bar); others are converted.
            auto start = from, end = to;
            const alien::export_range::Bars chosenBars{window->getTextEditorContents("fromBar").trim().getIntValue(),
                                                       window->getTextEditorContents("toBar").trim().getIntValue()};
            if (!(chosenBars == offeredBars)) {
                juce::String why;
                const auto ticks = alien::export_range::ticksOf(safe->controller.timeline(), chosenBars.from, chosenBars.to, why);
                if (!ticks) { safe->timelineView.setStatus(why); return; }
                start = ticks->first; end = ticks->second;
            }
            alien::ExportFileSettings settings;
            settings.format = static_cast<alien::ExportFormat>(std::clamp(window->getComboBoxComponent("format")->getSelectedItemIndex(), 0, 2));
            const int bits = window->getComboBoxComponent("bits")->getSelectedItemIndex();
            settings.bitDepth = bits == 0 ? 16 : bits == 2 ? 32 : 24;
            settings.dither = window->getComboBoxComponent("dither")->getSelectedItemIndex() == 0;
            const int levelling = window->getComboBoxComponent("normalize")->getSelectedItemIndex();
            settings.normalize = levelling >= 1;
            if (levelling >= 2 && levelling - 2 < static_cast<int>(alien::ExportFileSettings::loudnessTargets.size()))
                settings.loudnessTarget = alien::ExportFileSettings::loudnessTargets[static_cast<std::size_t>(levelling - 2)];
            const auto& rateChoices = alien::ExportFileSettings::sampleRates;
            settings.sampleRate = rateChoices[static_cast<std::size_t>(std::clamp(window->getComboBoxComponent("rate")->getSelectedItemIndex(), 0,
                                                                                   static_cast<int>(rateChoices.size()) - 1))];
            if (!settings.valid()) { safe->timelineView.setStatus("32-bit float is only available as WAV. Choose WAV, or 16 or 24 bits."); return; }
            const bool realtime = window->getComboBoxComponent("mode")->getSelectedItemIndex() == 1;
            if (realtime) {
                // The file is written at the device's own rate: the engine, its plugins and the hardware all run at it.
                const int deviceRate = static_cast<int>(std::lround(safe->engine.deviceRate()));
                const auto& rates = alien::ExportFileSettings::sampleRates;
                if (std::find(rates.begin(), rates.end(), deviceRate) == rates.end()) {
                    safe->timelineView.setStatus("A real-time export is written at the audio device's rate, " + juce::String(deviceRate)
                        + " Hz, which the export formats do not offer. Change the device's rate in Audio settings, or export offline.");
                    return;
                }
                settings.sampleRate = deviceRate;
            }
            alien::SongExportDelivery delivery;
            const int copies = std::max(0, window->getComboBoxComponent("copies")->getSelectedItemIndex());
            delivery.oggCopy = (copies & 1) != 0;
            delivery.mp3Copy = (copies & 2) != 0;
            delivery.aacCopy = (copies & 4) != 0;
            delivery.mono = window->getComboBoxComponent("channels")->getSelectedItemIndex() == 1;
            delivery.splitMono = window->getComboBoxComponent("channels")->getSelectedItemIndex() == 2;
            delivery.title = window->getTextEditorContents("title").trim();
            delivery.artist = window->getTextEditorContents("artist").trim();
            delivery.album = window->getTextEditorContents("album").trim();
            delivery.copyright = window->getTextEditorContents("copyright").trim();
            const int rateChoice = std::clamp(window->getComboBoxComponent("mp3rate")->getSelectedItemIndex(), 0, 6);
            delivery.mp3Kbps = alien::SongExportDelivery::mp3RateChoices[static_cast<std::size_t>(std::min(rateChoice, 3))];
            if (rateChoice >= 4) delivery.mp3Vbr = (rateChoice - 4) * 2;   // V0, V2, V4
            if (window->getComboBoxComponent("bpmtag")->getSelectedItemIndex() == 1) delivery.bpm = std::round(safe->controller.document().bpm);
            if (delivery.hasTags() && settings.format != alien::ExportFormat::wav && !delivery.hasCopies()) {
                safe->timelineView.setStatus("Tags need WAV or a compressed copy.");
                return;
            }
            if (!(settings == safe->controller.document().exportSettings))
                alien::command::CommandEngine(safe->controller).execute(alien::command::SetExportSettings{settings});
            safe->chooseExportFile(settings, start, end, delivery, realtime);
        }), true);
    }
    void chooseExportFile(alien::ExportFileSettings settings, std::int64_t from, std::int64_t to,
                          alien::SongExportDelivery delivery, bool realtime = false) {
        if (exportCancellation || projectBusy || controller.isBusy()) return;
        juce::Component::SafePointer<MainComponent> safe(this);
        if (delivery.usesExternalEncoder()) {
            delivery.ffmpeg = externalExportEncoder.existsAsFile() ? externalExportEncoder : alien::external_export::findFfmpeg();
            if (!delivery.ffmpeg.existsAsFile()) {
                timelineView.setStatus("MP3 and M4A need FFmpeg. Choose the executable from an installed FFmpeg build.");
                exportFileChooser = std::make_unique<juce::FileChooser>("Choose the FFmpeg executable", juce::File{}, "ffmpeg*");
                exportFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [safe, from, to, settings, delivery, realtime](const juce::FileChooser& chooser) {
                        const auto chosen = chooser.getResult();
                        if (!safe || !chosen.existsAsFile()) return;
                        safe->externalExportEncoder = chosen;
                        // Finish this chooser's callback before replacing the chooser with the destination picker.
                        juce::MessageManager::callAsync([safe, from, to, settings, delivery, realtime] {
                            if (safe) safe->chooseExportFile(settings, from, to, delivery, realtime);
                        });
                    });
                return;
            }
        }
        if (delivery.hasCopies()) {
            const auto name = alien::file_naming::fileName(controller.document().fileNaming.exportName, "{project}",
                                                           exportNamingValues()).substring(0, 64).trim() + " export";
            exportFileChooser = std::make_unique<juce::FileChooser>("Choose a parent folder for the audio files");
            exportFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [safe, from, to, settings, delivery, name, realtime](const juce::FileChooser& chooser) {
                    if (safe && chooser.getResult().isDirectory())
                        safe->exportWav(chooser.getResult().getNonexistentChildFile(name, {}, false),
                                        from, to, false, false, settings, {}, delivery, realtime);
                });
            return;
        }
        const juce::String extension = settings.extension();
        // REQ-24: a naming pattern of your own is offered as the file name.
        const auto& naming = controller.document().fileNaming;
        const auto offered = naming.exportName == alien::FileNaming{}.exportName ? juce::File{}
            : (controller.currentFile().existsAsFile() ? controller.currentFile().getParentDirectory()
                                                       : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory))
                  .getChildFile(alien::file_naming::fileName(naming.exportName, "{project}", exportNamingValues()) + extension);
        exportFileChooser = std::make_unique<juce::FileChooser>("Export song as " + settings.describe(), offered, "*" + extension);
        exportFileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, from, to, settings, delivery, extension, realtime](const juce::FileChooser& chooser) {
                if (safe && chooser.getResult() != juce::File{})
                    safe->exportWav(chooser.getResult().withFileExtension(extension), from, to, false, false, settings, {}, delivery, realtime);
            });
    }
    void chooseMidiSongExport(std::int64_t from = 0, std::int64_t to = -1) {
        if (exportCancellation || projectBusy || controller.isBusy() || controller.isRecording()) return;
        if (!alien::midi_export::songHasExportableMidi(controller.document(), from, to)) {
            const juce::String msg = "No MIDI notes or controller points in the selected Song range.";
            timelineView.setStatus(msg);
            statusBar.setProjectStatus(msg, msg);
            return;
        }
        const auto current = controller.currentFile();
        auto stem = current != juce::File{}
            ? juce::File::createLegalFileName(current.getFileNameWithoutExtension()).trim()
            : juce::String("Alien Studio Song");
        if (stem.isEmpty()) stem = "Alien Studio Song";
        const auto parent = current != juce::File{} && current.getParentDirectory().isDirectory()
            ? current.getParentDirectory() : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        exportFileChooser = std::make_unique<juce::FileChooser>("Export Song as Standard MIDI (.mid)",
            parent.getChildFile(stem + ".mid"), "*.mid");
        juce::Component::SafePointer<MainComponent> safe(this);
        exportFileChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                       | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, from, to, stem](const juce::FileChooser& chooser) {
                if (safe == nullptr || chooser.getResult() == juce::File{}) return;
                const auto target = alien::midi_export::ensureMidiExtension(chooser.getResult());
                alien::midi_export::SongExportOptions opts;
                opts.fromTick = from;
                opts.toTick = to;
                opts.sequenceName = stem;
                const auto result = alien::midi_export::exportSongToFile(target, safe->controller.document(), opts);
                const auto msg = alien::midi_export::describeExport(result, target);
                safe->timelineView.setStatus(msg);
                safe->statusBar.setProjectStatus(msg, result.ok ? target.getFullPathName() : result.error);
            });
    }
    void startTrackFreeze(int track) {
        if(exportCancellation || projectBusy || controller.isBusy())return;
        const auto refusal=controller.freezeRefusal(track);
        if(refusal.isNotEmpty()){timelineView.setStatus(refusal);return;}
        snapshotPlugins(SnapshotReason::always,true);
        const auto folder=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio/FreezeAudio");
        if(!folder.createDirectory().wasOk()){timelineView.setStatus("Cannot create the freeze audio folder.");return;}
        const auto file=folder.getChildFile("Freeze-"+juce::Uuid().toString()+".wav");
        auto song=controller.captureArrangement();auto assets=controller.document();
        const auto target = alien::freeze_edit::capture(assets, track);
        auto project=std::make_shared<alien::SessionProjectData>(alien::toProjectData(assets));
        alien::WavExportOptions options;options.freezeTrack=track;options.toTick=controller.freezeEndTick(track);
        auto renderEngine=std::make_shared<ToneEngine>();renderEngine->prepare(48000);
        auto renderHost=std::make_shared<alien::PluginHost>(*renderEngine->plugins,hostLogFile());
        std::vector<alien::PluginRackState> racks(static_cast<std::size_t>(assets.trackCount()));
        racks[static_cast<std::size_t>(track)]=assets.tracks[static_cast<std::size_t>(track)].plugins;
        auto errors=renderHost->restore(racks,{},alien::ReturnRacks{},48000);
        errors+=renderHost->restoreRackChannels(controller.rackPlugins(),48000);   // rack instruments played on this track
        std::shared_ptr<alien::ara::Coordinator> renderAra=newAraCoordinator();
        if(errors.isEmpty())errors=decorateAra(*song,*renderHost,*renderAra);
        if(errors.isNotEmpty()){timelineView.setStatus("Freeze stopped: "+errors);return;}
        alien::DrumSamplePointers drums{};
        for(int t=0;t<assets.trackCount();++t)for(int p=0;p<alien::drumPadCount;++p)drums[t][p]=assets.tracks[t].drumAssets[p].get();
        exportCancellation=std::make_shared<std::atomic<bool>>(false);auto cancel=exportCancellation;
        setProjectBusy(true);timelineView.setExporting(true);timelineView.setStatus("Freezing track. Cancel export stops this operation.");
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job=[safe,target,file,song,project,assets,options,drums,cancel,renderEngine,renderHost,renderAra]()mutable{
            juce::String error;
            const bool rendered=alien::exportArrangementWav(file,*project,*song,drums,*cancel,error,renderEngine.get(),options);
            auto result=std::make_shared<alien::AudioClipImportResult>();
            if(rendered && !cancel->load())*result=alien::importSessionAudioClip(file);
            juce::MessageManager::callAsync([safe,target,file,cancel,result,error,engine=std::move(renderEngine),host=std::move(renderHost),ara=std::move(renderAra)]{
                if(!safe){file.deleteFile();return;}
                safe->exportCancellation.reset();safe->setProjectBusy(false);safe->timelineView.setExporting(false);
                // Plugins that failed during the render, and chains past the latency limit (T1-04 D18).
                const auto outcome=alien::PluginHost::freezeOutcome(host->renderReport(),
                    alien::droppedNotesText(engine->droppedRackHits(),engine->droppedTrackMidi()));
                if(!cancel->load() && result->clip && !outcome.install){
                    file.deleteFile();
                    safe->timelineView.setStatus(outcome.status);
                    return;
                }
                alien::command::Result installed;
                if (!cancel->load() && result->clip)
                    installed = alien::command::CommandEngine(safe->controller).execute(
                        alien::command::FreezeTrack{target, file, result->clip});
                if (!installed.changed) {
                    file.deleteFile();
                    safe->timelineView.setStatus(cancel->load()?"Freeze cancelled; original track unchanged."
                        :error.isNotEmpty()?error:result->error.isNotEmpty()?result->error:installed.error.isNotEmpty()?installed.error:"Could not install frozen audio (project changed, scene or memory limit). Original track unchanged.");
                }else{
                    safe->refreshExtraViews();
                    safe->timelineView.setStatus(outcome.status);   // with any dropped-note or latency warning
                }
            });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        audioWorkPool.addJob(std::move(job));
    }

#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
    void chooseAudioForSeparation(const juce::File& source = {}, const juce::File& manifest = {}) {
        if (projectBusy || controller.isBusy() || exportCancellation || stemFileChooser) return;
        const bool chooseSource = source == juce::File{};
        if (chooseSource) stemRange.reset();   // a whole-file separation, not a selected range
        const bool chooseManifest = !chooseSource && manifest == juce::File{};
        const bool chooseFolder = !chooseSource && !chooseManifest;
        const auto* title = chooseSource ? "Choose audio to separate"
            : chooseManifest ? "Choose the stem model JSON manifest" : "Choose where to write the four stems";
        const auto* filter = chooseSource ? "*" : chooseManifest ? "*.json" : "*";
        stemFileChooser = std::make_unique<juce::FileChooser>(title, source.getParentDirectory(), filter);
        juce::Component::SafePointer<MainComponent> safe(this);
        stemFileChooser->launchAsync(juce::FileBrowserComponent::openMode
            | (chooseFolder ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles),
            [safe, source, manifest, chooseSource, chooseManifest](const juce::FileChooser& chooser) {
                const auto selected = chooser.getResult();
                juce::MessageManager::callAsync([safe, source, manifest, selected, chooseSource, chooseManifest] {
                    if (!safe) return;
                    safe->stemFileChooser.reset();
                    if (selected == juce::File{}) { safe->stemRange.reset(); return; }
                    if (chooseSource) safe->chooseAudioForSeparation(selected);
                    else if (chooseManifest) safe->chooseAudioForSeparation(source, selected);
                    else safe->separateAudioFile(source, manifest, selected, std::exchange(safe->stemRange, std::nullopt));
                });
            });
    }

    void separateAudioFile(const juce::File& source, const juce::File& manifest, const juce::File& output,
                           std::optional<alien::stem_import::RangePlan> range = {}) {
        if (projectBusy || controller.isBusy() || exportCancellation) return;
        auto cancel = std::make_shared<std::atomic<bool>>(false);
        exportCancellation = cancel;
        showView(5);
        setProjectBusy(true);
        timelineView.setExporting(true);
        timelineView.setStatus("Separating audio into stems. Click Cancel export to stop.");
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job = [safe, source, manifest, output, cancel, range] {
            const auto done = alien::stem_separation::exportWithOnnxFolder(source, manifest, output, *cancel,
                                                                           range ? std::optional(range->frames) : std::nullopt);
            juce::MessageManager::callAsync([safe, source, range, status = done.status, directory = done.directory] {
                if (!safe) return;
                safe->exportCancellation.reset();
                safe->setProjectBusy(false);
                safe->timelineView.setExporting(false);
                safe->timelineView.setStatus(status);
                if (directory != juce::File{}) safe->offerStemsOnSong(directory, source, range);   // PARITY-35
            });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        audioWorkPool.addJob(std::move(job));
    }
    std::unique_ptr<juce::FileChooser> stemFileChooser;
    std::optional<alien::stem_import::RangePlan> stemRange;   // the part of the file a pending separation covers

    // PARITY-35 part 4: the ruler's "Separate time selection into stems...". The clip is the selected Song audio clip
    // (or the one under the range) that plays its whole file unstretched; only the selected part is separated, and the
    // four stems are offered at the range's start, which is where that part sits on the Song.
    void separateTimeRange(const alien::timeline::Ids& selection, std::int64_t from, std::int64_t to) {
        if (projectBusy || controller.isBusy() || exportCancellation || stemFileChooser) return;
        const auto& d = controller.document();
        const auto ids = selection.empty() ? timelineView.timelineCanvas().clipsOverlapping(from, to) : selection;
        std::vector<std::pair<alien::stem_import::SourceClip, juce::File>> candidates;
        for (const auto& r : d.timeline.regions) {
            if (!alien::timeline::contains(ids, r.id) || r.row < 0 || r.row >= d.trackCount() || r.start >= to || r.end() <= from) continue;
            const auto content = d.placementContent(r);
            if (!content.hasAudio() || content.audioFilePath.isEmpty()) continue;
            const bool aligned = r.offset == 0 && r.audioOffset == 0.0 && r.warp.empty() && !r.pitchShifted() && !content.audioPitch.active();
            if (aligned) candidates.push_back({{r.id, r.start, r.muted, true}, juce::File(content.audioFilePath)});
        }
        if (candidates.empty()) { timelineView.setStatus("Select a Song audio clip that plays its whole file unstretched, then choose the time range."); return; }
        for (const auto& candidate : candidates)
            if (candidate.second != candidates.front().second) { timelineView.setStatus("Select one audio clip: the time range covers clips of different files."); return; }
        const auto& source = candidates.front().second;
        juce::AudioFormatManager formats;
        alien::audio_import::registerFormats(formats);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(source));
        if (!reader) { timelineView.setStatus("The clip's audio file could not be read."); return; }
        const auto map = d.timeline.tempoMap();
        std::optional<alien::stem_import::RangePlan> plan;
        for (const auto& candidate : candidates)
            if (const auto found = alien::stem_import::rangeOf(candidate.first, from, to, map, reader->sampleRate, reader->lengthInSamples);
                found && (!plan || found->tick < plan->tick)) plan = found;
        if (!plan) { timelineView.setStatus("The time range is under half a second of the clip, or outside it."); return; }
        stemRange = plan;
        chooseAudioForSeparation(source);
    }
#endif

    // PARITY-35: after a separation (or a stem folder is chosen), offers to put the four stems on four new Song tracks,
    // all starting at one tick so they stay lined up with each other. When a Song clip plays the separated file from its
    // first sample, unstretched (stem_import::underOriginal), the stems can go under it and that clip is muted;
    // otherwise they go at the Song cursor or the start. The tracks, names and mute are one Undo step; each stem then
    // loads like any Song sample (decoded off the message thread).
    std::vector<alien::stem_import::SourceClip> songClipsPlaying(const juce::File& source) const {
        std::vector<alien::stem_import::SourceClip> clips;
        if (source == juce::File{}) return clips;
        const auto& d = controller.document();
        for (const auto& r : d.timeline.regions) {
            if (r.row < 0 || r.row >= d.trackCount()) continue;
            const auto content = d.placementContent(r);
            if (!content.hasAudio() || content.audioFilePath.isEmpty() || juce::File(content.audioFilePath) != source) continue;
            const bool aligned = r.offset == 0 && r.audioOffset == 0.0 && r.warp.empty() && !r.pitchShifted() && !content.audioPitch.active();
            clips.push_back({r.id, r.start, r.muted, aligned});
        }
        return clips;
    }
    void offerStemsOnSong(const juce::File& directory, const juce::File& source = {}, std::optional<alien::stem_import::RangePlan> range = {}) {
        const auto stems = alien::stem_import::plan(directory);
        if (stems.empty()) return;
        if (range) {   // the stems cover only the selected range, so they go where that range starts
            auto ask = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
                .withTitle("Add the stems to the Song?")
                .withMessage("Create four tracks (Drums, Bass, Other, Vocals) with the stems of the selected range, starting where the range does?")
                .withAssociatedComponent(this).withButton("At the selected range").withButton("Not now");
            juce::Component::SafePointer<MainComponent> safeRange(this);
            juce::AlertWindow::showAsync(ask, [safeRange, stems, tick = range->tick](int result) {
                if (safeRange && result == 1) safeRange->addStemsToSong(stems, alien::stem_import::atTick(tick));
            });
            return;
        }
        const auto playing = songClipsPlaying(source);
        const auto original = alien::stem_import::underOriginal(playing);
        const auto replacing = alien::stem_import::replaceOriginal(playing);
        const auto cursor = timelineView.timelineCanvas().cursorTick();
        std::vector<std::pair<juce::String, alien::stem_import::Placement>> choices;
        if (original) choices.push_back({"Under the original clip", *original});
        if (replacing) choices.push_back({"Replace the original clip", *replacing});
        if (cursor > 0) choices.push_back({"At the cursor", alien::stem_import::atTick(cursor)});
        choices.push_back({"At the start", alien::stem_import::atTick(0)});
        auto options = juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
            .withTitle("Add the stems to the Song?")
            .withMessage(juce::String("Create four tracks (Drums, Bass, Other, Vocals) with every stem starting at the same place?")
                + (original ? "\n\n\"Under the original clip\" lines them up with the Song clip of this file and mutes that clip; \"Replace the original clip\" does the same but takes that clip off the Song (Undo puts it back)." : ""))
            .withAssociatedComponent(this);
        for (const auto& choice : choices) options = options.withButton(choice.first);
        options = options.withButton("Not now");
        juce::Component::SafePointer<MainComponent> safe(this);
        juce::AlertWindow::showAsync(options, [safe, stems, choices](int result) {
            // Buttons are numbered 1, 2, ... in order, except that the last one ("Not now") returns 0.
            if (safe && result >= 1 && result <= static_cast<int>(choices.size()))
                safe->addStemsToSong(stems, choices[static_cast<std::size_t>(result - 1)].second);
        });
    }
    // The same four tracks from a folder of stems made elsewhere (Drums.wav, Bass.wav, Other.wav, Vocals.wav).
    void chooseStemFolder() {
        if (projectBusy || controller.isBusy() || stemFolderChooser) return;
        stemFolderChooser = std::make_unique<juce::FileChooser>("Choose the folder with Drums.wav, Bass.wav, Other.wav and Vocals.wav", juce::File{}, "*");
        juce::Component::SafePointer<MainComponent> safe(this);
        stemFolderChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser) {
                const auto folder = chooser.getResult();
                juce::MessageManager::callAsync([safe, folder] {
                    if (!safe) return;
                    safe->stemFolderChooser.reset();
                    if (folder == juce::File{}) return;
                    if (alien::stem_import::plan(folder).empty()) { safe->timelineView.setStatus("That folder needs Drums.wav, Bass.wav, Other.wav and Vocals.wav."); return; }
                    safe->offerStemsOnSong(folder);
                });
            });
    }
    std::unique_ptr<juce::FileChooser> stemFolderChooser;
    void addStemsToSong(const std::vector<alien::stem_import::Entry>& stems, const alien::stem_import::Placement& placement) {
        if (projectBusy || controller.isBusy()) { timelineView.setStatus("Finish the current operation, then add the stems from the stem folder."); return; }
        using namespace alien::command;
        const int first = controller.document().trackCount();
        std::vector<Command> commands;
        for (std::size_t i = 0; i < stems.size(); ++i) {
            commands.push_back(CreateTrack{});
            commands.push_back(RenameTrack{first + static_cast<int>(i), stems[i].trackName});
        }
        if (!placement.mute.empty()) {
            if (placement.remove) commands.push_back(DeleteSongClips{placement.mute, false});
            else commands.push_back(SetSongClipsMuted{placement.mute, true});
        }
        const auto result = CommandEngine(controller).batch(commands, "Add separated stems");
        if (!result.changed) { timelineView.setStatus(result.error.isNotEmpty() ? result.error : "Could not add the stem tracks."); return; }
        refreshExtraViews();
        for (std::size_t i = 0; i < stems.size(); ++i) importSampleToSong(controller, stems[i].file, first + static_cast<int>(i), placement.tick, true);
        timelineView.setStatus(placement.mute.empty() ? "Added four stem tracks; the audio loads onto them now."
                               : placement.remove ? "Added four stem tracks in place of the original clip; the audio loads onto them now."
                                                      : "Added four stem tracks under the original clip and muted it; the audio loads onto them now.");
    }

    alien::file_naming::Values exportNamingValues() {
        auto v = controller.namingValues();
        if (controller.currentFile() == juce::File{}) v.project = projectName();
        return v;
    }
    // REQ-24: the patterns new files are named by.
    void showFileNaming() {
        if (projectBusy || controller.isBusy() || controller.isRecording()) return;
        auto* window = new juce::AlertWindow("File naming",
            "Wildcards: {project} {date} {time} {bpm}. Takes and loops: {track}; loops: {kind}. Renders: {source}. Stems: {number} {name}.\n"
            "The takes folder is made beside the project; / starts a subfolder.", juce::MessageBoxIconType::NoIcon, this);
        const auto current = controller.document().fileNaming;
        window->addTextEditor("take", current.take, "Take");
        window->addTextEditor("loop", current.loop, "Loop");
        window->addTextEditor("render", current.render, "Rendered clip (before its suffix)");
        window->addTextEditor("export", current.exportName, "Song export");
        window->addTextEditor("stem", current.stem, "Track stem");
        window->addTextEditor("stemsFolder", current.stemsFolder, "Stems folder");
        window->addTextEditor("takesFolder", current.takesFolder, "Takes folder");
        window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Use defaults", 2);
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        const juce::Component::SafePointer<MainComponent> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window](int ok) {
            if (safe == nullptr || ok == 0) return;
            alien::FileNaming n;
            if (ok == 1) {
                n.take = window->getTextEditorContents("take"); n.loop = window->getTextEditorContents("loop");
                n.render = window->getTextEditorContents("render"); n.exportName = window->getTextEditorContents("export");
                n.stem = window->getTextEditorContents("stem"); n.stemsFolder = window->getTextEditorContents("stemsFolder");
                n.takesFolder = window->getTextEditorContents("takesFolder");
            }
            const auto result = alien::command::CommandEngine(safe->controller).execute(alien::command::SetFileNaming{n});
            if (!result.ok) safe->timelineView.setStatus(result.error);
        }), true);
    }
    void chooseStemExport(std::int64_t from, std::int64_t to) {
        if (exportCancellation) { exportCancellation->store(true); return; }
        if (projectBusy || controller.isBusy()) return;
        // PARITY-36: the stems can carry the same compressed copies a Song export offers, made in the same pass.
        auto* window = new juce::AlertWindow("Export stems", "Each stem is a 48 kHz 24-bit WAV. Compressed copies are made from the same render.",
                                             juce::MessageBoxIconType::NoIcon, this);
        window->addComboBox("copies", {"WAV only", "WAV + Ogg", "WAV + MP3", "WAV + Ogg + MP3", "WAV + M4A", "WAV + Ogg + M4A",
                                       "WAV + MP3 + M4A", "WAV + Ogg + MP3 + M4A"}, "Deliverables");
        window->addComboBox("mp3rate", {"320 kbps", "256 kbps", "192 kbps", "128 kbps", "Variable, V0 (best)", "Variable, V2", "Variable, V4"}, "MP3 bit rate");
        window->getComboBoxComponent("copies")->setSelectedItemIndex(0, juce::dontSendNotification);
        window->getComboBoxComponent("mp3rate")->setSelectedItemIndex(0, juce::dontSendNotification);
        window->addButton("Choose destination...", 1, juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MainComponent> safe(this);
        window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, from, to](int result) {
            if (safe == nullptr || result != 1) return;
            alien::SongExportDelivery delivery;
            const int copies = std::max(0, window->getComboBoxComponent("copies")->getSelectedItemIndex());
            delivery.oggCopy = (copies & 1) != 0; delivery.mp3Copy = (copies & 2) != 0; delivery.aacCopy = (copies & 4) != 0;
            const int rateChoice = std::max(0, window->getComboBoxComponent("mp3rate")->getSelectedItemIndex());
            delivery.mp3Kbps = alien::SongExportDelivery::mp3RateChoices[static_cast<std::size_t>(std::min(rateChoice, 3))];
            if (rateChoice >= 4) delivery.mp3Vbr = (rateChoice - 4) * 2;
            if (delivery.usesExternalEncoder()) {
                delivery.ffmpeg = safe->externalExportEncoder.existsAsFile() ? safe->externalExportEncoder : alien::external_export::findFfmpeg();
                if (!delivery.ffmpeg.existsAsFile()) {
                    safe->timelineView.setStatus("MP3 and M4A need FFmpeg. Export a Song once with MP3 or M4A to choose the executable, then export the stems.");
                    return;
                }
            }
            safe->exportFileChooser = std::make_unique<juce::FileChooser>("Choose parent folder for stems", juce::File{}, "*");
            const auto stemsName = alien::file_naming::fileName(safe->controller.document().fileNaming.stemsFolder, "Alien Studio stems", safe->exportNamingValues());
            safe->exportFileChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [safe, from, to, stemsName, delivery](const juce::FileChooser& chooser) {
                    if (safe && chooser.getResult().isDirectory())
                        safe->exportWav(chooser.getResult().getNonexistentChildFile(stemsName, "", false), from, to, true, false, {}, {}, delivery);
                });
        }), true);
    }
    // REQ-25: "Save preview": render the Song's first seconds to a temporary file, then keep them beside the project.
    juce::File pendingPreviewRender;
    void savePreview() {
        if (exportCancellation || projectBusy || controller.isBusy() || controller.isRecording()) return;
        if (controller.currentFile() == juce::File{}) { timelineView.setStatus("Save the project first: its preview is kept beside it."); return; }
        pendingPreviewRender = juce::File::createTempFile(".wav");
        const auto to = static_cast<std::int64_t>(alien::project_preview::seconds * controller.document().bpm / 60.0 * 960.0);
        exportWav(pendingPreviewRender, 0, to);
        if (!exportCancellation) pendingPreviewRender = juce::File{};   // the render did not start
    }
    // After a render: a "Save preview" one becomes the preview; a whole-Song export from the start refreshes it.
    // Returns true when the render was only for the preview.
    bool keepPreview(const juce::File& file, bool ok, const alien::WavExportOptions& options) {
        const auto project = controller.currentFile();
        const bool only = file == pendingPreviewRender;
        const bool wanted = only || (ok && !options.stems && options.fromTick == 0 && options.toTick < 0);
        const bool written = wanted && ok && project != juce::File{}
            && alien::project_preview::writeFromAudio(file, alien::project_preview::fileFor(project));
        if (!only) return false;
        pendingPreviewRender = juce::File{};
        file.deleteFile();
        timelineView.setStatus(written ? "Saved the preview shown in the Open dialog." : "Could not save the preview.");
        return true;
    }
    // `analyse` (T2-03, FINISH-02): the mastering assistant's render. The Song is rendered with Master FX left out, to a
    // temporary file, and what it measures sets a mastering chain on Master FX instead of being reported.
    // PARITY-43: the picture window follows the playhead, or the cursor while stopped.
    void showVideoWindow() {
        if (videoWindow == nullptr) videoWindow = std::make_unique<alien::VideoWindow>();
        videoWindow->setVisible(true);
        videoWindow->toFront(false);
    }
    void tickVideo(std::int64_t playing) {
        if (videoWindow == nullptr || !videoWindow->isVisible()) return;
        const auto& settings = controller.document().scoring;
        const auto tick = playing >= 0 ? playing : timelineView.timelineCanvas().cursorTick();
        const double seconds = controller.songTempo().secondsBetween(0.0, static_cast<double>(tick));
        videoWindow->view.open(settings.videoPath.isEmpty() ? juce::File{} : juce::File(settings.videoPath));
        videoWindow->view.follow(seconds - settings.videoStart,
            juce::String(alien::timecode::label(settings.startFrame + alien::timecode::frameAt(seconds, settings.rate), settings.rate)));
    }
    void chooseVideoExport() {
        if (projectBusy || controller.isBusy()) return;
        const juce::File source(controller.document().scoring.videoPath);
        if (!source.existsAsFile()) { timelineView.setStatus("Relink the video before exporting it."); return; }
        if (!alien::video::supported()) { timelineView.setStatus("Video export needs Windows."); return; }
        videoExportDialog = std::make_unique<juce::FileChooser>("Export video with the mix",
            source.getSiblingFile(source.getFileNameWithoutExtension() + " - mix.mp4"), "*.mp4");
        juce::Component::SafePointer<MainComponent> safe(this);
        videoExportDialog->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                           | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, source](const juce::FileChooser& dialog) {
                auto target = dialog.getResult();
                if (!safe || target == juce::File{}) return;
                target = target.withFileExtension("mp4");
                if (target == source) { safe->timelineView.setStatus("Export to a new file, not over the video itself."); return; }
                safe->exportVideo(source, target);
            });
    }
    // Renders the Song to a temporary mix, then muxes it with the video (finishVideoExport).
    void exportVideo(const juce::File& source, const juce::File& target) {
        if (projectBusy || controller.isBusy()) return;
        const auto mix = juce::File::createTempFile(".wav");
        pendingVideo = PendingVideo{source, target, mix, controller.document().scoring.videoStart};
        exportWav(mix);
        if (!projectBusy) { pendingVideo.reset(); mix.deleteFile(); }   // the render did not start
    }
    void finishVideoExport(bool rendered, const juce::String& error) {
        const auto job = *pendingVideo;
        pendingVideo.reset();
        if (!rendered) { job.mix.deleteFile(); timelineView.setStatus(error.isNotEmpty() ? error : "Video export stopped: the mix could not be rendered."); return; }
        exportCancellation = std::make_shared<std::atomic<bool>>(false);
        auto cancel = exportCancellation;
        setProjectBusy(true); timelineView.setExporting(true);
        timelineView.setStatus("Writing the video. Click Cancel export to stop.");
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> work = [safe, job, cancel]() {
            juce::String problem;
            const auto aligned = juce::File::createTempFile(".wav");
            const juce::TemporaryFile output(job.target);
            double length = 0.0;
            {
                const std::wstring path(job.source.getFullPathName().toWideCharPointer());
                if (const auto opened = alien::video::openFile(path)) length = opened->info().duration;
            }
            bool ok = alien::video::alignMix(job.mix, aligned, job.videoStart, length, problem);
            if (ok) {
                std::string why;
                ok = alien::video::mux(std::wstring(job.source.getFullPathName().toWideCharPointer()),
                    std::wstring(aligned.getFullPathName().toWideCharPointer()),
                    std::wstring(output.getFile().getFullPathName().toWideCharPointer()), *cancel, why);
                if (!ok) problem = juce::String::fromUTF8(why.c_str());
            }
            if (ok && !output.overwriteTargetFileWithTemporary()) { ok = false; problem = "Could not replace " + job.target.getFullPathName(); }
            aligned.deleteFile();
            job.mix.deleteFile();
            juce::MessageManager::callAsync([safe, ok, problem, target = job.target] {
                if (!safe) return;
                safe->exportCancellation.reset(); safe->setProjectBusy(false); safe->timelineView.setExporting(false);
                safe->timelineView.setStatus(ok ? "Exported " + target.getFullPathName() : problem);
            });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        audioWorkPool.addJob(std::move(work));
    }

    void exportWav(juce::File file, std::int64_t from = 0, std::int64_t to = -1, bool stems = false, bool analyse = false,
                   alien::ExportFileSettings fileSettings = {}, std::optional<alien::timeline::Ids> consolidate = {},
                   const alien::SongExportDelivery& delivery = {}, bool realtime = false) {
        if (projectBusy || controller.isBusy()) return;
        if (realtime) { exportWavRealtime(std::move(file), from, to, fileSettings, delivery); return; }
        snapshotPlugins();
        auto song = controller.captureArrangement();
        const auto scope = controller.document().identityScope;
        if (consolidate) {
            std::erase_if(song->timeline.regions, [&](const auto& region) {
                return region.start >= to || (!consolidate->empty() && !alien::timeline::contains(*consolidate, region.id));
            });
            bool hasMaterial = false;
            for (auto& region : song->timeline.regions) {
                region.group = 0; // the render can contain only part of a group
                if (region.muted) continue;
                if (!region.isPattern() && controller.document().placementContent(region).audioOffline()) {
                    timelineView.setStatus("Relink offline source audio before consolidating the selection.");
                    return;
                }
                hasMaterial |= region.end() > from;
            }
            if (!hasMaterial) {
                timelineView.setStatus("The time selection has no unmuted Song clips.");
                return;
            }
        }
        alien::WavExportOptions options;
        options.fromTick = from; options.toTick = to; options.stems = stems;
        options.consolidate = consolidate.has_value();
        options.projectName = exportNamingValues().project;
        if (!stems && !analyse) options.file = fileSettings;
        if (!stems && !analyse && !consolidate) options.delivery = delivery;
        if (stems) {   // PARITY-36: only the compressed copies apply to stems
            options.delivery.oggCopy = delivery.oggCopy; options.delivery.mp3Copy = delivery.mp3Copy; options.delivery.aacCopy = delivery.aacCopy;
            options.delivery.mp3Kbps = delivery.mp3Kbps; options.delivery.mp3Vbr = delivery.mp3Vbr; options.delivery.ffmpeg = delivery.ffmpeg;
        }
        auto keepAlive = std::make_shared<std::vector<std::shared_ptr<const alien::SessionAudioClip>>>();
        options.rackClips = controller.rackClipsForExport(*keepAlive);
        auto project = std::make_shared<alien::SessionProjectData>(alien::toProjectData(controller.document()));
        // P0-04: a Song file is rendered at its own rate, its plugins prepared at it; stems and the analysis stay at 48 kHz.
        const double renderRate = stems || analyse ? 48000.0 : static_cast<double>(options.file.sampleRate);
        auto renderEngine = std::make_shared<ToneEngine>();
        renderEngine->prepare(renderRate);
        // Kept until the export ends: a plugin that fails during the render is reported through it.
        auto renderHost = std::make_shared<alien::PluginHost>(*renderEngine->plugins, hostLogFile());
        auto exportRacks=pluginStates();
        for(std::size_t t=0;t<exportRacks.size();++t)if(controller.isTrackFrozen(static_cast<int>(t)))exportRacks[t]={};
        const bool withMaster = !stems && !analyse && !consolidate;
        options.masterEffects = withMaster;
        std::shared_ptr<alien::ara::Coordinator> renderAra = newAraCoordinator();
        { auto errors=renderHost->restore(exportRacks,withMaster ? controller.document().masterPlugins : alien::PluginRackState{},controller.returnRacks(),controller.busRacks(),renderRate);
          errors+=renderHost->restoreRackChannels(controller.rackPlugins(),renderRate);
          for (const auto& [rack, state] : documentRacks())   // the render's plugins follow the macros too
              if (withMaster || rack != alien::PluginRuntime::masterIndex) renderHost->applyMacros(rack, state);

          if(errors.isEmpty()) errors = decorateAra(*song, *renderHost, *renderAra);
          if(errors.isNotEmpty()){ timelineView.setStatus((consolidate ? "Consolidation stopped. " : analyse ? "Analysis stopped: " : "Export stopped: ") + errors);return; } }
        auto assets = controller.document();
        alien::DrumSamplePointers drums{};
        for (int t = 0; t < assets.trackCount(); ++t) for (int p = 0; p < alien::drumPadCount; ++p) drums[t][p] = assets.tracks[t].drumAssets[p].get();
        exportCancellation = std::make_shared<std::atomic<bool>>(false); auto cancel = exportCancellation;
        setProjectBusy(true); timelineView.setExporting(true);
        timelineView.setStatus(consolidate ? "Consolidating Song selection. Click Cancel export to stop."
                               : analyse ? "Listening to the mix before Master FX. Click Cancel export to stop."
                               : stems ? "Exporting stems. Click Cancel export to stop."
                               : "Exporting " + (delivery.hasCopies() ? delivery.formats(fileSettings) : fileSettings.describe())
                                    + (delivery.mono ? " mono" : "") + ". Click Cancel export to stop.");
        juce::Component::SafePointer<MainComponent> safe(this);
        // The engine and host are handed to the message thread when the render ends, so the plugins are destroyed there (plugins expect that).
        std::function<juce::ThreadPoolJob::JobStatus()> job = [safe, file, song, project, assets, drums, cancel, renderEngine, renderHost, renderAra, options, keepAlive, analyse, scope]() mutable {
            juce::String error;
            std::optional<alien::MasterExportLevels> levels;
            bool ok = false;
            alien::AudioClipImportResult bounced;
            try {
                ok = alien::exportArrangementWav(file, *project, *song, drums, *cancel, error, renderEngine.get(), options,
                                                options.consolidate ? nullptr : &levels);
                if (options.consolidate && ok && !cancel->load()) bounced = alien::importSessionAudioClip(file);
            } catch (const std::exception& e) {
                ok = false;
                error = "Could not finish rendering the Song. " + juce::String(e.what());
            }
            if (analyse) file.deleteFile();   // only its measurements were wanted
            juce::MessageManager::callAsync([safe, file, ok, error, levels, analyse, options, scope, cancel, bounced = std::move(bounced),
                                             engine = std::move(renderEngine), host = std::move(renderHost)] {
                if (options.consolidate) {
                    if (safe) safe->finishConsolidation(file, options, scope, cancel->load(), bounced, error, *engine, *host);
                    else file.deleteFile();
                    return;
                }
                // Reports from plugins that failed while rendering are only collected here, on the message thread.
                juce::String pluginFailures; host->onProblem = [&pluginFailures](const juce::String& text) { pluginFailures = text; };
                host->poll();
                if (!safe) return;
                safe->exportCancellation.reset(); safe->setProjectBusy(false); safe->timelineView.setExporting(false);
                if (analyse) { safe->finishMasteringAnalysis(ok, error, levels, pluginFailures); return; }
                if (safe->pendingVideo && safe->pendingVideo->mix == file) {   // PARITY-43
                    safe->finishVideoExport(ok && pluginFailures.isEmpty() && !cancel->load(), !ok ? error : pluginFailures);
                    return;
                }
                if (safe->keepPreview(file, ok && pluginFailures.isEmpty(), options)) return;
                juce::String summary = exportSummary(levels ? &*levels : nullptr, options, file);
                // Channel Rack hits and track MIDI the render had no room for (T1-04 D10, D11): the file is missing them.
                if (const auto dropped = alien::droppedNotesText(engine->droppedRackHits(), engine->droppedTrackMidi()); ok && dropped.isNotEmpty())
                    summary += "  |  WARNING: " + dropped + "; the file is missing them";
                // A chain past the latency limit plays late in the file too (D13). (A shortfall already failed the export.)
                if (juce::String late; ok && (host->latencyProblems(late), late.isNotEmpty()))
                    summary += "  |  WARNING: " + late.trim().replace("\n", " ");
                safe->timelineView.setStatus(!ok ? error
                    : pluginFailures.isEmpty() ? summary
                    : "Exported " + file.getFullPathName() + " WITH PLUGIN FAILURES. The file is missing the sound of the plugin(s) that failed, so do not use it as a final mix:\n" + pluginFailures);
            });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        audioWorkPool.addJob(std::move(job));
    }

    // The status line a finished Song export shows: where it went, with the mix's levels when they were measured.
    static juce::String exportSummary(const alien::MasterExportLevels* levels, const alien::WavExportOptions& options, const juce::File& file) {
        juce::String summary = options.delivery.hasCopies()
            ? "Exported " + options.delivery.formats(options.file) + " to " + file.getFullPathName()
            : "Exported " + file.getFullPathName();
        if (levels) {
            const auto dbfs = [](double amplitude) {
                return amplitude > 0 ? juce::String(20 * std::log10(amplitude), 1) : juce::String("-inf");
            };
            const auto loudness = levels->integratedLufs
                ? juce::String(*levels->integratedLufs, 1) + " LUFS" : juce::String("unavailable");
            summary = "Integrated " + loudness + "  |  True peak " + dbfs(levels->truePeak)
                + " dBTP  |  Sample peak " + dbfs(levels->peak)
                + " dBFS  |  RMS " + dbfs(levels->rms)
                + " dBFS  |  " + summary;
            if (const auto note = options.file.loudnessNote(levels->integratedLufs); note.isNotEmpty())
                summary = note + "  |  " + summary;
        }
        return summary;
    }

    // Real-time export (hardware bounce): the Song plays once through the open audio device, from the range's start, and the
    // mix the engine makes is recorded. Hardware devices (External Instrument, External Audio Effect) only run here. The
    // worker takes the recorded blocks and finishes the file the way an offline export does. Editing and the transport are
    // not the user's until it ends; Cancel export, a device change, or lost audio ends it and leaves any existing file alone.
    void exportWavRealtime(juce::File file, std::int64_t from, std::int64_t to, alien::ExportFileSettings fileSettings,
                           const alien::SongExportDelivery& delivery) {
        auto* device = audio.getCurrentAudioDevice();
        if (device == nullptr) { timelineView.setStatus("A real-time export needs an open audio device. Choose one in Audio settings."); return; }
        if (engine.playing.load() || controller.isRecording() || engine.recording.phase.load() != alien::RecordControls::idle) {
            timelineView.setStatus("Stop playback and recording before a real-time export.");
            return;
        }
        if (engine.arrangementPreparing.load()) { timelineView.setStatus("The Song is still being prepared. Try again in a moment."); return; }
        const double rate = device->getCurrentSampleRate();
        if (std::abs(rate - engine.deviceRate()) > 0.5 || std::abs(rate - static_cast<double>(fileSettings.sampleRate)) > 0.5) {
            timelineView.setStatus("A real-time export is written at the audio device's rate, " + juce::String(rate, 0) + " Hz.");
            return;
        }
        snapshotPlugins();
        const auto original = controller.captureArrangement();
        if (const auto errors = decorateAra(*original, pluginHost, *araCoordinator); errors.isNotEmpty()) {
            timelineView.setStatus("Export stopped: " + errors.trim()); return;
        }
        auto song = std::make_shared<alien::ArrangementPlayback>(*original);
        song->timeline.loopEnabled = false;   // the export plays the Song through once
        const auto songEnd = song->timeline.length();
        const auto start = std::clamp<std::int64_t>(from, 0, songEnd);
        const auto end = to < 0 ? songEnd : std::clamp<std::int64_t>(to, 0, songEnd);
        if (!song->timeline.hasRegions()) { timelineView.setStatus("Add at least one clip or pattern to the Arrangement before exporting."); return; }
        if (end <= start) { timelineView.setStatus("Nothing to export in that range."); return; }
        auto project = std::make_shared<alien::SessionProjectData>(alien::toProjectData(controller.document()));
        alien::WavExportOptions options;
        options.fromTick = start; options.toTick = to; options.file = fileSettings; options.delivery = delivery;
        auto keepAlive = std::make_shared<std::vector<std::shared_ptr<const alien::SessionAudioClip>>>();
        options.rackClips = controller.rackClipsForExport(*keepAlive);
        auto assets = controller.document();
        alien::DrumSamplePointers drums{};
        for (int t = 0; t < assets.trackCount(); ++t) for (int p = 0; p < alien::drumPadCount; ++p) drums[t][p] = assets.tracks[t].drumAssets[p].get();
        realtimeBounce = std::make_shared<alien::RealtimeBounce>(rate);
        auto bounce = realtimeBounce;
        deviceDropouts.store(std::max(0, device->getXRunCount()));   // kept current by updateEngineStatus, which reads the device on this thread
        bounce->dropouts = [this] { return deviceDropouts.load(); };
        options.realtime = bounce.get();
        exportCancellation = std::make_shared<std::atomic<bool>>(false); auto cancel = exportCancellation;
        setProjectBusy(true); timelineView.setExporting(true);
        realtimeExport = true;
        // Set the engine to play the range and hear it. The song is the Arrangement's, with its loop off; it is put back after.
        releaseNotes();
        const auto previousMode = engine.patternMode.load();
        const auto previousCursor = timelineView.timelineCanvas().cursorTick();
        if (!engine.arrangementMailbox.publish(std::shared_ptr<const alien::ArrangementPlayback>(song))) {
            realtimeExport = false; exportCancellation.reset(); setProjectBusy(false); timelineView.setExporting(false);
            timelineView.setStatus("Invalid song data."); return;
        }
        engine.patternMode.store(alien::songMode);
        engine.timelineSeek.store(start);
        engine.timelineEnd.store(end < songEnd ? end : -1);
        engine.bounce.store(&bounce->queue);
        engine.playing.store(true);
        timelineView.setStatus("Exporting " + (delivery.hasCopies() ? delivery.formats(fileSettings) : fileSettings.describe())
            + (delivery.mono ? " mono" : "") + " in real time: the Song is playing through the audio device. Click Cancel export to stop.");
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job = [safe, live = &engine, file, song, project, assets, drums, cancel, options, keepAlive, bounce]() mutable {
            juce::String error;
            std::optional<alien::MasterExportLevels> levels;
            bool ok = false;
            try {   // the engine is this window's own; closing the window waits for this job first
                ok = alien::exportArrangementWav(file, *project, *song, drums, *cancel, error, live, options, &levels);
            } catch (const std::exception& e) {
                ok = false;
                error = "Could not finish recording the Song. " + juce::String(e.what());
            }
            juce::MessageManager::callAsync([safe, file, ok, error, levels, options] {
                if (safe) safe->finishRealtimeExport(file, ok, error, levels, options);
            });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        realtimeRestore = {original, previousMode, previousCursor};
        audioWorkPool.addJob(std::move(job));
    }

    // Back on the message thread: stop the transport and the recording, hand the Arrangement back, and say what happened.
    void finishRealtimeExport(const juce::File& file, bool ok, const juce::String& error,
                              const std::optional<alien::MasterExportLevels>& levels, const alien::WavExportOptions& options) {
        engine.playing.store(false);
        engine.bounce.store(nullptr);
        engine.timelineEnd.store(-1);
        if (realtimeRestore.song) engine.arrangementMailbox.publish(realtimeRestore.song);
        engine.patternMode.store(realtimeRestore.mode);
        engine.timelineSeek.store(realtimeRestore.cursor);
        releaseNotes();
        realtimeRestore = {};
        realtimeExport = false;
        exportCancellation.reset(); setProjectBusy(false); timelineView.setExporting(false);
        pluginHost.poll();
        keepPreview(file, ok, options);
        timelineView.setStatus(ok ? exportSummary(levels ? &*levels : nullptr, options, file) : error);
    }
    struct RealtimeRestore {
        std::shared_ptr<const alien::ArrangementPlayback> song;
        int mode{};
        std::int64_t cursor{};
    } realtimeRestore;

    void finishConsolidation(const juce::File& file, const alien::WavExportOptions& options, decltype(alien::ProjectDocument::identityScope) scope,
                             bool cancelled, const alien::AudioClipImportResult& bounced, juce::String error,
                             const ToneEngine& renderEngine, alien::PluginHost& host) {
        exportCancellation.reset();
        setProjectBusy(false);
        timelineView.setExporting(false);
        const auto report = alien::PluginHost::freezeOutcome(host.renderReport(),
            alien::droppedNotesText(renderEngine.droppedRackHits(), renderEngine.droppedTrackMidi()));
        if (cancelled) error = "Consolidation cancelled.";
        else if (error.isEmpty() && !bounced.clip) error = bounced.error;
        else if (error.isEmpty() && !report.install) error = report.status;
        if (error.isEmpty() && scope != controller.document().identityScope)
            error = "The project changed during consolidation.";
        if (error.isEmpty() && bounced.clip) {
            const int track = controller.document().trackCount();
            using namespace alien::command;
            const auto result = CommandEngine(controller).batch({
                CreateTrack{}, RenameTrack{track, "Consolidated"}, SetTrackMute{track, true},
                ImportSongAudio{{track, options.fromTick, file, bounced.clip, true, options.toTick - options.fromTick,
                                 1.0 / ToneEngine::audioClipLevel}},
            }, "Consolidate Song selection");
            if (result.changed) {
                refreshExtraViews();
                auto& canvas = timelineView.timelineCanvas();
                const auto& regions = controller.timeline().regions;
                const auto placed = std::find_if(regions.begin(), regions.end(), [track](const auto& region) { return region.row == track; });
                if (placed != regions.end()) canvas.setSelection({placed->id});
                canvas.setFocusRow(track);
                canvas.scrollRowIntoView(track);
                timelineView.setStatus("Consolidated to a new muted track. Unmute and solo it to audition.");
                return;
            }
            error = result.error;
        }
        file.deleteFile();
        timelineView.setStatus(error.isNotEmpty() ? error : "Could not add the consolidated audio.");
    }

    static juce::File pluginListFile() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Alien Studio/Plugins.xml");
    }
    // A Session track's index, maxSessionTracks for the master, or a return's or bus's rack index (PluginRuntime::returnIndex, busIndex).

    int pluginTarget() const {
        const int t=pluginPanel.destination();
        // A deleted bus is no longer a destination: fall back to the master.
        if(alien::PluginRuntime::isBus(t) && !controller.document().buses[static_cast<std::size_t>(t-alien::PluginRuntime::busBase)].used)return alien::maxSessionTracks;
        // So is a removed return.
        if(alien::PluginRuntime::isReturn(t) && !controller.document().returns[static_cast<std::size_t>(t-alien::PluginRuntime::returnBase)].used)return alien::maxSessionTracks;
        return t>=alien::maxSessionTracks && t<alien::PluginRuntime::rackCount ? t : juce::jlimit(0,controller.document().trackCount()-1,t);

    }
    // The scanned hosted instruments, in the order the Channel Rack lists them.
    std::vector<juce::PluginDescription> rackInstrumentChoices() const {
        std::vector<juce::PluginDescription> choices;
        for (const auto& d : knownPlugins.getTypes())
            if (d.isInstrument && alien::isHostedPluginFormat(d.pluginFormatName)) choices.push_back(d);
        return choices;
    }
    static std::unique_ptr<alien::ara::Coordinator> newAraCoordinator() {
        return std::make_unique<alien::ara::Coordinator>(juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("AlienStudio-ara-" + juce::Uuid().toString()));
    }
    // PARITY-38: gives the ARA inserts loaded in `host` their part of `song`; the engine then leaves those regions to
    // them. Returns why a plug-in could not take its part.
    juce::String decorateAra(alien::ArrangementPlayback& song, alien::PluginHost& host, alien::ara::Coordinator& shared) {
        std::vector<alien::ara::Coordinator::Insert> inserts;
        for (const auto& insert : host.araInserts())
            if (!controller.isTrackFrozen(insert.track)) inserts.push_back({insert.track, insert.plugin});
        const auto& tracks = controller.document().tracks;
        juce::String errors;
        shared.apply(song, inserts, [&](int row) {
            return row >= 0 && row < static_cast<int>(tracks.size()) ? tracks[static_cast<std::size_t>(row)].name.toStdString() : std::string();
        }, errors);
        return errors;
    }
    std::vector<alien::PluginRackState> pluginStates() const {
        std::vector<alien::PluginRackState> states;
        for (const auto& t:controller.document().tracks) states.push_back(t.plugins);
        return states;
    }
    void refreshPlugins() {
        juce::StringArray names; for(const auto& t:controller.document().tracks) names.add(t.name);
        // The rack channels with a plugin instrument; a chosen one follows its instrument when channels move, and
        // the destination falls back to the synth when the instrument is gone.
        const auto& rack=controller.document().channelRack;
        std::vector<std::pair<int,juce::String>> rackChannels;
        for(int c=0;c<rack.channelCount;++c)
            if(rack.channels[static_cast<std::size_t>(c)].plugin) rackChannels.push_back({c,juce::String(rack.info[static_cast<std::size_t>(c)].name)});
        const int liveRack=rack.channelWithPlugin(liveRackInstance);
        if(liveRack<0) liveRackInstance=0;
        if(engine.liveRackChannel.exchange(liveRack)!=liveRack) releaseNotes();
        pluginPanel.refreshLiveInput(names,engine.liveDrumTrack.load(),rackChannels,liveRack);
        drumPanel.setLiveInput(engine.liveDrumTrack.load());
        const auto& d=controller.document();
        std::array<juce::String,alien::maxBuses> busNames;
        for(std::size_t b=0;b<busNames.size();++b)if(d.buses[b].used)busNames[b]=d.buses[b].name;
        std::array<juce::String,alien::maxReturns> returnNames;
        for(std::size_t r=0;r<returnNames.size();++r)if(d.returns[r].used)returnNames[r]=d.returns[r].name;
        const int t=pluginTarget();
        pluginPanel.refresh(names,alien::PluginRuntime::isBus(t)?d.buses[static_cast<std::size_t>(t-alien::PluginRuntime::busBase)].plugins
                                  :alien::PluginRuntime::isReturn(t)?d.returns[static_cast<std::size_t>(t-alien::PluginRuntime::returnBase)].plugins
                                  :t==alien::maxSessionTracks?d.masterPlugins:d.tracks[static_cast<std::size_t>(t)].plugins,knownPlugins,busNames,returnNames);
        refreshFxDock();
        refreshLibrary();
    }
    int fxDockTarget() const {
        const auto& d = controller.document();
        const int requested = fxDock.requestedDestination();
        if (requested == alien::PluginRuntime::masterIndex) return requested;
        if (alien::PluginRuntime::isBus(requested) && d.buses[requested - alien::PluginRuntime::busBase].used) return requested;
        if (alien::PluginRuntime::isReturn(requested) && d.returns[requested - alien::PluginRuntime::returnBase].used) return requested;
        return d.selectedTrack;
    }
    const alien::PluginRackState* rackFor(int destination) const {
        const auto [stage, rack] = rackAddress(destination);
        return alien::sidechain_edit::rackOf(controller.document(), stage, rack);
    }
    alien::TrackId fxRackIdentity(int destination) const {
        const auto [stage, rack] = rackAddress(destination);
        const auto role = stage == alien::RackStage::track ? alien::TrackRole::session
            : stage == alien::RackStage::bus ? alien::TrackRole::bus
            : stage == alien::RackStage::returnTrack ? alien::TrackRole::returnTrack : alien::TrackRole::master;
        return controller.document().trackId(role, rack);
    }
    bool isCurrentFxDock(int destination) const {
        return workspace.isFxDockVisible() && destination == fxDock.displayedDestination()
            && destination == fxDockTarget() && fxDockScope == controller.document().identityScope
            && fxDockIdentity == fxRackIdentity(destination);
    }
    bool fxDockCanEdit(int destination) const {
        return !projectBusy && !controller.isBusy()
            && !controller.isTrackFrozen(destination);
    }
    void refreshFxDock() {
        if (!workspace.isFxDockVisible()) return;
        const auto& d = controller.document();
        std::vector<alien::FxDock::Destination> destinations{{-1, "Selected track: " + d.tracks[d.selectedTrack].name},
            {alien::PluginRuntime::masterIndex, "Master FX"}};
        for (int r = 0; r < alien::maxReturns; ++r) if (d.returns[r].used)
            destinations.push_back({alien::PluginRuntime::returnIndex(r), d.returns[r].name + " FX"});
        for (int b = 0; b < alien::maxBuses; ++b) if (d.buses[b].used)
            destinations.push_back({alien::PluginRuntime::busIndex(b), d.buses[b].name + " FX"});
        fxDock.setDestinations(destinations);
        const int destination = fxDockTarget();
        const auto* rack = rackFor(destination);
        if (!rack) return;
        fxDockScope = d.identityScope;
        fxDockIdentity = fxRackIdentity(destination);
        fxDockEditable = fxDockCanEdit(destination);
        const bool parallel = rack->parallel.active();
        std::vector<alien::FxDock::Effect> cards;
        cards.reserve(rack->effects.size());
        for (std::size_t i = 0; i < rack->effects.size(); ++i) {
            const auto& effect = rack->effects[i];
            alien::FxDock::Effect card;
            card.slot = static_cast<int>(i);
            card.instance = effect.instanceId;
            card.name = alien::pluginDisplayName(effect);
            card.health = pluginHost.health(destination, alien::fxSlotCode(card.slot));
            card.bypass = effect.bypass;
            card.wet = effect.wet;
            card.editable = fxDockEditable;
            const auto sameChain = [&](const alien::PluginState& other) { return !parallel || other.chain == effect.chain; };
            card.canMoveEarlier = std::any_of(rack->effects.begin(), rack->effects.begin() + card.slot, sameChain);
            card.canMoveLater = std::any_of(rack->effects.begin() + card.slot + 1, rack->effects.end(), sameChain);
            juce::PluginDescription description;
            const auto xml = juce::parseXML(effect.descriptionXml);
            const bool stock = xml && description.loadFromXml(*xml) && alien::stock::isStock(description);
            card.detail = (parallel ? "Chain " + juce::String::charToString(static_cast<juce::juce_wchar>('A' + effect.chain)) + " / " : juce::String{})
                + (stock ? juce::String("Alien Studio FX") : description.pluginFormatName.isNotEmpty() ? description.pluginFormatName : juce::String("Audio FX"));
            if (stock && card.health.isEmpty() && card.instance != 0) {
                const auto choices = pluginHost.parameterChoices(destination, card.instance, card.parameters.size());
                for (std::size_t p = 0; p < choices.size(); ++p) {
                    const auto& choice = choices[p];
                    auto& parameter = card.parameters[p];
                    parameter.id = juce::String(choice.target.parameterId);
                    parameter.name = choice.parameter;
                    if (const auto reading = pluginHost.parameterReading(choice.target)) {
                        parameter.value = reading->value; parameter.text = reading->text; parameter.enabled = true;
                    }
                }
            }
            cards.push_back(std::move(card));
        }
        if (parallel) std::stable_sort(cards.begin(), cards.end(), [&](const auto& a, const auto& b) {
            return rack->effects[a.slot].chain < rack->effects[b.slot].chain;
        });
        const auto count = juce::String(static_cast<int>(cards.size())) + (cards.size() == 1 ? " effect" : " effects");
        fxDock.setRack(destination, cards, fxDockEditable, parallel
            ? count + " / " + juce::String(rack->parallel.chains) + " parallel chains" : count + " / Series");
    }
    void fxDockAction(int destination, int slot, std::uint64_t instance, alien::FxDock::Action action) {
        if (!isCurrentFxDock(destination) || !fxDockCanEdit(destination)) return;
        const auto* state = rackFor(destination);
        if (!state || slot < 0 || slot >= static_cast<int>(state->effects.size()) || state->effects[slot].instanceId != instance) return;
        using Action = alien::FxDock::Action;
        if (action == Action::open) {
            const auto problem = pluginHost.openEditor(destination, alien::fxSlotCode(slot));
            if (problem.isNotEmpty()) { refreshFxDock(); fxDock.setStatus(problem); }
            return;
        }
        const auto [stage, rack] = rackAddress(destination);
        if (action == Action::earlier || action == Action::later) {
            const int step = action == Action::earlier ? -1 : 1;
            const auto& effects = state->effects;
            for (int next = slot + step; next >= 0 && next < static_cast<int>(effects.size()); next += step) {
                if (!state->parallel.active() || effects[next].chain == effects[slot].chain) {
                    runPluginCommand(alien::command::MoveDevice{stage, rack, slot, next});
                    return;
                }
            }
            return;
        }
        const int op = action == Action::bypass ? 1 : 2;
        if (const auto edit = alien::command::pluginPanelCommand(controller.document(), stage, rack, op, slot))
            runPluginCommand(*edit);
    }
    void addFxFromDock(juce::Component& anchor) {
        const int destination = fxDockTarget();
        if (!isCurrentFxDock(destination) || !fxDockCanEdit(destination)) return;
        const auto scope = fxDockScope;
        const auto identity = fxDockIdentity;
        juce::PopupMenu menu, stockMenu, pluginMenu;
        std::vector<juce::PluginDescription> descriptions;
        for (const auto& entry : alien::PluginBrowser::entriesFor(knownPlugins, pluginPanel.isBlocked)) {
            if (entry.instrument) continue;
            if (const auto description = browserChoice(entry.choice)) {
                descriptions.push_back(*description);
                (entry.stock ? stockMenu : pluginMenu).addItem(static_cast<int>(descriptions.size()), entry.name, !entry.blocked);
            }
        }
        menu.addSubMenu("Alien Studio effects", stockMenu);
        menu.addSubMenu("Installed plug-ins", pluginMenu, pluginMenu.getNumItems() > 0);
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor),
            [safe, destination, scope, identity, descriptions = std::move(descriptions)](int id) {
                if (!safe || id <= 0 || id > static_cast<int>(descriptions.size())
                    || !safe->isCurrentFxDock(destination) || !safe->fxDockCanEdit(destination)
                    || safe->fxDockScope != scope || safe->fxDockIdentity != identity) return;
                const auto* rack = safe->rackFor(destination);
                if (!rack) return;
                const auto [stage, address] = rackAddress(destination);
                safe->runPluginCommand(alien::command::InsertDevice{stage, address, static_cast<int>(rack->effects.size()),
                    alien::PluginState{descriptions[static_cast<std::size_t>(id - 1)].createXml()->toString(), {}, false}});
            });
    }
    double deviceRate() const { auto* device=audio.getCurrentAudioDevice(); return device?device->getCurrentSampleRate():44100.0; }
    // Why plugin state is being copied into the document. Reading it means
    // detaching the audio callback, which stops every Session clip and restarts
    // an Arrangement, so it is only done when it can matter.
    enum class SnapshotReason {
        save,       // Save / export: capture whenever stopped; while playing only if something was edited
        whenEdited, // Undo, redo, structure edits: capture only if a plugin was edited
        autosave,   // Unattended: never interrupt playback; the next quiet minute catches up
        always      // Immediately before rebuilding racks from the document, which detaches audio anyway
    };
    bool pluginsAssigned() const {
        const auto& d = controller.document();
        bool assigned = !d.masterPlugins.effects.empty();
        for (const auto& r : d.returns) assigned = assigned || !r.plugins.effects.empty();
        for (const auto& b : d.buses) assigned = assigned || !b.plugins.effects.empty();

        for (const auto& t : d.tracks) assigned = assigned || !t.plugins.instrument.descriptionXml.isEmpty() || !t.plugins.effects.empty() || !t.plugins.layers.empty() || !t.plugins.padInserts.empty();
        for (int c = 0; c < d.channelRack.channelCount; ++c) assigned = assigned || d.channelRack.info[static_cast<std::size_t>(c)].hasPlugin();
        return assigned;
    }
    void snapshotPlugins(SnapshotReason reason = SnapshotReason::save, bool closeEditors=false) {
        if (!pluginsAssigned()) { pluginHost.changed.store(false); return; }
        // Native parameters may have changed since the most recent timer tick.
        if (reason != SnapshotReason::always) {
            const bool edited = pluginHost.changed.load() || controller.pluginStateDirty();
            if (!edited && (reason != SnapshotReason::save || engine.playing.load())) return;
            if (reason == SnapshotReason::autosave && engine.playing.load()) return;
        }
        pluginHost.changed.store(false);
        auto tracks=pluginStates(); auto master=controller.document().masterPlugins; auto returns=controller.returnRacks(); auto buses=controller.busRacks();
        const auto position=engine.timelinePosition.load();const bool playing=engine.playing.load();
        audio.removeAudioCallback(&engine);
        if(closeEditors)pluginHost.closeEditorWindows();
        pluginHost.snapshot(tracks,master,returns,buses);
        const auto rackStates=pluginHost.rackChannelStates();

        for(std::size_t t=0;t<tracks.size();++t)if(controller.isTrackFrozen(static_cast<int>(t)))tracks[t]=controller.document().tracks[t].plugins;
        audio.addAudioCallback(&engine);
        if(closeEditors && position>=0){engine.timelineSeek.store(position);engine.playing.store(playing);}
        controller.setRackPluginStates(rackStates);   // before the commit below, which then includes them
        controller.setPluginRacks(tracks,master,returns,buses);
        loadedRacks = tracks; loadedMaster = master; loadedReturns = returns; loadedBuses = controller.busRacks();
    }
    // Which rack channel holds which plugin instrument (description and identity; not its changing state).
    std::vector<std::pair<juce::String,std::uint64_t>> rackPluginIdentities() const {
        std::vector<std::pair<juce::String,std::uint64_t>> ids;
        for (const auto& p : controller.rackPlugins()) ids.emplace_back(p.descriptionXml, p.instanceId);
        return ids;
    }

    // Racks differ only if a plugin is present on one side and not the other, or
    // its saved state or bypass flag differs. Tracks past the end count as empty.
    static bool sameRacks(const std::vector<alien::PluginRackState>& a, const alien::PluginRackState& masterA,
                          const std::vector<alien::PluginRackState>& b, const alien::PluginRackState& masterB) {
        if (masterA.devicesForReload() != masterB.devicesForReload()) return false;
        const alien::PluginRackState empty;
        for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i)
            if ((i < a.size() ? a[i] : empty).devicesForReload() != (i < b.size() ? b[i] : empty).devicesForReload()) return false;
        return true;
    }
    // Macros (RACK-01) are not plugins to load: a change to one sets the mapped parameters instead of reloading.
    template <std::size_t N>
    static bool sameDevices(const std::array<alien::PluginRackState, N>& a, const std::array<alien::PluginRackState, N>& b) {
        for (std::size_t i = 0; i < N; ++i) if (a[i].devicesForReload() != b[i].devicesForReload()) return false;
        return true;
    }
    // Every rack the plugin host runs, by its rack number, from the document.
    std::vector<std::pair<int, alien::PluginRackState>> documentRacks() const {
        std::vector<std::pair<int, alien::PluginRackState>> racks;
        const auto& d = controller.document();
        for (int t = 0; t < d.trackCount(); ++t) if (!controller.isTrackFrozen(t)) racks.push_back({t, d.tracks[static_cast<std::size_t>(t)].plugins});
        racks.push_back({alien::PluginRuntime::masterIndex, d.masterPlugins});
        const auto returns = controller.returnRacks(); const auto buses = controller.busRacks();
        for (int r = 0; r < alien::maxReturns; ++r) racks.push_back({alien::PluginRuntime::returnIndex(r), returns[static_cast<std::size_t>(r)]});
        for (int b = 0; b < alien::maxBuses; ++b) racks.push_back({alien::PluginRuntime::busIndex(b), buses[static_cast<std::size_t>(b)]});
        for (int c = 0; c < d.channelRack.channelCount; ++c)   // REQ-29: the plugin channels' macros
            if (const auto* rack = alien::sidechain_edit::macroRackOf(d, alien::RackStage::channel, c))
                racks.push_back({alien::PluginRuntime::channelBase + c, *rack});
        return racks;
    }
    // Sets the loaded plugins' parameters from the document's macros: every rack after the plugins were loaded again
    // (`all`), otherwise only the racks whose macros changed since they were last applied, so a parameter turned in a
    // plugin's own editor is not pulled back by an unrelated edit.
    std::map<int, alien::RackMacroSet> appliedMacros;
    void applyMacros(bool all) {
        if (all) appliedMacros.clear();
        for (const auto& [rack, state] : documentRacks()) {
            const auto found = appliedMacros.find(rack);
            if (found != appliedMacros.end() && found->second == state.macros) continue;
            pluginHost.applyMacros(rack, state);
            appliedMacros[rack] = state.macros;
        }
    }
    // Rebuilds the plugin instances from the document. Restoring detaches the
    // audio callback, so it is skipped when the loaded racks already match, for
    // example after renaming a track or scene or editing notes. Opening or
    // creating a document passes force=true so plugin state always matches the file.
    // keepRackStates: the rack's channels changed under loaded instruments (moved, removed, duplicated), so what
    // each loaded instrument sounds like now is kept, by identity, before they are loaded again.
    std::vector<alien::InstrumentAuxRoute> instrumentAuxRoutes() const {
        const auto& doc = controller.document();
        std::vector<alien::InstrumentAuxRoute> routes;
        for (int t = 0; t < doc.trackCount(); ++t) {
            const auto input = doc.tracks[static_cast<std::size_t>(t)].settings.auxInput;
            const int source = doc.trackSlot(input.source, alien::TrackRole::session);
            if (source >= 0) routes.push_back({source, input.bus, t});
        }
        return routes;
    }

    void showInstrumentOutputs(juce::Component& button) {
        const int sender = pluginTarget();
        const auto& doc = controller.document();
        if (sender < 0 || sender >= doc.trackCount() || projectBusy || controller.isBusy()) return;
        const auto scope = doc.identityScope;
        const auto sourceId = doc.trackId(alien::TrackRole::session, sender);
        const auto instance = doc.tracks[static_cast<std::size_t>(sender)].plugins.instrument.instanceId;
        const auto* processor = pluginHost.processorAt(sender, -1);
        struct Choice { alien::TrackId destination; int bus{}; };
        std::vector<Choice> choices;
        juce::PopupMenu menu;
        if (processor != nullptr && !controller.isTrackFrozen(sender)) {
            for (int bus = 1; bus < processor->getBusCount(false); ++bus) {
                const auto* output = processor->getBus(false, bus);
                if (output == nullptr || output->getNumberOfChannels() < 1 || output->getNumberOfChannels() > 2) continue;
                juce::PopupMenu destinations;
                for (int t = 0; t < doc.trackCount(); ++t) {
                    if (t == sender || controller.isTrackFrozen(t)) continue;
                    const auto& track = doc.tracks[static_cast<std::size_t>(t)];
                    const bool bound = track.settings.auxInput == alien::InstrumentAuxInput{sourceId, bus};
                    choices.push_back({doc.trackId(alien::TrackRole::session, t), bus});
                    destinations.addItem(static_cast<int>(choices.size()), track.name, !bound, bound);
                }
                menu.addSubMenu("Output " + juce::String(bus + 1) + " - " + output->getName(), destinations,
                                destinations.getNumItems() != 0);
            }
        }
        if (choices.empty()) menu.addItem(20001, "No enabled mono or stereo auxiliary outputs", false);
        juce::PopupMenu disconnect;
        for (int t = 0; t < doc.trackCount(); ++t) {
            const auto& track = doc.tracks[static_cast<std::size_t>(t)];
            if (track.settings.auxInput.source != sourceId) continue;
            choices.push_back({doc.trackId(alien::TrackRole::session, t), 0});
            disconnect.addItem(static_cast<int>(choices.size()), track.name);
        }
        if (disconnect.getNumItems() > 0) menu.addSubMenu("Disconnect", disconnect);
        menu.addSeparator();
        menu.addItem(20000, "Aux tracks play the selected output in place of local audio", false);
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&button),
            [safe, scope, sourceId, instance, choices = std::move(choices)](int id) {
                if (!safe || id <= 0 || id > static_cast<int>(choices.size()) || safe->projectBusy || safe->controller.isBusy()) return;
                const auto& current = safe->controller.document();
                const int source = current.trackSlot(sourceId, alien::TrackRole::session);
                if (current.identityScope != scope || source < 0
                    || current.tracks[static_cast<std::size_t>(source)].plugins.instrument.instanceId != instance) return;
                const auto choice = choices[static_cast<std::size_t>(id - 1)];
                safe->snapshotPlugins(SnapshotReason::always);
                const auto input = choice.bus > 0 ? alien::InstrumentAuxInput{sourceId, choice.bus} : alien::InstrumentAuxInput{};
                if (safe->controller.setInstrumentAuxInput(choice.destination, input)) safe->restorePlugins();
            });
    }

    void restorePlugins(bool force = false, bool keepRackStates = false) {
        const auto states = pluginStates(); const auto master = controller.document().masterPlugins; const auto returns = controller.returnRacks();
        const auto buses = controller.busRacks();
        std::vector<int> frozen;
        for(const auto& track:controller.document().tracks)frozen.push_back(track.settings.freezeScene);
        const auto rackIds = rackPluginIdentities();
        const auto auxRoutes = instrumentAuxRoutes();
        if (!force && auxRoutes == loadedAuxRoutes && frozen==loadedFrozen && sameDevices(returns, loadedReturns) && sameDevices(buses, loadedBuses) && rackIds == loadedRackPlugins
            && sameRacks(states, master, loadedRacks, loadedMaster)) {
            for (const auto& [index, state] : documentRacks()) {
                auto& rack = engine.plugins->racks[static_cast<std::size_t>(index)];
                for (std::size_t i = 0; i < state.effects.size(); ++i)
                    rack.effects[i].wet.set(state.effects[i].wet);
                for (std::size_t layer = 0; layer < state.layers.size(); ++layer)
                    for (std::size_t i = 0; i < state.layers[layer].effects.size(); ++i)
                        rack.layerEffects[layer][i].wet.set(state.layers[layer].effects[i].wet);
            }
            applyMacros(false); refreshPlugins(); return;
        }

        const bool freezeChanged=frozen!=loadedFrozen;
        const auto position=engine.timelinePosition.load();const bool playing=engine.playing.load();
        audio.removeAudioCallback(&engine);
        auto runtimeStates=states;
        for(std::size_t t=0;t<runtimeStates.size();++t)if(controller.isTrackFrozen(static_cast<int>(t)))runtimeStates[t]={};
        if (keepRackStates) controller.setRackPluginStates(pluginHost.rackChannelStates());
        // REQ-09: only the racks that changed are loaded again, so audio stops for one rack's plugins, not all.
        auto errors=pluginHost.restore(runtimeStates,master,returns,buses,deviceRate(),!force && auxRoutes==loadedAuxRoutes);
        errors+=pluginHost.restoreRackChannels(controller.rackPlugins(),deviceRate());
        loadedRackPlugins=rackIds;
        if (!engine.plugins->configureInstrumentOutputs(auxRoutes))
            errors += "Some instrument auxiliary routes are unavailable. Check the plugin bus layout and rack latency.\n";
        loadedAuxRoutes = auxRoutes;
        loadedFrozen=frozen;
        audio.addAudioCallback(&engine);
        if(freezeChanged && position>=0){engine.timelineSeek.store(position);engine.playing.store(playing);}
        loadedRacks = states; loadedMaster = master; loadedReturns = returns; loadedBuses = buses;
        applyMacros(true);   // the plugins were loaded from their saved state; the macros set their parameters again

        pluginPanel.setStatus(errors.isEmpty()?"Plugin racks restored. Select a slot to open its editor.":"Missing or unsupported plugins (saved state preserved):\n"+errors);
        refreshPlugins();
        timelineView.trackAutomation().refresh();   // the plugins whose parameters can be automated
    }
    // The browser's choice: a stock effect or a scanned plugin.
    std::optional<juce::PluginDescription> browserChoice(int choice) const {
        if(choice>=alien::PluginBrowser::stockInstrumentBase) {
            const int index=choice-alien::PluginBrowser::stockInstrumentBase; if(index<0 || index>=static_cast<int>(alien::stock::instrumentCatalog.size()))return std::nullopt;
            return alien::stock::describeInstrument(alien::stock::instrumentCatalog[static_cast<std::size_t>(index)]);
        }
        if(choice>=alien::PluginPanel::stockBase) {
            const int stockIndex=choice-alien::PluginPanel::stockBase; if(stockIndex<0 || stockIndex>=static_cast<int>(alien::stock::catalog.size()))return std::nullopt;
            return alien::stock::describe(alien::stock::catalog[static_cast<std::size_t>(stockIndex)]);
        }
        auto types=knownPlugins.getTypes(); const int index=choice-1; if(index<0 || index>=types.size())return std::nullopt;
        return types[index];
    }
    // Instrument racks part 2 (T2-02): the chosen instrument as a new layer on the shown track, playing every key at full level.
    void addLayer(int choice) {
        const int t=pluginTarget();
        if(t>=alien::maxSessionTracks)return;
        const auto chosen=browserChoice(choice);
        if(!chosen)return;
        if(!chosen->isInstrument){pluginPanel.setStatus("A layer is an instrument; effects go in FX slots.");return;}
        if(alien::stock::isStockInstrument(*chosen)){pluginPanel.setStatus(chosen->name+" goes in the track's instrument slot, not a layer.");return;}
        runPluginCommand(alien::command::AddInstrumentLayer{t,alien::PluginState{chosen->createXml()->toString(),{},false},0,127,1.0});
    }
    // Instrument racks part 3: the chosen effect at the end of a layer's own FX.
    void addLayerEffect(int layer, int choice) {
        const int t=pluginTarget();
        if(t>=alien::maxSessionTracks)return;
        const auto chosen=browserChoice(choice);
        if(!chosen)return;
        if(chosen->isInstrument){pluginPanel.setStatus("A layer's FX are effects; add an instrument as a layer of its own.");return;}
        runPluginCommand(alien::command::AddLayerEffect{t,layer,alien::PluginState{chosen->createXml()->toString(),{},false}});
    }
    void showPadPluginMenu(int track, int pad) {
        if (projectBusy || !controller.canEditMidiClips() || track < 0 || track >= controller.document().trackCount()) return;
        if (controller.isTrackFrozen(track)) {
            statusBar.setProjectStatus("Unfreeze the track before editing its pad effects.", {});
            return;
        }
        const auto target = controller.drumSliceTarget(track, pad);
        const auto& slots = controller.document().tracks[static_cast<std::size_t>(track)].plugins.padInserts;
        const auto types = knownPlugins.getTypes();
        const auto safe = juce::Component::SafePointer<MainComponent>(this);
        const auto edit = [safe, target, track, pad](int slot, int action, std::optional<juce::PluginDescription> description = {}) {
            if (safe == nullptr || safe->projectBusy || !safe->controller.canEditMidiClips()
                || track >= safe->controller.document().trackCount() || safe->controller.isTrackFrozen(track)) return;
            const auto current = safe->controller.drumSliceTarget(track, pad);
            if (current.scope != target.scope || current.trackId != target.trackId) return;
            if (action == 0) {
                const auto error = safe->pluginHost.openEditor(alien::PluginRuntime::padAddress(track, pad), slot);
                if (error.isNotEmpty()) safe->statusBar.setProjectStatus(error, error);
                return;
            }
            safe->snapshotPlugins(SnapshotReason::always);
            auto racks = safe->pluginStates();
            auto& entries = racks[static_cast<std::size_t>(track)].padInserts;
            const auto found = std::find_if(entries.begin(), entries.end(), [pad, slot](const auto& entry) {
                return entry.pad == pad && entry.slot == slot;
            });
            if (action == 1 && description) {
                alien::PadPluginSlot entry{pad, slot, alien::PluginState{description->createXml()->toString(), {}}};
                if (found == entries.end()) entries.push_back(std::move(entry)); else *found = std::move(entry);
            } else if (found == entries.end()) return;
            else if (action == 2) found->plugin.bypass = !found->plugin.bypass;
            else if (action == 3) entries.erase(found);
            safe->controller.setPluginRacks(racks, safe->controller.document().masterPlugins);
            safe->restorePlugins();
            const auto problem = safe->pluginHost.health(alien::PluginRuntime::padAddress(track, pad), slot);
            if (problem.isNotEmpty()) safe->statusBar.setProjectStatus(problem, problem);
        };
        juce::PopupMenu menu;
        menu.addSectionHeader("Pad " + juce::String(pad + 1) + " VST3 inserts");
        for (int slot = 0; slot < static_cast<int>(alien::drumPadInsertCount); ++slot) {
            const auto found = std::find_if(slots.begin(), slots.end(), [pad, slot](const auto& entry) {
                return entry.pad == pad && entry.slot == slot;
            });
            juce::PopupMenu actions, effects;
            const bool loaded = found != slots.end();
            if (loaded) {
                actions.addItem("Open editor", [=] { edit(slot, 0); });
                actions.addItem(found->plugin.bypass ? "Enable" : "Bypass", [=] { edit(slot, 2); });
                actions.addItem("Remove effect", [=] { edit(slot, 3); });
            }
            for (const auto& description : types)
                if (!description.isInstrument && alien::isHostedPluginFormat(description.pluginFormatName))
                    effects.addItem(description.name, [=] { edit(slot, 1, description); });
            if (effects.getNumItems() == 0) effects.addItem(1, "Scan plugins in the Plugins view first", false);
            actions.addSubMenu(loaded ? "Replace with" : "Choose an effect", effects);
            auto name = loaded ? alien::pluginDisplayName(found->plugin) : juce::String("No effect");
            if (loaded && found->plugin.bypass) name += " (bypassed)";
            menu.addSubMenu("Slot " + juce::String(slot + 1) + " / " + name, actions);
        }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&drumPanel));
    }

    void addMidiEffect(int choice) {
        if(controller.isTrackFrozen(pluginTarget())){pluginPanel.setStatus("Unfreeze the track before editing its instrument or effects.");return;}
        if(projectBusy || controller.isBusy()) return;
        const auto found=browserChoice(choice);
        if(!found || pluginTarget()>=alien::maxSessionTracks)return;
        const auto [stage,rack]=pluginRackAddress();
        runPluginCommand(alien::command::InsertDevice{stage,rack,alien::device_edit::midiEffectSlot,alien::PluginState{found->createXml()->toString(),{},false}});
    }
    void addPlugin(bool instrument,int choice) {
        if(controller.isTrackFrozen(pluginTarget())){pluginPanel.setStatus("Unfreeze the track before editing its instrument or effects.");return;}
        if(projectBusy || controller.isBusy()) return;
        const auto found=browserChoice(choice);
        if(!found)return;
        const auto& chosen=*found;
        if(chosen.isInstrument!=instrument) { pluginPanel.setStatus("Select an instrument for the instrument slot, or an FX plugin for Add FX.");return; }
        const int t=pluginTarget(); if(instrument && t>=alien::maxSessionTracks)return;
        const auto [stage,rack]=pluginRackAddress();
        const auto* shown=alien::sidechain_edit::rackOf(controller.document(),stage,rack);
        const int slot=instrument?alien::device_edit::instrumentSlot:shown?static_cast<int>(shown->effects.size()):0;
        runPluginCommand(alien::command::InsertDevice{stage,rack,slot,alien::PluginState{chosen.createXml()->toString(),{},false}});
    }

    // RACK-01: a macro knob moved. A drag is one Undo step; the mapped parameters follow at once.
    void setMacro(int macro, double value, const juce::String& gesture) {
        if (projectBusy || controller.isBusy()) return;
        const auto [stage, rack] = pluginRackAddress();
        const auto result = alien::command::CommandEngine(controller).execute(alien::command::SetRackMacro{stage, rack, macro, value}, gesture, gesture.isNotEmpty());
        if (!result.ok) pluginPanel.setStatus(result.error);
        applyMacros(false);
        if (!result.ok) refreshPlugins();
    }
    void runMacroCommands(const std::vector<alien::command::Command>& commands, const juce::String& label) {
        if (projectBusy || controller.isBusy()) return;
        const auto result = alien::command::CommandEngine(controller).batch(commands, label);
        if (!result.ok) pluginPanel.setStatus(result.error);
        applyMacros(false);
        refreshPlugins();
    }
    // T2-02: macro variations. Store the macros' values under a name, recall one (a batch of SetRackMacro, one Undo
    // step), forget one, or randomize the macros that move something.
    void showMacroVariationsMenu() {
        if (projectBusy || controller.isBusy()) return;
        const auto [stage, rack] = pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr) return;
        const auto variations = state->macroVariations;
        const bool anyMapped = std::any_of(state->macros.begin(), state->macros.end(), [](const alien::RackMacro& m) { return !m.targets.empty(); });
        juce::PopupMenu menu, remove, update, rename;
        menu.addItem(1, "Keep the macros as a variation...", variations.size() < static_cast<std::size_t>(alien::maxMacroVariations));
        if (!variations.empty()) {
            menu.addSeparator();
            for (std::size_t i = 0; i < variations.size(); ++i) {
                const bool current = std::equal(variations[i].values.begin(), variations[i].values.end(), state->macros.begin(),
                                                [](float v, const alien::RackMacro& m) { return v == m.value; });
                menu.addItem(100 + static_cast<int>(i), "Recall \"" + variations[i].name + "\"", true, current);
                remove.addItem(200 + static_cast<int>(i), variations[i].name);
                update.addItem(300 + static_cast<int>(i), variations[i].name, !current);
                rename.addItem(400 + static_cast<int>(i), variations[i].name);
            }
            menu.addSubMenu("Update variation with current values", update);
            menu.addSubMenu("Rename variation...", rename);
            menu.addSubMenu("Forget a variation", remove);
        }
        menu.addSeparator();
        menu.addItem(2, "Randomize the macros that move something", anyMapped);
        const int where = pluginTarget();
        // REQ-29: modulate the parameter last moved in a plug-in's window, on a macro picked for it.
        auto touched = pluginHost.lastTouchedParameter();
        if (touched) {
            const auto choices = pluginHost.parameterChoices(where, touched->first.instance);
            if (std::none_of(choices.begin(), choices.end(), [&](const auto& c) { return c.target.parameterId == touched->first.parameterId; })) touched.reset();
        }
        if (touched) {
            juce::PopupMenu modulate, follow;
            modulate.addItem(600, "With an LFO");
            const auto& document = controller.document();
            for (int t = 0; t < document.trackCount(); ++t) follow.addItem(700 + t, document.tracks[static_cast<std::size_t>(t)].name);
            for (int r = 0; r < alien::maxReturns; ++r) follow.addItem(700 + alien::maxSessionTracks + r, "Return " + juce::String(r + 1));
            follow.addItem(700 + alien::maxSessionTracks + alien::maxReturns, "Master");
            modulate.addSubMenu("With a follower of", follow);
            juce::PopupMenu envelope;
            for (int t = 0; t < document.trackCount(); ++t) envelope.addItem(9200 + t, document.tracks[static_cast<std::size_t>(t)].name);
            modulate.addSubMenu("With a note envelope from", envelope);
            menu.addSubMenu("Modulate " + touched->second + " (last touched)", modulate);
        } else
            menu.addItem(3, "Modulate a parameter (move one in a plug-in window first)", false);
        const auto role = stage == alien::RackStage::track ? alien::TrackRole::session
            : stage == alien::RackStage::bus ? alien::TrackRole::bus
            : stage == alien::RackStage::returnTrack ? alien::TrackRole::returnTrack : alien::TrackRole::master;
        const auto owner = controller.document().trackId(role, rack);
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.macroVariationsButton()),
            [safe, stage, rack, where, role, owner, scope = controller.document().identityScope, variations, touched](int id) {
            if (safe == nullptr || id == 0 || safe->pluginTarget() != where) return;
            namespace cmd = alien::command;
            if (id >= 600 && touched) {
                const auto* macros = alien::sidechain_edit::rackOf(safe->controller.document(), stage, rack);
                if (macros == nullptr) return;
                const auto instance = touched->first.instance;
                const auto parameter = juce::String(touched->first.parameterId);
                auto picked = alien::macro_modulate::macroFor(stage, rack, macros->macros.view(), instance, parameter);
                if (picked.macro < 0) {
                    juce::NativeMessageBox::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, "No free macro",
                        "All eight macros of this rack already move something. Stop one from moving first.");
                    return;
                }
                const auto& macro = macros->macros.view()[static_cast<std::size_t>(picked.macro)];
                const float now = safe->pluginHost.parameterValue(where, instance, parameter);
                const int slot = id - 700;
                const auto rest = id >= 9200
                    ? alien::macro_modulate::envelopeOnParameter(stage, rack, picked.macro, macro.targets, macro.envelope, id - 9200, instance, parameter, now)
                    : id == 600
                    ? alien::macro_modulate::lfoOnParameter(stage, rack, picked.macro, macro.targets, macro.lfo, instance, parameter, now)
                    : alien::macro_modulate::followerOnParameter(stage, rack, picked.macro, macro.targets, macro.follower,
                          slot < alien::maxSessionTracks ? slot
                              : slot < alien::maxSessionTracks + alien::maxReturns ? alien::returnFollowBase + slot - alien::maxSessionTracks : alien::masterFollow,
                          instance, parameter, now);
                picked.release.insert(picked.release.end(), rest.begin(), rest.end());
                safe->runMacroCommands(picked.release, "Modulate a parameter");
                return;
            }
            if (id == 1) {
                auto* window = new juce::AlertWindow("Keep macro variation", "", juce::MessageBoxIconType::NoIcon, safe.getComponent());
                window->addTextEditor("name", "Variation " + juce::String(static_cast<int>(variations.size()) + 1));
                window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
                window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, stage, rack](int ok) {
                    if (safe != nullptr && ok == 1) safe->runMacroCommands({cmd::StoreMacroVariation{stage, rack, window->getTextEditorContents("name")}}, "Store macro variation");
                }), true);
                return;
            }
            const auto* state = alien::sidechain_edit::rackOf(safe->controller.document(), stage, rack);
            if (state == nullptr) return;
            const auto setAll = [&](const std::array<float, alien::rackMacroCount>& values, const juce::String& label) {
                std::vector<cmd::Command> edits;
                for (int m = 0; m < alien::rackMacroCount; ++m) edits.push_back(cmd::SetRackMacro{stage, rack, m, values[static_cast<std::size_t>(m)]});
                safe->runMacroCommands(edits, label);
            };
            if (id >= 400) {
                const int slot = id - 400;
                if (safe->controller.document().identityScope != scope || safe->controller.document().trackId(role, rack) != owner
                    || static_cast<std::size_t>(slot) >= variations.size() || state->macroVariations != variations) return;
                auto* window = new juce::AlertWindow("Rename macro variation", "", juce::MessageBoxIconType::NoIcon, safe.getComponent());
                window->addTextEditor("name", variations[static_cast<std::size_t>(slot)].name);
                window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
                window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, stage, rack, where, role, owner, scope, variations, slot](int ok) {
                    if (safe == nullptr || ok != 1 || safe->pluginTarget() != where) return;
                    const auto& doc = safe->controller.document();
                    const auto* current = alien::sidechain_edit::rackOf(doc, stage, rack);
                    if (doc.identityScope != scope || doc.trackId(role, rack) != owner || current == nullptr
                        || current->macroVariations != variations) return;
                    safe->runMacroCommands({cmd::RenameMacroVariation{stage, rack, slot, window->getTextEditorContents("name")}}, "Rename macro variation");
                }), true);
            }
            else if (id >= 300) {
                const auto slot = static_cast<std::size_t>(id - 300);
                if (safe->controller.document().identityScope != scope || slot >= variations.size()
                    || state->macroVariations != variations) return;
                safe->runMacroCommands({cmd::StoreMacroVariation{stage, rack, {}, id - 300}}, "Update macro variation");
            }
            else if (id >= 200) safe->runMacroCommands({cmd::RemoveMacroVariation{stage, rack, id - 200}}, "Remove macro variation");
            else if (id >= 100) { if (const auto values = alien::macro_edit::variationValues(*state, id - 100)) setAll(*values, "Recall macro variation"); }
            else if (id == 2) setAll(alien::macro_edit::randomValues(*state, static_cast<std::uint32_t>(juce::Random::getSystemRandom().nextInt())), "Randomize macros");
        });
    }
    // A macro's menu: rename it, and choose the rack's parameters it moves (each over its whole range, or reversed).
    // The first parameter a macro takes keeps its sound: the macro starts at that parameter's current value.
    static constexpr int followerIdBase = 100000;   // REQ-29: menu ids from here name a follower source and a parameter
    // A macro of the Plugins panel's rack, or of a Channel Rack plugin channel (REQ-29).
    struct MacroPlace {
        alien::RackStage stage{};
        int rack{};
        int where{};               // the plugin host's rack number
        std::uint64_t owner{};     // a channel: its identity, so a menu answered late cannot hit another one
        juce::Component* anchor{};
    };
    bool macroPlaceStands(const MacroPlace& place) {
        if (place.stage != alien::RackStage::channel) return pluginTarget() == place.where;
        return controller.document().trackId(alien::TrackRole::rack, place.rack).value == place.owner;
    }
    void showMacroMenu(int macro) {
        const auto [stage, rack] = pluginRackAddress();
        showMacroMenu(macro, {stage, rack, pluginTarget(), 0, &pluginPanel.macroName(macro)});
    }
    void showMacroMenu(int macro, const MacroPlace& place) {
        const auto stage = place.stage;
        const int rack = place.rack, where = place.where;
        const auto* state = alien::sidechain_edit::macroRackOf(controller.document(), stage, rack);
        if (state == nullptr || macro < 0 || macro >= alien::rackMacroCount) return;
        const auto current = state->macros[static_cast<std::size_t>(macro)];
        const auto choices = stage == alien::RackStage::channel
            ? pluginHost.parameterChoices(alien::PluginRuntime::channelBase + alien::PluginRuntime::maxRackChannels, state->instrument.instanceId)
            : pluginHost.parameterChoices(where);
        const auto mappedHere = [&](const alien::automation::ParameterTarget& t) {
            return std::find_if(current.targets.begin(), current.targets.end(), [&](const alien::MacroTarget& m) {
                return m.instance == t.instance && m.parameterId.toStdString() == t.parameterId; });
        };
        juce::PopupMenu menu, map, plugin;
        menu.addItem(1, "Rename...");
        juce::String pluginName;
        for (std::size_t i = 0; i < choices.size(); ++i) {
            if (choices[i].plugin != pluginName) {
                if (pluginName.isNotEmpty()) map.addSubMenu(pluginName, plugin);
                plugin = {}; pluginName = choices[i].plugin;
            }
            plugin.addItem(1000 + static_cast<int>(i), choices[i].parameter, true, mappedHere(choices[i].target) != current.targets.end());
        }
        if (pluginName.isNotEmpty()) map.addSubMenu(pluginName, plugin);
        if (choices.empty()) map.addItem(-1, "No loaded plugin in this rack has automatable parameters", false);
        menu.addSubMenu("Move a parameter", map);
        {   // PARITY-34 part 6 and REQ-29: the macro's LFO or envelope follower retargeted to one parameter in a single step
            const auto parameterMenu = [&](int baseId) {
                juce::PopupMenu all, one;
                juce::String name;
                for (std::size_t i = 0; i < choices.size(); ++i) {
                    if (choices[i].plugin != name) {
                        if (name.isNotEmpty()) all.addSubMenu(name, one);
                        one = {}; name = choices[i].plugin;
                    }
                    one.addItem(baseId + static_cast<int>(i), choices[i].parameter);
                }
                if (name.isNotEmpty()) all.addSubMenu(name, one);
                return all;
            };
            if (!choices.empty()) {
                menu.addSubMenu("Move one parameter with the LFO", parameterMenu(6000));
                juce::PopupMenu sources;
                const auto& document = controller.document();
                for (int t = 0; t < document.trackCount(); ++t)
                    sources.addSubMenu("Following " + document.tracks[static_cast<std::size_t>(t)].name, parameterMenu(followerIdBase * (1 + t)));
                for (int r = 0; r < alien::maxReturns; ++r)
                    sources.addSubMenu("Following Return " + juce::String(r + 1), parameterMenu(followerIdBase * (1 + alien::maxSessionTracks + r)));
                sources.addSubMenu("Following Master", parameterMenu(followerIdBase * (1 + alien::maxSessionTracks + alien::maxReturns)));
                menu.addSubMenu("Move one parameter with a follower", sources);
            }
        }
        if (!current.targets.empty()) {
            juce::PopupMenu reverse, stop;
            for (std::size_t i = 0; i < current.targets.size(); ++i) {
                const auto& t = current.targets[i];
                juce::String label = t.parameterId;
                for (const auto& c : choices) if (c.target.instance == t.instance && c.target.parameterId == t.parameterId.toStdString()) label = c.plugin + ": " + c.parameter;
                reverse.addItem(3000 + static_cast<int>(i), label, true, t.from > t.to);
                stop.addItem(4000 + static_cast<int>(i), label);
            }
            menu.addSubMenu("Reverse a parameter's range", reverse);
            menu.addSubMenu("Stop moving", stop);
        }
        {   // PARITY-34 part 1: an LFO that moves the macro around the knob while the audio runs
            static constexpr const char* shapeNames[alien::lfoShapeCount] = {"Sine", "Triangle", "Saw", "Square", "Random"};
            static constexpr const char* divisionNames[alien::lfoDivisionCount] = {"1/16 note", "1/8 note", "1/4 note", "1/2 note", "1 bar", "2 bars", "4 bars", "8 bars"};
            static constexpr float rates[] = {0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f};
            static constexpr float depths[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
            const auto& lfo = current.lfo;
            juce::PopupMenu lfoMenu, shape, rate, depth;
            lfoMenu.addItem(10, "On", true, lfo.on);
            for (int s = 0; s < alien::lfoShapeCount; ++s) shape.addItem(20 + s, shapeNames[s], true, lfo.shape == s);
            lfoMenu.addSubMenu("Shape", shape);
            lfoMenu.addItem(30, "Synced to the tempo", true, lfo.sync);
            lfoMenu.addItem(31, "Audio rate", true, lfo.fast && !lfo.sync);
            if (lfo.sync) for (int d = 0; d < alien::lfoDivisionCount; ++d) rate.addItem(40 + d, divisionNames[d], true, lfo.division == d);
            else for (int r = 0; r < (lfo.fast ? 12 : 7); ++r) rate.addItem(60 + r, juce::String(rates[r]) + " Hz", true, std::abs(lfo.rate - rates[r]) < 0.001f);
            lfoMenu.addSubMenu(lfo.sync ? "Cycle length" : "Rate", rate);
            for (int d = 0; d < 5; ++d) depth.addItem(80 + d, juce::String(juce::roundToInt(depths[d] * 100.0f)) + "%", true, std::abs(lfo.depth - depths[d]) < 0.001f);
            lfoMenu.addSubMenu("Depth", depth);
            menu.addSubMenu(lfo.on ? "LFO (on)" : "LFO", lfoMenu);
        }
        {   // PARITY-34 part 2: an envelope follower that moves the macro with a track's level
            static constexpr float attacks[] = {1.0f, 5.0f, 20.0f, 100.0f}, releases[] = {50.0f, 150.0f, 500.0f, 2000.0f};
            static constexpr float depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f}, gains[] = {0.5f, 1.0f, 2.0f, 4.0f};
            const auto& f = current.follower;
            const auto& document = controller.document();
            const auto sourceSlot = document.trackSlot(alien::TrackId{f.source}, alien::TrackRole::session);
            juce::PopupMenu follow, source, attack, release, depth, gain;
            follow.addItem(100, "On", f.source != 0 || document.trackCount() > 0, f.on);
            for (int t = 0; t < document.trackCount(); ++t) source.addItem(110 + t, document.tracks[static_cast<std::size_t>(t)].name, true, t == sourceSlot);
            follow.addSubMenu("Follow track", source);
            {   // PARITY-34 part 5: a return track or the master can be followed too.
                juce::PopupMenu busSource;
                for (int r = 0; r < alien::maxReturns; ++r)
                    busSource.addItem(5000 + r, "Return " + juce::String(r + 1), true, document.trackSlot(alien::TrackId{f.source}, alien::TrackRole::returnTrack) == r);
                busSource.addItem(5100, "Master", true, document.trackSlot(alien::TrackId{f.source}, alien::TrackRole::master) == 0);
                follow.addSubMenu("Follow return or master", busSource);
            }
            for (int i = 0; i < 4; ++i) attack.addItem(150 + i, juce::String(attacks[i]) + " ms", true, std::abs(f.attackMs - attacks[i]) < 0.01f);
            follow.addSubMenu("Attack", attack);
            for (int i = 0; i < 4; ++i) release.addItem(160 + i, juce::String(releases[i]) + " ms", true, std::abs(f.releaseMs - releases[i]) < 0.01f);
            follow.addSubMenu("Release", release);
            for (int i = 0; i < 5; ++i) depth.addItem(170 + i, juce::String(juce::roundToInt(depths[i] * 100.0f)) + "%", true, std::abs(f.depth - depths[i]) < 0.001f);
            follow.addSubMenu("Depth (negative moves it down)", depth);
            for (int i = 0; i < 4; ++i) gain.addItem(180 + i, "x" + juce::String(gains[i]), true, std::abs(f.gain - gains[i]) < 0.001f);
            follow.addSubMenu("Sensitivity", gain);
            // PARITY-34 part 4: the response curve and threshold (format 107) get an on-screen control.
            juce::PopupMenu curve, threshold;
            for (int i = 0; i < 5; ++i) curve.addItem(190 + i, alien::followerCurveNames[i], true, std::abs(f.curve - alien::followerCurves[i]) < 0.001f);
            follow.addSubMenu("Response curve", curve);
            for (int i = 0; i < 5; ++i) threshold.addItem(195 + i, alien::followerThresholdNames[i], true, std::abs(f.threshold - alien::followerThresholds[i]) < 0.001f);
            follow.addSubMenu("Threshold (ignore quiet levels)", threshold);
            menu.addSubMenu(f.on ? "Envelope follower (on)" : "Envelope follower", follow);
        }
        {   // REQ-29: a note envelope, started by the notes of a track (ids 9000 to 9199)
            static constexpr float attacks[] = {1.0f, 10.0f, 100.0f, 500.0f}, decays[] = {50.0f, 200.0f, 500.0f, 2000.0f}, releases[] = {50.0f, 300.0f, 1000.0f, 3000.0f};
            static constexpr float sustains[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}, depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f};
            const auto& v = current.envelope;
            const auto& document = controller.document();
            const auto sourceSlot = document.trackSlot(alien::TrackId{v.source}, alien::TrackRole::session);
            juce::PopupMenu envelope, source, attack, decay, sustain, release, depth;
            envelope.addItem(9000, "On", v.source != 0 || document.trackCount() > 0, v.on);
            for (int t = 0; t < document.trackCount(); ++t) source.addItem(9100 + t, document.tracks[static_cast<std::size_t>(t)].name, true, t == sourceSlot);
            envelope.addSubMenu("Notes from track", source);
            for (int i = 0; i < 4; ++i) attack.addItem(9010 + i, juce::String(attacks[i]) + " ms", true, std::abs(v.attackMs - attacks[i]) < 0.01f);
            envelope.addSubMenu("Attack", attack);
            for (int i = 0; i < 4; ++i) decay.addItem(9020 + i, juce::String(decays[i]) + " ms", true, std::abs(v.decayMs - decays[i]) < 0.01f);
            envelope.addSubMenu("Decay", decay);
            for (int i = 0; i < 5; ++i) sustain.addItem(9030 + i, juce::String(juce::roundToInt(sustains[i] * 100.0f)) + "%", true, std::abs(v.sustain - sustains[i]) < 0.001f);
            envelope.addSubMenu("Sustain", sustain);
            for (int i = 0; i < 4; ++i) release.addItem(9040 + i, juce::String(releases[i]) + " ms", true, std::abs(v.releaseMs - releases[i]) < 0.01f);
            envelope.addSubMenu("Release", release);
            for (int i = 0; i < 5; ++i) depth.addItem(9050 + i, juce::String(juce::roundToInt(depths[i] * 100.0f)) + "%", true, std::abs(v.depth - depths[i]) < 0.001f);
            envelope.addSubMenu("Depth (negative moves it down)", depth);
            menu.addSubMenu(v.on ? "Note envelope (on)" : "Note envelope", envelope);
        }
        {   // PARITY-34 (format 155): the Shaper, a drawn row of steps that repeats with the tempo (ids 9300 to 9399)
            const auto& sh = current.shaper;
            juce::PopupMenu shaper, pattern, division, depth, smooth;
            shaper.addItem(9300, "On", true, sh.on);
            for (int i = 0; i < alien::shaperPatternCount; ++i) pattern.addItem(9310 + i, alien::shaperPatterns[i].name);
            shaper.addSubMenu("Pattern", pattern);
            for (int i = 0; i < alien::lfoDivisionCount; ++i) division.addItem(9330 + i, alien::shaperDivisionNames[i], true, sh.division == i);
            shaper.addSubMenu("One pass lasts", division);
            for (int i = 0; i < 5; ++i) depth.addItem(9340 + i, juce::String(juce::roundToInt(alien::shaperDepths[i] * 100.0f)) + "%", true, std::abs(sh.depth - alien::shaperDepths[i]) < 0.001f);
            shaper.addSubMenu("Depth", depth);
            for (int i = 0; i < 3; ++i) smooth.addItem(9350 + i, juce::String(juce::roundToInt(alien::shaperSmooths[i] * 100.0f)) + "%", true, std::abs(sh.smooth - alien::shaperSmooths[i]) < 0.001f);
            shaper.addSubMenu("Smoothing", smooth);
            menu.addSubMenu(sh.on ? "Shaper (on)" : "Shaper", shaper);
        }
        {   // PARITY-34 (format 155): the formula remapper (ids 9400 to 9499)
            const auto& fm = current.formula;
            juce::PopupMenu formula;
            formula.addItem(9400, "On", true, fm.on);
            for (int i = 0; i < alien::formulaPresetCount; ++i) formula.addItem(9410 + i, juce::String(alien::formulaPresets[i].name) + "   " + alien::formulaPresets[i].text, true, fm.text == alien::formulaPresets[i].text);
            formula.addItem(9490, "Write a formula...");
            menu.addSubMenu(fm.on ? "Formula (on)" : "Formula", formula);
        }
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(place.anchor),
            [safe, macro, stage, rack, where, choices, current, place](int id) {
            if (safe == nullptr || id == 0 || !safe->macroPlaceStands(place)) return;
            namespace cmd = alien::command;
            if (id >= followerIdBase) {   // REQ-29: id = followerIdBase * (1 + source) + parameter
                const int slot = id / followerIdBase - 1;
                const auto& choice = choices[static_cast<std::size_t>(id % followerIdBase)];
                const int source = slot < alien::maxSessionTracks ? slot
                    : slot < alien::maxSessionTracks + alien::maxReturns ? alien::returnFollowBase + slot - alien::maxSessionTracks : alien::masterFollow;
                const auto parameter = juce::String(choice.target.parameterId);
                const float now = safe->pluginHost.parameterValue(where, choice.target.instance, parameter);
                safe->runMacroCommands(alien::macro_modulate::followerOnParameter(stage, rack, macro, current.targets, current.follower, source,
                                                                                  choice.target.instance, parameter, now), "Move a parameter with a follower");
                return;
            }
            if (id >= 5000 && id <= 5100) {
                auto f = current.follower;
                const int track = id == 5100 ? alien::masterFollow : alien::returnFollowBase + (id - 5000);
                safe->runMacroCommands({cmd::SetMacroFollower{stage, rack, macro, true, track, f.attackMs, f.releaseMs, f.depth, f.gain, f.curve, f.threshold}}, "Change macro follower");
                return;
            }
            if (id >= 100 && id < 200) {
                static constexpr float attacks[] = {1.0f, 5.0f, 20.0f, 100.0f}, releases[] = {50.0f, 150.0f, 500.0f, 2000.0f};
                static constexpr float depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f}, gains[] = {0.5f, 1.0f, 2.0f, 4.0f};
                auto f = current.follower;
                int track = -1;
                if (id == 100) f.on = !f.on;
                else if (id >= 110 && id < 150) { track = id - 110; f.on = true; }
                else if (id >= 150 && id < 160) f.attackMs = attacks[id - 150];
                else if (id >= 160 && id < 170) f.releaseMs = releases[id - 160];
                else if (id >= 170 && id < 180) { f.depth = depths[id - 170]; f.on = true; }
                else if (id >= 180 && id < 184) f.gain = gains[id - 180];
                else if (id >= 190 && id < 195) f.curve = alien::followerCurves[id - 190];
                else if (id >= 195 && id < 200) f.threshold = alien::followerThresholds[id - 195];
                safe->runMacroCommands({cmd::SetMacroFollower{stage, rack, macro, f.on, track, f.attackMs, f.releaseMs, f.depth, f.gain, f.curve, f.threshold}}, "Change macro follower");
                return;
            }
            if (id >= 10 && id < 100) {
                static constexpr float rates[] = {0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 4.0f, 8.0f, 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f};
                static constexpr float depths[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
                auto lfo = current.lfo;
                if (id == 10) lfo.on = !lfo.on;
                else if (id >= 20 && id < 30) { lfo.shape = id - 20; lfo.on = true; }
                else if (id == 30) lfo.sync = !lfo.sync;
                else if (id == 31) { lfo.fast = lfo.sync || !lfo.fast; lfo.sync = false; lfo.on = lfo.on || lfo.fast; }
                else if (id >= 40 && id < 60) { lfo.division = id - 40; lfo.sync = true; }
                else if (id >= 60 && id < 80) { lfo.rate = rates[id - 60]; lfo.sync = false; }
                else if (id >= 80 && id < 90) { lfo.depth = depths[id - 80]; lfo.on = true; }
                lfo.rate = std::min(lfo.rate, lfo.highestRate());   // leaving audio rate brings a fast rate back in range
                safe->runMacroCommands({cmd::SetMacroLfo{stage, rack, macro, lfo.on, lfo.shape, lfo.sync, lfo.rate, lfo.division, lfo.depth, lfo.phase, lfo.fast}}, "Change macro LFO");
                return;
            }
            if (id == 1) {
                auto* window = new juce::AlertWindow("Rename macro", "", juce::MessageBoxIconType::NoIcon, safe.getComponent());
                window->addTextEditor("name", current.name);
                window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
                window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, macro, stage, rack](int ok) {
                    if (safe != nullptr && ok == 1) safe->runMacroCommands({cmd::RenameRackMacro{stage, rack, macro, window->getTextEditorContents("name")}}, "Rename macro");
                }), true);
                return;
            }
            if (id >= 9300 && id < 9400) {   // PARITY-34 (format 155): the Shaper
                auto sh = current.shaper;
                if (id == 9300) sh.on = !sh.on;
                else if (id >= 9310 && id < 9330) { sh.steps = {}; sh.count = alien::shaperPatterns[id - 9310].count; for (int i = 0; i < sh.count; ++i) sh.steps[static_cast<std::size_t>(i)] = alien::shaperPatterns[id - 9310].steps[i]; sh.on = true; }
                else if (id >= 9330 && id < 9340) sh.division = id - 9330;
                else if (id >= 9340 && id < 9350) { sh.depth = alien::shaperDepths[id - 9340]; sh.on = true; }
                else if (id >= 9350 && id < 9360) sh.smooth = alien::shaperSmooths[id - 9350];
                juce::StringArray steps;
                for (int i = 0; i < sh.count; ++i) steps.add(juce::String(sh.steps[static_cast<std::size_t>(i)], 3));
                safe->runMacroCommands({cmd::SetMacroShaper{stage, rack, macro, sh.on, steps.joinIntoString(","), sh.division, sh.depth, sh.smooth, sh.phase}}, "Change macro Shaper");
                return;
            }
            if (id >= 9400 && id < 9500) {   // PARITY-34 (format 155): the formula remapper
                auto fm = current.formula;
                if (id == 9490) {
                    auto* window = new juce::AlertWindow("Macro formula", "Use x (the macro's value), t (beats), s (seconds), pi, e, + - * / ^, sin cos abs sqrt floor fract exp log min max pow clamp. Example: abs(sin(t*pi/2))*x", juce::MessageBoxIconType::NoIcon, safe.getComponent());
                    window->addTextEditor("text", juce::String(fm.text));
                    window->addButton("OK", 1, juce::KeyPress(juce::KeyPress::returnKey));
                    window->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
                    window->enterModalState(true, juce::ModalCallbackFunction::create([safe, window, macro, stage, rack](int ok) {
                        if (safe != nullptr && ok == 1) safe->runMacroCommands({cmd::SetMacroFormula{stage, rack, macro, true, window->getTextEditorContents("text")}}, "Change macro formula");
                    }), true);
                    return;
                }
                if (id == 9400) fm.on = !fm.on;
                else if (id >= 9410 && id < 9410 + alien::formulaPresetCount) { fm.text = alien::formulaPresets[id - 9410].text; fm.on = true; }
                safe->runMacroCommands({cmd::SetMacroFormula{stage, rack, macro, fm.on, juce::String(fm.text)}}, "Change macro formula");
                return;
            }
            if (id >= 9000 && id < 9200) {   // REQ-29
                static constexpr float attacks[] = {1.0f, 10.0f, 100.0f, 500.0f}, decays[] = {50.0f, 200.0f, 500.0f, 2000.0f}, releases[] = {50.0f, 300.0f, 1000.0f, 3000.0f};
                static constexpr float sustains[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}, depths[] = {-1.0f, -0.5f, 0.25f, 0.5f, 1.0f};
                auto v = current.envelope;
                int track = -1;
                if (id == 9000) {
                    v.on = !v.on;
                    if (v.on && v.source == 0) track = 0;
                }
                else if (id >= 9100) { track = id - 9100; v.on = true; }
                else if (id >= 9050) { v.depth = depths[id - 9050]; }
                else if (id >= 9040) v.releaseMs = releases[id - 9040];
                else if (id >= 9030) v.sustain = sustains[id - 9030];
                else if (id >= 9020) v.decayMs = decays[id - 9020];
                else if (id >= 9010) v.attackMs = attacks[id - 9010];
                safe->runMacroCommands({cmd::SetMacroEnvelope{stage, rack, macro, v.on, track, v.attackMs, v.decayMs, v.sustain, v.releaseMs, v.depth}}, "Change macro envelope");
                return;
            }
            if (id >= 6000) {   // PARITY-34 part 6
                const auto& choice = choices[static_cast<std::size_t>(id - 6000)];
                const auto parameter = juce::String(choice.target.parameterId);
                const float now = safe->pluginHost.parameterValue(where, choice.target.instance, parameter);
                safe->runMacroCommands(alien::macro_modulate::lfoOnParameter(stage, rack, macro, current.targets, current.lfo, choice.target.instance, parameter, now), "Move a parameter with the LFO");
                return;
            }
            if (id >= 4000) {
                const auto& t = current.targets[static_cast<std::size_t>(id - 4000)];
                safe->runMacroCommands({cmd::UnmapRackMacro{stage, rack, macro, t.instance, t.parameterId}}, "Unmap macro");
            } else if (id >= 3000) {
                const auto& t = current.targets[static_cast<std::size_t>(id - 3000)];
                safe->runMacroCommands({cmd::MapRackMacro{stage, rack, macro, t.instance, t.parameterId, t.to, t.from}}, "Map macro");
            } else if (id >= 1000) {
                const auto& choice = choices[static_cast<std::size_t>(id - 1000)];
                const auto parameter = juce::String(choice.target.parameterId);
                const bool mapped = std::any_of(current.targets.begin(), current.targets.end(), [&](const alien::MacroTarget& m) {
                    return m.instance == choice.target.instance && m.parameterId == parameter; });
                if (mapped) { safe->runMacroCommands({cmd::UnmapRackMacro{stage, rack, macro, choice.target.instance, parameter}}, "Unmap macro"); return; }
                std::vector<cmd::Command> edits{cmd::MapRackMacro{stage, rack, macro, choice.target.instance, parameter, 0, 1}};
                const float now = safe->pluginHost.parameterValue(where, choice.target.instance, parameter);
                if (current.targets.empty() && now >= 0) edits.push_back(cmd::SetRackMacro{stage, rack, macro, now});
                safe->runMacroCommands(edits, "Map macro");
            }
        });
    }

    // The rack the Plugins page shows, as commands name it.
    static std::pair<alien::RackStage,int> rackAddress(int t) {
        const auto stage=alien::PluginRuntime::stageOf(t);
        return {stage,stage==alien::RackStage::bus?t-alien::PluginRuntime::busBase:stage==alien::RackStage::returnTrack?t-alien::PluginRuntime::returnBase:stage==alien::RackStage::master?0:t};
    }
    // REQ-29: the eight knobs of a plugin channel, in a window of their own.
    juce::Component::SafePointer<juce::DialogWindow> channelMacroWindow;
    void showChannelMacros(int channel) {
        if (channelMacroWindow != nullptr) delete channelMacroWindow.getComponent();
        const auto owner = controller.document().trackId(alien::TrackRole::rack, channel).value;
        const juce::Component::SafePointer<MainComponent> safe(this);
        auto panel = std::make_unique<alien::ChannelMacroPanel>();
        auto* view = panel.get();
        view->state = [safe, channel, owner]() -> std::optional<alien::PluginRackState> {
            if (safe == nullptr || safe->controller.document().trackId(alien::TrackRole::rack, channel).value != owner) return std::nullopt;
            const auto* rack = alien::sidechain_edit::macroRackOf(safe->controller.document(), alien::RackStage::channel, channel);
            if (rack == nullptr) return std::nullopt;
            return *rack;
        };
        view->onValue = [safe, channel](int macro, double value, const juce::String& gesture) {
            if (safe == nullptr || safe->projectBusy || safe->controller.isBusy()) return;
            const auto result = alien::command::CommandEngine(safe->controller).execute(
                alien::command::SetRackMacro{alien::RackStage::channel, channel, macro, value}, gesture, gesture.isNotEmpty());
            if (!result.ok) safe->statusBar.setProjectStatus(result.error, result.error);
            safe->applyMacros(false);
        };
        view->onMenu = [safe, channel, owner](int macro, juce::Component& anchor) {
            if (safe != nullptr) safe->showMacroMenu(macro, {alien::RackStage::channel, channel, alien::PluginRuntime::channelBase + channel, owner, &anchor});
        };
        view->refresh();
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = "Channel " + juce::String(channel + 1) + " macros";
        options.dialogBackgroundColour = alien::ui::colours::window;
        options.content.setOwned(panel.release());
        options.useNativeTitleBar = true;
        options.resizable = false;
        channelMacroWindow = alien::ui::launchThemedDialog(options);
        view->onGone = [window = channelMacroWindow] { if (window != nullptr) window->exitModalState(0); };
    }
    std::pair<alien::RackStage,int> pluginRackAddress() const { return rackAddress(pluginTarget()); }
    void setRackEffectMix(int destination, int layer, int effect, std::uint64_t instance, float wet, bool commit) {
        if (projectBusy || controller.isBusy()) return;
        const auto [stage, rack] = rackAddress(destination);
        const auto* state = rackFor(destination);
        if (!state || (stage == alien::RackStage::track && controller.isTrackFrozen(rack))) return;
        const auto* selected = alien::device_edit::mixEffect(*state, layer, effect);
        if (!selected || selected->instanceId != instance) return;
        if (commit && selected->wet != wet) {
            if (const auto error = controller.setEffectSlotMix({stage, rack, layer, effect, instance}, wet); error.isNotEmpty()) {
                pluginPanel.setStatus(error);
                if (workspace.isFxDockVisible()) fxDock.setStatus(error);
                return;
            }
        }
        const int index = layer < 0 ? alien::fxSlotCode(effect) : alien::PluginRuntime::layerEffectSlot(layer, effect);
        auto& live = engine.plugins->racks[static_cast<std::size_t>(destination)].slotAt(index);
        if (live.instanceId == instance) live.wet.set(wet);
        if (commit) refreshPlugins();
    }
    // True if the command changed the racks. Reasons for a refusal go to the panel's status line.
    bool runPluginCommand(const alien::command::Command& edit) {
        if(projectBusy || controller.isBusy())return false;
        alien::command::CommandEngine commands(controller);
        const auto result=commands.executeWithPlugins(edit,[this]{snapshotPlugins(SnapshotReason::always);},[this]{restorePlugins();});
        if (!result.ok) {
            pluginPanel.setStatus(result.error);
            if (workspace.isFxDockVisible()) fxDock.setStatus(result.error);
        }
        return result.ok && result.changed;
    }

    // Application-owned preset choices are prepared without changing the live plugin,
    // then submitted as one undoable command. Browser requests follow device identities.
    juce::String loadPluginPreset(const alien::preset_edit::Target& target, const alien::plugin_presets::Preset& preset) {
        if (projectBusy || !controller.canEditMidiClips()) return "Stop recording and wait for the current operation to finish.";
        if (const auto why = alien::preset_edit::targetRefusal(controller.document(), target); why.isNotEmpty()) return why;
        const auto [rack, slot] = alien::preset_edit::resolve(controller.document(), target);
        const auto* devices = alien::sidechain_edit::rackOf(controller.document(), target.stage, rack);
        const auto saved = slot == -1 ? devices->instrument : devices->effects[static_cast<std::size_t>(slot)];
        const int runtimeRack = target.stage == alien::RackStage::master ? alien::PluginRuntime::masterIndex
            : target.stage == alien::RackStage::bus ? alien::PluginRuntime::busBase + rack
            : target.stage == alien::RackStage::returnTrack ? alien::PluginRuntime::returnBase + rack : rack;
        alien::preset_edit::Prepared prepared{target};
        audio.removeAudioCallback(&engine);
        const auto captured = pluginHost.capturePresetSource(runtimeRack, slot, saved, prepared.before);
        audio.addAudioCallback(&engine);
        if (captured.isNotEmpty()) { refreshPlugins(); return captured; }
        const auto why = pluginHost.preparePreset(prepared.before, slot == -1, preset, deviceRate(), prepared.state);
        if (why.isNotEmpty()) return why;
        // Only a successfully prepared preset captures dirty state into Undo history.
        const auto result = alien::command::installPluginPreset(controller, prepared,
            [this] { snapshotPlugins(SnapshotReason::always); }, [this] { restorePlugins(); });
        return result.error;
    }

    void showPluginPresets(int slot) {
        if(controller.isTrackFrozen(pluginTarget())){pluginPanel.setStatus("Unfreeze the track before changing its instrument or effects.");return;}
        if(projectBusy || controller.isBusy())return;
        const int rack=pluginTarget();
        alien::plugin_presets::Found found; std::uint64_t instance=0;
        const int hostSlot=alien::fxSlotCode(slot);   // the host names an FX by its slot number
        const auto problem=pluginHost.presets(rack,hostSlot,found,instance);
        if(problem.isNotEmpty()){pluginPanel.setStatus(problem);refreshPlugins();return;}
        const auto* processor=pluginHost.processorAt(rack,hostSlot);
        const auto name=processor!=nullptr?processor->getName():juce::String("Plugin");
        const auto [stage, address] = pluginRackAddress();
        const auto target = alien::preset_edit::capture(controller.document(), stage, address, slot);
        if (target.instance != instance) { pluginPanel.setStatus("That plugin changed. Open its presets again."); return; }
        juce::Component::SafePointer<MainComponent> safe(this);
        auto browser=std::make_unique<alien::PluginPresetBrowser>(name,std::move(found),[safe,target](const alien::plugin_presets::Preset& preset) -> juce::String {
            return safe ? safe->loadPluginPreset(target, preset) : juce::String("Alien Studio is closing.");
        });
        auto& button=pluginPanel.presetsButton();
        juce::CallOutBox::launchAsynchronously(std::move(browser),button.getScreenBounds(),nullptr);
    }

    // T2-03, FINISH-02: the mastering assistant. It renders the Song without Master FX, then sets the chain from what
    // it measured (finishMasteringAnalysis). Refused up front when the chain would not fit.
    void analyseAndMaster() {
        if(projectBusy || controller.isBusy()){pluginPanel.setStatus("Wait for the save, import or export to finish.");return;}
        if(const auto why=alien::mastering::assistantRefusal(controller.document());why.isNotEmpty()){pluginPanel.setStatus(why);return;}
        if(controller.document().mastering.target==alien::mastering::Settings::referenceTrackTarget&&!referenceAudio){
            pluginPanel.setStatus("The reference track is not loaded. Load it from Reference..., or choose another target.");return;
        }
        const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("Alien Studio mastering analysis",".wav",false);
        masteringTarget=pluginPanel.masteringAnalysisTarget();   // the target as chosen when the analysis began
        masteringStrength=pluginPanel.assistantStrength(); masteringCharacter=pluginPanel.assistantCharacter();
        pluginPanel.setStatus("Listening to the mix before Master FX...");
        exportWav(file,0,-1,false,true);
    }
    alien::mastering::Target masteringTarget=alien::mastering::targets.front();   // T2-03: the assistant target for the analysis in progress
    alien::mastering::Strength masteringStrength=alien::mastering::strengths[alien::mastering::defaultStrength];
    alien::mastering::ChainPreset masteringCharacter=alien::mastering::chainPresets.front();
    // T2-03: the mastering reference: the decoded file and its measured loudness. The project saves its path and how its
    // level is matched.
    juce::String referenceRequestedPath;   // the project's reference path this session has already tried to read
    std::shared_ptr<const alien::SessionAudioClip> referenceAudio;
    std::optional<double> referenceLufs;
    juce::String referenceName;
    alien::reference::Match referenceMatch=alien::reference::Match::mix;
    std::vector<float> spectrumSamples;   // T2-03: the latest Master samples for the spectrum (message thread)
    alien::spectrum::Average mixSpectrumAverage;   // the mix's tonal balance since the last Reset
    alien::spectrum::Bands referenceSpectrum;      // the reference's average spectrum, measured when it loads
    std::unique_ptr<juce::FileChooser> referenceChooser;
    std::unique_ptr<juce::FileChooser> foreignExportChooser;
    int referenceRequest=0;
    alien::reference::Matched referenceLevel() const {
        return alien::reference::chooseMatch(referenceMatch, referenceLufs, engine.masterLoudness.integrated(), pluginPanel.masteringAnalysisTarget().lufs);
    }
    float referenceGain() const { return referenceLevel().gain; }
    void publishReference() {
        auto audio=std::make_shared<alien::reference::Audio>();
        audio->clip=referenceAudio; audio->gain=referenceGain();
        engine.referenceMailbox.publish(std::move(audio));
        if(!referenceAudio) engine.referenceListening.store(false);
        updateReferenceControls();
    }
    void updateReferenceControls() {
        juce::String description;
        if(referenceAudio){
            description=referenceName+(referenceLufs?", "+juce::String(*referenceLufs,1)+" LUFS":juce::String(", silent"));
            const auto level=referenceLevel();
            if(level.basis==alien::reference::Match::asIs) description+=", played as it is";
            else {
                description+=", played "+juce::String(juce::Decibels::gainToDecibels(level.gain),1)+" dB to match "
                    +(level.basis==alien::reference::Match::mix?juce::String("your mix"):juce::String("the target"))+" ("+juce::String(level.toLufs,1)+" LUFS)";
                if(referenceMatch==alien::reference::Match::mix && level.basis!=alien::reference::Match::mix)
                    description+="; play the mix first to measure it";
            }
        }
        pluginPanel.setReference(referenceAudio!=nullptr,engine.referenceListening.load(),description);
    }
    void showReferenceMenu() {
        juce::PopupMenu menu;
        menu.addItem(1,referenceAudio?"Load another reference track...":"Load reference track...");
        using M=alien::reference::Match;
        menu.addSectionHeader("Reference level");
        menu.addItem(2,"Match my mix's loudness (measured on Master)",referenceAudio!=nullptr,referenceMatch==M::mix);
        menu.addItem(4,"Match the mastering target",referenceAudio!=nullptr,referenceMatch==M::target);
        menu.addItem(5,"Play it as it is",referenceAudio!=nullptr,referenceMatch==M::asIs);
        menu.addItem(3,"Remove reference",referenceAudio!=nullptr||controller.document().mastering.referencePath.isNotEmpty());
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.referenceButton()),[safe](int id){
            if(safe==nullptr)return;
            if(id==1)safe->chooseReference();
            else if(id==2||id==4||id==5){
                auto next=safe->controller.document().mastering;
                next.level=id==2?alien::reference::Match::mix:id==4?alien::reference::Match::target:alien::reference::Match::asIs;
                safe->commitMasteringSettings(next);
            }
            else if(id==3){
                auto next=safe->controller.document().mastering;
                next.referencePath.clear();
                if(next.target==alien::mastering::Settings::referenceTrackTarget)next.target=0;
                if(safe->commitMasteringSettings(next))safe->pluginPanel.setStatus("Reference removed.");
            }
        });
    }
    // One Undo step; the panel and the reference then follow the project.
    bool commitMasteringSettings(const alien::mastering::Settings& settings) {
        const auto result=alien::command::CommandEngine(controller).execute(alien::command::SetMasteringSettings{settings});
        showMasteringSettings();
        if(!result.ok)pluginPanel.setStatus("The mastering settings cannot be changed while the project is busy.");
        return result.ok;
    }
    // Shows the project's mastering settings, after a change, Undo or opening a project, and reads its reference track.
    void showMasteringSettings() {
        const auto& s=controller.document().mastering;
        pluginPanel.setMasteringSettings(s);
        const bool levelChanged=referenceMatch!=s.level;
        referenceMatch=s.level;
        if(s.referencePath!=referenceRequestedPath){
            referenceRequestedPath=s.referencePath;
            ++referenceRequest;   // a read still running is for another project or choice
            clearReference();
            if(s.referencePath.isEmpty())return;
            const juce::File file(s.referencePath);
            if(juce::File::isAbsolutePath(s.referencePath)&&file.existsAsFile())loadReference(file,false);
            else pluginPanel.setStatus("Reference track not found: "+s.referencePath);
        }
        else if(levelChanged&&referenceAudio)publishReference();
    }
    void clearReference() {
        referenceAudio.reset();referenceLufs.reset();referenceName.clear();
        pluginPanel.setReferenceTarget(std::nullopt);
        publishReference();
    }
    void chooseReference() {
        referenceChooser=std::make_unique<juce::FileChooser>("Load a reference track",juce::File{},alien::audio_import::wildcard);
        juce::Component::SafePointer<MainComponent> safe(this);
        referenceChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles,[safe](const juce::FileChooser& chooser){
            const auto file=chooser.getResult();
            if(safe!=nullptr&&file!=juce::File{})safe->loadReference(file,true);
        });
    }
    // Decodes and measures the file on a worker thread; the engine gets it as one immutable snapshot. A file the user
    // chose is saved in the project once it has been read, so one that cannot be read leaves the project as it was.
    void loadReference(const juce::File& file,bool chosen) {
        juce::Component::SafePointer<MainComponent> safe(this);
        const int request=++referenceRequest;
        pluginPanel.setStatus("Reading and measuring "+file.getFileName()+"...");
        std::function<juce::ThreadPoolJob::JobStatus()> job=[safe,request,file,chosen]{
            auto decoded=alien::decodeSessionAudioClip(file,false);
            std::optional<double> lufs;
            alien::spectrum::Bands balance;
            std::optional<std::array<double,alien::SpectralBalance48k::count>> tonal;   // T2-03: for Match the reference track
            if(decoded.clip){
                lufs=alien::reference::loudness(*decoded.clip);
                tonal=alien::reference::balance(*decoded.clip);
                const auto& clip=*decoded.clip;
                balance=alien::spectrum::averageOf(clip.left.data(),clip.channels==2&&clip.right.size()==clip.left.size()?clip.right.data():nullptr,clip.left.size(),clip.sampleRate);
            }
            juce::MessageManager::callAsync([safe,request,file,chosen,decoded=std::move(decoded),lufs,balance=std::move(balance),tonal]()mutable{
                if(!safe||safe->referenceRequest!=request)return;
                if(!decoded.clip){safe->pluginPanel.setStatus("Reference not loaded: "+decoded.error);return;}
                if(chosen){
                    auto next=safe->controller.document().mastering;
                    next.referencePath=file.getFullPathName();
                    const auto previous=safe->referenceRequestedPath;
                    safe->referenceRequestedPath=next.referencePath;   // already read: do not read it again
                    if(!safe->commitMasteringSettings(next)){safe->referenceRequestedPath=previous;return;}
                }
                safe->referenceAudio=std::move(decoded.clip); safe->referenceLufs=lufs; safe->referenceName=file.getFileNameWithoutExtension();
                safe->referenceSpectrum=std::move(balance);
                safe->pluginPanel.setReferenceTarget(lufs&&tonal?std::optional(alien::mastering::referenceTarget(*lufs,*tonal)):std::nullopt);
                safe->publishReference();
                safe->pluginPanel.setStatus("Reference loaded. Play, then use Hear reference to switch between it and your mix.");
            });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        audioWorkPool.addJob(std::move(job));
    }

    void finishMasteringAnalysis(bool ok, const juce::String& error, const std::optional<alien::MasterExportLevels>& levels, const juce::String& pluginFailures) {
        const auto tell=[this](const juce::String& text){pluginPanel.setStatus(text);timelineView.setStatus(text);};
        if(!ok){tell("Mastering analysis stopped: "+error);return;}
        if(pluginFailures.isNotEmpty()){tell("Mastering analysis not used: a plugin failed while rendering, so the mix it heard was incomplete: "+pluginFailures.trim().replace("\n"," "));return;}
        const auto& target=masteringTarget;
        const auto suggestion=levels?alien::mastering::suggest(*levels,target,masteringStrength):std::nullopt;
        if(!suggestion){tell("The Song is silent before Master FX, so there was nothing to analyse.");return;}
        const bool replacing=alien::mastering::hasAssistantChain(controller.document());
        const auto result=alien::mastering::add(controller,[this]{snapshotPlugins(SnapshotReason::always);},[this]{restorePlugins();},suggestion,masteringCharacter);
        tell(result.ok?alien::mastering::describe(*suggestion,target)+(replacing?" The earlier mastering chain was replaced; one Undo brings it back.":" One Undo removes the chain."):result.error);
    }
    // RACK-01, T2-02: FX rack presets. Saving writes the shown rack's effects and macros, with the plugins' live state;
    // loading replaces them in one Undo step (rack_preset::load).
    static juce::File rackPresetFolder() {
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Alien Studio/Rack Presets");
    }
    void showRackPresetMenu() {
        if(projectBusy || controller.isBusy()){pluginPanel.setStatus("Wait for the save, import or export to finish.");return;}
        const auto [stage, rack] = pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr) return;
        juce::PopupMenu menu;
        menu.addItem(1, "Save FX and macros as preset...", !state->effects.empty());
        // T2-02: a track's whole rack - instrument, layers, FX and macros - as one preset.
        if (stage == alien::RackStage::track)
            menu.addItem(3, "Save instrument rack as preset...", !state->instrument.descriptionXml.isEmpty() || !state->layers.empty());
        menu.addItem(2, "Load preset...", !controller.isTrackFrozen(pluginTarget()));
        menu.addSeparator();   // REQ-21: build a personal effect from the stock tools
        menu.addItem(4, "Plug Studio...");
        menu.addItem(5, "Save rack as user device...", !state->effects.empty());
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.rackPresetButton()), [safe](int id) {
            if (safe == nullptr) return;
            if (id == 1) safe->saveRackPreset();
            else if (id == 3) safe->saveInstrumentRackPreset();
            else if (id == 2) safe->chooseRackPreset();
            else if (id == 4) safe->openPlugStudio(std::nullopt);
            else if (id == 5) safe->openPlugStudioFromRack();
        });
    }
    // REQ-21 slice 1: Plug Studio. A resizable window to build a device from stock tools, save it to Documents/Alien Studio/
    // User Devices and insert it into the rack the Plugins page shows (one Undo step).
    void openPlugStudio(std::optional<alien::user_device::Device> start) {
        if (plugStudioWindow != nullptr) {
            if (start) if (auto* view = dynamic_cast<alien::PlugStudioView*>(plugStudioWindow->getContentComponent())) view->startFrom(std::move(*start));
            plugStudioWindow->toFront(true); return;
        }
        juce::Component::SafePointer<MainComponent> safe(this);
        auto* view = new alien::PlugStudioView([safe](const alien::user_device::Device& device) -> juce::String {
            if (safe == nullptr) return {};
            return safe->insertUserDevice(device);
        });
        if (start) view->startFrom(std::move(*start));
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(view);
        options.dialogTitle = "Plug Studio";
        options.dialogBackgroundColour = alien::ui::colours::surface;
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.escapeKeyTriggersCloseButton = false;
        plugStudioWindow = alien::ui::launchThemedDialog(options);
    }
    void openPlugStudioFromRack() {
        snapshotPlugins(SnapshotReason::save);
        const auto [stage, rack] = pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr || state->effects.empty()) { pluginPanel.setStatus("This rack has no effects to save as a device."); return; }
        auto device = alien::user_device::fromRack(*state, {});
        if (const auto why = alien::user_device::problem(device); why.isNotEmpty()) { pluginPanel.setStatus(why); return; }
        openPlugStudio(std::move(device));
    }
    juce::String insertUserDevice(const alien::user_device::Device& device) {
        if (projectBusy || controller.isBusy()) return "Wait for the save, import or export to finish.";
        if (controller.isTrackFrozen(pluginTarget())) return "Unfreeze the track before changing its instrument or effects.";
        const auto [stage, rack] = pluginRackAddress();
        const auto result = alien::user_device::insert(controller, stage, rack, device, [this]{snapshotPlugins(SnapshotReason::always);}, [this]{restorePlugins();});
        if (result.ok) applyMacros(false);
        refreshPlugins();
        const auto name = device.name.isEmpty() ? juce::String("the device") : device.name;
        if (result.ok) pluginPanel.setStatus("Inserted " + name + " (" + juce::String(device.rack.effects.size()) + " effects). One Undo removes it.");
        return result.ok ? "Inserted " + name + ". One Undo removes it." : result.error;
    }
    void saveRackPreset() {
        snapshotPlugins(SnapshotReason::save);   // the plugins' current sound, not the state they were loaded with
        const auto [stage, rack] = pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr || state->effects.empty()) { pluginPanel.setStatus("This rack has no effects to save."); return; }
        const auto json = alien::rack_preset::toJson(alien::rack_preset::capture(*state));
        const auto folder = rackPresetFolder(); folder.createDirectory();
        rackPresetChooser = std::make_unique<juce::FileChooser>("Save FX rack preset", folder.getNonexistentChildFile("FX rack", alien::rack_preset::extension, false),
                                                                juce::String("*") + alien::rack_preset::extension);
        juce::Component::SafePointer<MainComponent> safe(this);
        rackPresetChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, json](const juce::FileChooser& chooser) {
                if (safe == nullptr || chooser.getResult() == juce::File{}) return;
                const auto file = chooser.getResult().withFileExtension(alien::rack_preset::extension);
                const bool ok = file.replaceWithText(json, false, false, nullptr);
                safe->pluginPanel.setStatus(ok ? "Saved the FX rack preset " + file.getFileNameWithoutExtension() + "." : "Could not write " + file.getFullPathName() + ".");
            });
    }
    void saveInstrumentRackPreset() {
        snapshotPlugins(SnapshotReason::save);
        const auto [stage, rack] = pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (stage != alien::RackStage::track || state == nullptr || (state->instrument.descriptionXml.isEmpty() && state->layers.empty())) {
            pluginPanel.setStatus("This track has no instrument to save."); return;
        }
        const auto json = alien::instrument_preset::toJson(alien::instrument_preset::capture(*state));
        const auto folder = rackPresetFolder(); folder.createDirectory();
        rackPresetChooser = std::make_unique<juce::FileChooser>("Save instrument rack preset", folder.getNonexistentChildFile("Instrument rack", alien::instrument_preset::extension, false),
                                                                juce::String("*") + alien::instrument_preset::extension);
        juce::Component::SafePointer<MainComponent> safe(this);
        rackPresetChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, json](const juce::FileChooser& chooser) {
                if (safe == nullptr || chooser.getResult() == juce::File{}) return;
                const auto file = chooser.getResult().withFileExtension(alien::instrument_preset::extension);
                const bool ok = file.replaceWithText(json, false, false, nullptr);
                safe->pluginPanel.setStatus(ok ? "Saved the instrument rack preset " + file.getFileNameWithoutExtension() + "." : "Could not write " + file.getFullPathName() + ".");
            });
    }
    void chooseRackPreset() {
        const auto folder = rackPresetFolder();
        rackPresetChooser = std::make_unique<juce::FileChooser>("Load FX rack preset", folder.isDirectory() ? folder : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                                juce::String("*") + alien::rack_preset::extension);
        juce::Component::SafePointer<MainComponent> safe(this);
        rackPresetChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& chooser) {
            if (safe != nullptr && chooser.getResult().existsAsFile()) safe->loadRackPreset(chooser.getResult());
        });
    }
    void loadRackPreset(const juce::File& file) {
        if(projectBusy || controller.isBusy()){pluginPanel.setStatus("Wait for the save, import or export to finish.");return;}
        if(controller.isTrackFrozen(pluginTarget())){pluginPanel.setStatus("Unfreeze the track before changing its instrument or effects.");return;}
        if (file.getSize() > alien::instrument_preset::maxFileBytes) { pluginPanel.setStatus("That rack preset is too large to load."); return; }
        const auto text = file.loadFileAsString();
        if (alien::instrument_preset::isInstrumentPreset(text)) { loadInstrumentRackPreset(file, text); return; }
        if (file.getSize() > alien::rack_preset::maxFileBytes) { pluginPanel.setStatus("That FX rack preset is too large to load."); return; }
        juce::String error;
        const auto preset = alien::rack_preset::fromJson(text, error);
        if (!preset) { pluginPanel.setStatus(error); return; }
        const auto [stage, rack] = pluginRackAddress();
        const auto result = alien::rack_preset::load(controller, stage, rack, *preset, [this]{snapshotPlugins(SnapshotReason::always);}, [this]{restorePlugins();});
        if (result.ok) applyMacros(false);
        refreshPlugins();
        pluginPanel.setStatus(result.ok ? "Loaded the FX rack preset " + file.getFileNameWithoutExtension() + ": " + juce::String(preset->effects.size())
                                              + (preset->effects.size() == 1 ? " effect" : " effects") + " and its macros. One Undo puts the rack back." : result.error);
    }
    // T2-02: an instrument rack preset replaces the whole track rack, as one Undo step.
    void loadInstrumentRackPreset(const juce::File& file, const juce::String& text) {
        const auto [stage, rack] = pluginRackAddress();
        if (stage != alien::RackStage::track) { pluginPanel.setStatus("An instrument rack preset loads into a track; choose a track first."); return; }
        juce::String error;
        const auto preset = alien::instrument_preset::fromJson(text, error);
        if (!preset) { pluginPanel.setStatus(error); return; }
        const auto result = alien::instrument_preset::load(controller, rack, *preset, [this]{snapshotPlugins(SnapshotReason::always);}, [this]{restorePlugins();});
        if (result.ok) applyMacros(false);
        refreshPlugins();
        const auto layers = static_cast<int>(preset->layers.size());
        pluginPanel.setStatus(result.ok ? "Loaded the instrument rack preset " + file.getFileNameWithoutExtension()
                                              + (layers > 0 ? " with " + juce::String(layers) + (layers == 1 ? " layer" : " layers") : juce::String())
                                              + ". One Undo puts the track's rack back." : result.error);
    }
    // T2-03: EQ, compressor and limiter after what Master FX already holds, as one Undo step.
    void addMasteringChain() {
        if (projectBusy || controller.isBusy()) {
            pluginPanel.setStatus("Wait for the save, import or export to finish.");
            return;
        }
        juce::PopupMenu menu;
        for (std::size_t i = 0; i < alien::mastering::chainPresets.size(); ++i)
            menu.addItem(static_cast<int>(i) + 1, alien::mastering::chainPresets[i].name);
        const auto scope = controller.document().identityScope;
        juce::Component::SafePointer<MainComponent> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.masteringChainButton()),
            [safe, scope](int selected) {
                if (!safe || selected <= 0 || selected > static_cast<int>(alien::mastering::chainPresets.size())) return;
                if (safe->controller.document().identityScope != scope) return;
                if (safe->projectBusy) {
                    safe->pluginPanel.setStatus("Wait for the save, import or export to finish.");
                    return;
                }
                const auto& preset = alien::mastering::chainPresets[static_cast<std::size_t>(selected - 1)];
                auto* app = safe.getComponent();
                const auto result = alien::mastering::add(app->controller,
                    [app] { app->snapshotPlugins(SnapshotReason::always); },
                    [app] { app->restorePlugins(); }, std::nullopt, preset);
                app->pluginPanel.setStatus(result.ok
                    ? juce::String("Added the ") + preset.name + " mastering chain. One Undo removes it."
                    : result.error);
            });
    }
    void pluginAction(int op,int slot) {
        if(controller.isTrackFrozen(pluginTarget())){pluginPanel.setStatus("Unfreeze the track before editing its instrument or effects.");return;}
        if(projectBusy || controller.isBusy())return;
        const int t=pluginTarget();
        if(op==0){const auto problem=pluginHost.openEditor(t,slot);if(problem.isNotEmpty()){pluginPanel.setStatus(problem);refreshPlugins();}return;}
        const auto [stage,rack]=pluginRackAddress();
        if(op==5){renamePlugin(stage,rack,slot);return;}
        if(const auto edit=alien::command::pluginPanelCommand(controller.document(),stage,rack,op,slot))runPluginCommand(*edit);
    }
    // REQ-16: the user's own name for one plugin in a rack; an empty answer goes back to the plugin's own name.
    void renamePlugin(alien::RackStage stage,int rack,int slot) {
        const auto* found=alien::sidechain_edit::rackOf(controller.document(),stage,rack);
        if(found==nullptr)return;
        const alien::PluginState* device=slot==alien::device_edit::midiEffectSlot?(found->midiEffect.empty()?nullptr:&found->midiEffect.front())
            :slot==alien::device_edit::instrumentSlot?&found->instrument
            :slot>=0&&slot<static_cast<int>(found->effects.size())?&found->effects[static_cast<std::size_t>(slot)]:nullptr;
        if(device==nullptr||device->descriptionXml.isEmpty()){pluginPanel.setStatus("Choose a plugin to rename first.");return;}
        auto* window=new juce::AlertWindow("Rename plugin","Leave it empty to use the plugin's own name.",juce::MessageBoxIconType::NoIcon,this);
        window->addTextEditor("name",device->label);
        window->getTextEditor("name")->setInputRestrictions(alien::maxPluginLabelChars);
        window->addButton("OK",1,juce::KeyPress(juce::KeyPress::returnKey));
        window->addButton("Cancel",0,juce::KeyPress(juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MainComponent> safe(this);
        window->enterModalState(true,juce::ModalCallbackFunction::create([safe,window,stage,rack,slot](int result){
            if(safe!=nullptr&&result==1)safe->runPluginCommand(alien::command::SetDeviceLabel{stage,rack,slot,window->getTextEditorContents("name").trim()});
        }),true);
    }

    void chooseConvolutionResponse(int slot, std::uint64_t instance, bool chamber) {
        if (projectBusy || !controller.canEditMidiClips() || controller.isTrackFrozen(pluginTarget())) {
            pluginPanel.setStatus("Stop recording, finish project work or unfreeze the track before changing its response.");
            return;
        }
        const auto [stage, rack] = pluginRackAddress();
        const auto scope = controller.document().identityScope;
        const auto request = ++impulseRequest;
        if (chamber) { applyConvolutionResponse(stage, rack, slot, instance, scope, {}); return; }

        impulseChooser = std::make_unique<juce::FileChooser>("Load an impulse response", juce::File{}, alien::audio_import::wildcard);
        juce::Component::SafePointer<MainComponent> safe(this);
        impulseChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe, stage, rack, slot, instance, scope, request](const juce::FileChooser& chooser) {
                const auto file = chooser.getResult();
                if (!safe || safe->impulseRequest != request || file == juce::File{}) return;
                safe->pluginPanel.setStatus("Reading impulse response...");
                std::function<juce::ThreadPoolJob::JobStatus()> job = [safe, stage, rack, slot, instance, scope, request, file] {
                    auto result = alien::decodeConvolutionWav(file);
                    juce::MessageManager::callAsync([safe, stage, rack, slot, instance, scope, request, result = std::move(result)]() mutable {
                        if (!safe || safe->impulseRequest != request) return;
                        if (result.error.isNotEmpty()) safe->pluginPanel.setStatus(result.error);
                        else safe->applyConvolutionResponse(stage, rack, slot, instance, scope, std::move(result));
                    });
                    return juce::ThreadPoolJob::jobHasFinished;
                };
                safe->audioWorkPool.addJob(std::move(job));
            });
    }

    void applyConvolutionResponse(alien::RackStage stage, int rack, int slot, std::uint64_t instance, std::uint32_t scope,
                                  alien::ConvolutionImport response) {
        const auto currentEffect = [&]() -> const alien::PluginState* {
            const auto* target = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
            if (!target || slot < 0 || slot >= static_cast<int>(target->effects.size())) return nullptr;
            const auto& effect = target->effects[slot];
            return effect.instanceId == instance ? &effect : nullptr;
        };
        if (projectBusy || !controller.canEditMidiClips()) {
            pluginPanel.setStatus("Finish project work or stop recording before changing the response.");
            return;
        }
        if (const auto why = alien::device_edit::convolutionRefusal(controller.document(), {scope, stage, rack, slot, instance, {}});
            why.isNotEmpty()) {
            pluginPanel.setStatus(why);
            return;
        }
        snapshotPlugins(SnapshotReason::always);
        const auto* effect = currentEffect();
        if (!effect) return;
        juce::String error;
        auto processor = alien::instantiateStock(alien::stock::describe(alien::stock::catalog[16]), *effect, false, error);
        if (!processor) { pluginPanel.setStatus(error); return; }
        auto& convolution = static_cast<alien::stock::ConvolutionEffect&>(*processor);
        const bool chamber = response.left.empty();
        const bool changed = chamber ? convolution.useChamberForNextPrepare()
            : convolution.setResponseForNextPrepare(response.rate, std::move(response.left), std::move(response.right));
        if (!changed) { pluginPanel.setStatus(chamber ? "The built-in chamber is already selected." : "Invalid impulse response."); return; }
        juce::MemoryBlock bytes;
        convolution.getStateInformation(bytes);
        const auto result = alien::command::CommandEngine(controller).execute(
            alien::command::SetConvolutionResponse{scope, stage, rack, slot, instance, bytes.toBase64Encoding()});
        if (!result.ok) { pluginPanel.setStatus(result.error); return; }
        if (!result.changed) return;
        restorePlugins();
        pluginPanel.setStatus(chamber ? "Using the built-in chamber." : "Custom impulse response loaded and embedded in the project.");
    }

    // Keys the effect in `slot` of the shown rack from a track (before its FX or after its fader), a bus or a
    // return (`source` -1: no key). Only a key the mix makes before this rack runs is accepted.
    void setSidechain(int slot,alien::KeySource from,int source) {
        const auto [stage,rack]=pluginRackAddress();
        if(!runPluginCommand(alien::command::SetSidechain{stage,rack,slot,from,source}))return;
        const auto& d=controller.document();
        const auto name=from==alien::KeySource::bus?d.buses[static_cast<std::size_t>(std::max(source,0))].name
                       :from==alien::KeySource::returnTrack?d.returns[static_cast<std::size_t>(std::max(source,0))].name
                       :source>=0?d.tracks[static_cast<std::size_t>(source)].name+(from==alien::KeySource::trackPostFader?" after its fader":""):juce::String();
        pluginPanel.setStatus(source<0?"The effect hears only its own input again."
            :"The effect is keyed by "+name+": it reacts to that sound as it plays.");
    }

    // ---- plugin scanning -------------------------------------------------------------------------------
    static juce::File hostLogFile() { return alien::DiagnosticLog::defaultFile("plugin-host.log"); }
    static juce::File scanLogFile() { return alien::DiagnosticLog::defaultFile("plugin-scan.log"); }
    static juce::File lastScanFile() { return alien::DiagnosticLog::defaultFile("plugin-scan-last.txt"); }

    void handleScanCommand(alien::ScanCommand command) {
        using C = alien::ScanCommand;
        switch (command) {
            case C::standardFolders: { alien::scan::ScanOptions o; o.folders = alien::scan::standardPluginFolders(); startScan(std::move(o)); break; }
            case C::folder: chooseScanFolder(); break;
            case C::singleFile: choosePluginScan(); break;
            case C::retryFailed: {
                alien::scan::ScanOptions o; o.retryFailed = true;
                for (const auto& failed : scanDatabase.failures()) if (juce::File(failed.path).exists()) o.bundles.push_back(juce::File(failed.path));
                if (o.bundles.empty()) { pluginPanel.setStatus("No plugin has failed to scan, so there is nothing to retry."); break; }
                startScan(std::move(o)); break; }
            case C::rescanAll: {
                auto o = libraryScanOptions(); o.rescanUnchanged = true; o.retryFailed = true;
                for (const auto& entry : scanDatabase.all()) if (juce::File(entry.path).exists()) o.bundles.push_back(juce::File(entry.path));
                startScan(std::move(o)); break; }
            case C::recheckBlocked: recheckBlockedPlugins(); break;
            case C::toggleStartupScan:
                blocklist.setScanAtStartup(pluginPanel.startupScanIsEnabled());
                pluginPanel.setStatus(blocklist.scanAtStartup() ? "New and updated plugins will be found when Alien Studio starts, in the background."
                                                                : "Plugins will only be scanned when you choose a scan.");
                break;
            case C::togglePreflight:
                if (preflight) {
                    preflight->setEnabled(pluginPanel.preflightIsEnabled());
                    pluginPanel.setStatus(preflight->enabled() ? "Plugins will be tried out in a separate process the first time they are loaded."
                                                               : "Plugins will be loaded without a safety check. A plugin that crashes while loading will end the session.");
                }
                break;
            case C::toggleSandbox: {
                pluginHost.sandboxEnabled = pluginPanel.sandboxIsEnabled();
                pluginHost.sandboxWorker = alien::defaultSandboxWorkerExecutable();
                const bool haveWorker = pluginHost.sandboxWorker.existsAsFile();
                if (pluginHost.sandboxEnabled && !haveWorker) {
                    pluginPanel.setStatus("Out-of-process hosting needs AlienPluginWorker beside the app (it was not found).");
                } else {
                    pluginPanel.setStatus(pluginHost.sandboxEnabled
                        ? "Third-party VST3 effects will load in a separate process. Instruments and stock devices stay in-process."
                        : "Plugins load in-process again (faults are contained on the calling thread only).");
                }
                break;
            }
            case C::toggleSandboxInstruments: {
                pluginHost.sandboxInstruments = pluginPanel.sandboxInstrumentsIsEnabled();
                pluginHost.sandboxWorker = alien::defaultSandboxWorkerExecutable();
                if (pluginHost.sandboxInstruments && !pluginHost.sandboxWorker.existsAsFile())
                    pluginPanel.setStatus("Out-of-process hosting needs AlienPluginWorker beside the app (it was not found).");
                else
                    pluginPanel.setStatus(pluginHost.sandboxInstruments
                        ? "Third-party VST3 instruments will load in a separate process (stereo output only). Instruments already loaded stay as they are until reloaded."
                        : "Instruments load in-process again.");
                break;
            }
            case C::openScanLog: openDiagnosticFile(lastScanFile(), "No scan has been run yet."); break;
            case C::openProblemLog: openDiagnosticFile(hostLogFile(), "No plugin problems have been logged."); break;
        }
    }
    // Help > User manual / What's New: the PDF the build put in Documentation beside the app, in the default
    // PDF viewer; without a local copy (or a viewer), the same file on GitHub in the browser.
    void openHelpDocument(alien::help::Document document) {
        const auto appFolder = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory();
        const auto file = alien::help::installedFile(appFolder, document);
        if (file.existsAsFile() && file.startAsProcess()) return;
        if (alien::help::onlineUrl(document).launchInDefaultBrowser()) return;
        if (file.existsAsFile()) { file.revealToUser(); return; }
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Alien Studio",
            "The document was not found beside the app and the browser could not be opened.\n\n"
                + alien::help::onlineUrl(document).toString(false), "OK", this);
    }
    void openDiagnosticFile(const juce::File& file, const juce::String& missing) {
        if (!file.existsAsFile()) { pluginPanel.setStatus(missing); return; }
        if (!file.startAsProcess()) file.revealToUser();
    }
    void recheckBlockedPlugins() {
        if (projectBusy || controller.isBusy() || !preflight) return;
        const int n = preflight->forgetBlocked();
        if (n == 0) { pluginPanel.setStatus("No plugin is blocked."); return; }
        pluginPanel.setStatus("Checking " + juce::String(n) + " blocked plugin(s) again...");
        snapshotPlugins(SnapshotReason::always);
        restorePlugins(true);
    }
    // Lets a plugin blocked after a crash load again (index into the Blocked plugins list; -1: all of them),
    // then reloads the project's plugins so it comes back where it was.
    void allowBlockedPlugin(int index) {
        if (projectBusy || controller.isBusy()) return;
        const auto list = blocklist.blocked();
        juce::String what;
        if (index < 0) { if (blocklist.allowAll() == 0) return; what = "every blocked plugin"; }
        else if (index < static_cast<int>(list.size()) && blocklist.allow(list[static_cast<std::size_t>(index)].path)) what = list[static_cast<std::size_t>(index)].name;
        else return;
        pluginPanel.setStatus("Allowed " + what + " to load again. If it crashes again it will be switched off and blocked again.");
        snapshotPlugins(SnapshotReason::always);
        restorePlugins(true);
    }
    // At startup, in the background: finds plugins installed or updated since the last scan. Files that are
    // unchanged, or failed before and have not changed, are not loaded again, so this is quick when nothing is new.
    void startupPluginScan() {
        if (!blocklist.scanAtStartup() || scanning) return;
        auto o = libraryScanOptions();
        startupScanRunning = true;
        startScan(std::move(o));
    }
    // ---- Plugin Library (PLUGMAN-01) -------------------------------------------------------------------
    // What a whole scan searches: the standard folders and the user's own list. A listed folder that cannot be
    // reached now (an unplugged or network drive) is passed as offline, so its plugins are kept, not pruned.
    alien::scan::ScanOptions libraryScanOptions() const {
        const auto roots = librarySettings.roots();
        alien::scan::ScanOptions o; o.folders = roots.scan; o.offlineFolders = roots.offline;
        return o;
    }
    // Every project plugin that is a VST3 file, as its saved description names it.
    std::vector<alien::plugin_library::ProjectPlugin> projectPluginReferences() const {
        std::vector<alien::plugin_library::ProjectPlugin> used;
        const auto add = [&](const alien::PluginState& p) {
            if (p.descriptionXml.isEmpty()) return;
            if (auto xml = juce::parseXML(p.descriptionXml)) {
                juce::PluginDescription d;
                if (d.loadFromXml(*xml)) used.push_back({d.name, d.pluginFormatName, d.fileOrIdentifier});
            }
        };
        const auto addRack = [&](const alien::PluginRackState& r) {
            add(r.instrument);
            for (const auto& e : r.effects) add(e);
            for (const auto& l : r.layers) { add(l.instrument); for (const auto& e : l.effects) add(e); }
            for (const auto& m : r.midiEffect) add(m);
        };
        const auto& d = controller.document();
        for (const auto& t : d.tracks) addRack(t.plugins);
        addRack(d.masterPlugins);
        for (const auto& b : d.buses) if (b.used) addRack(b.plugins);
        for (const auto& r : d.returns) if (r.used) addRack(r.plugins);
        return used;
    }
    // Rebuilds the Plugin Library's rows. Only while it is open: it checks each listed file exists.
    void refreshLibrary() {
        if (!pluginPanel.libraryShown()) return;
        const auto roots = librarySettings.roots();
        std::vector<juce::File> where = roots.scan;
        for (const auto& f : roots.offline) where.push_back(f);
        for (const auto& f : librarySettings.folders()) where.push_back(juce::File(f.path));
        for (const auto& f : alien::scan::standardPluginFolders()) where.push_back(f);
        auto rows = alien::plugin_library::build(knownPlugins, scanDatabase, blocklist.blocked(), where);
        auto missing = alien::plugin_library::missingFromLibrary(projectPluginReferences(), rows);
        pluginPanel.libraryView().setData(std::move(rows), librarySettings.folders(), librarySettings.includeStandard(), std::move(missing),
                                          controller.pluginVersionChanges());
    }
    void savePluginLists() {
        if (auto xml = knownPlugins.createXml()) { pluginListFile().getParentDirectory().createDirectory(); xml->writeTo(pluginListFile()); }
        scanDatabase.save(alien::scan::ScanDatabase::defaultFile());
    }
    void wirePluginLibrary() {
        auto& view = pluginPanel.libraryView();
        pluginPanel.onLibraryOpened = [this] { refreshLibrary(); };
        view.onAddFolder = [this] { chooseLibraryFolder(); };
        view.onRemoveFolder = [this](const juce::String& path) {
            if (librarySettings.removeFolder(path)) pluginPanel.setStatus("Stopped searching " + path + ". Plugins already found there stay in the list until their files are gone.");
            refreshLibrary();
        };
        view.onSetFolderEnabled = [this](const juce::String& path, bool on) { librarySettings.setEnabled(path, on); refreshLibrary(); };
        view.onSetIncludeStandard = [this](bool on) { librarySettings.setIncludeStandard(on); refreshLibrary(); };
        view.onScanFolders = [this] {
            if (scanning) return;
            auto o = libraryScanOptions();
            if (o.folders.empty()) { pluginPanel.setStatus("There are no folders to search. Add a folder, or turn on the standard plugin folders."); return; }
            startScan(std::move(o));
        };
        view.onReveal = [](const juce::String& path) {
            const juce::File f(path);
            if (f.exists()) f.revealToUser(); else if (f.getParentDirectory().isDirectory()) f.getParentDirectory().revealToUser();
        };
        view.onRescan = [this](const juce::String& path) {
            if (scanning || projectBusy || controller.isBusy()) return;
            alien::scan::ScanOptions o; o.bundles.push_back(juce::File(path)); o.retryFailed = true; o.rescanUnchanged = true;
            startScan(std::move(o));
        };
        view.onAllow = [this](const juce::String& path) {
            const auto list = blocklist.blocked();
            for (std::size_t i = 0; i < list.size(); ++i)
                if (juce::File(list[i].path) == juce::File(path)) { allowBlockedPlugin(static_cast<int>(i)); break; }
            refreshLibrary();
        };
        view.onRemoveEntry = [this](const juce::String& path) {
            if (scanning) return;
            const juce::File file(path);
            const auto types = knownPlugins.getTypes();
            for (int i = 0; i < types.size(); ++i) if (juce::File(types.getReference(i).fileOrIdentifier) == file) knownPlugins.removeType(types.getReference(i));
            scanDatabase.erase(file);
            savePluginLists();
            refreshPlugins();
            refreshLibrary();
            pluginPanel.setStatus("Removed " + file.getFileName() + " from the list. A scan adds it back if the file is still in a searched folder.");
        };
    }
    // Library > Add folder: remembered, then searched at once.
    void chooseLibraryFolder() {
        if (projectBusy || controller.isBusy() || scanning) return;
        pluginChooser = std::make_unique<juce::FileChooser>("Choose a folder to search for plugins (subfolders are included)", juce::File{});
        juce::Component::SafePointer<MainComponent> safe(this);
        pluginChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser) {
                if (!safe || chooser.getResult() == juce::File{}) return;
                const auto folder = chooser.getResult();
                if (alien::PluginLibrarySettings::isDriveRoot(folder)) {
                    safe->pluginPanel.setStatus("Choose the folder your plugins are in, not a whole drive. Searching a drive can take a very long time.");
                    return;
                }
                if (!safe->librarySettings.addFolder(folder)) { safe->pluginPanel.setStatus(folder.getFullPathName() + " is already in the list."); return; }
                safe->refreshLibrary();
                alien::scan::ScanOptions o; o.folders.push_back(folder);
                safe->startScan(std::move(o));
            });
    }
    void chooseScanFolder() {
        if(projectBusy || controller.isBusy() || scanning)return;
        pluginChooser=std::make_unique<juce::FileChooser>("Choose a folder to search for plugins (subfolders are included)",juce::File{});
        juce::Component::SafePointer<MainComponent> safe(this);
        pluginChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser){
                if(!safe||chooser.getResult()==juce::File{})return;
                alien::scan::ScanOptions o; o.folders.push_back(chooser.getResult()); safe->startScan(std::move(o));
            });
    }
    void choosePluginScan() {
        if(projectBusy || controller.isBusy() || scanning)return;
        const auto filter = alien::audioUnitHostingEnabled() ? juce::String("*.vst3;*.component") : juce::String("*.vst3");
        pluginChooser=std::make_unique<juce::FileChooser>("Select a plugin to scan",juce::File{},filter);
        juce::Component::SafePointer<MainComponent> safe(this);
        pluginChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectFiles|juce::FileBrowserComponent::canSelectDirectories,
            [safe](const juce::FileChooser& chooser){
                if(!safe||chooser.getResult()==juce::File{})return;
                const auto bundle=chooser.getResult();
                if(!alien::scan::isHostedBundleName(bundle)){
                    safe->pluginPanel.setStatus(alien::audioUnitHostingEnabled()
                        ? "Choose a .vst3 or .component plugin, or use Scan a folder to search a folder."
                        : "Choose a .vst3 plugin, or use Scan a folder to search a folder.");
                    return;
                }
                // Asked for by name, so it is tried even if it failed before and has not changed.
                alien::scan::ScanOptions o; o.bundles.push_back(bundle); o.retryFailed=true; o.rescanUnchanged=true; safe->startScan(std::move(o));
            });
    }
    // A scan runs on its own thread so the project stays usable. It works on copies of the plugin list and the
    // scan database, saves both after every file (so a crash of the whole application loses nothing), and
    // hands the result back here when it ends.
    struct ScanSession {
        alien::scan::ScanDatabase database;
        juce::KnownPluginList known;
        std::atomic<bool> refreshQueued{false};
    };
    void startScan(alien::scan::ScanOptions options) {
        if (scanning) return;
        options.executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        if (auto* app = juce::JUCEApplication::getInstance()) options.appVersion = app->getApplicationVersion();
        scanning = true; pluginPanel.setScanning(true);
        pluginPanel.setStatus("Scanning for VST3 plugins. Each file is loaded in a separate process, so a plugin that crashes or hangs is recorded and skipped.");
        scanCancel = std::make_shared<std::atomic<bool>>(false);
        auto session = std::make_shared<ScanSession>();
        session->database = scanDatabase;
        if (auto xml = knownPlugins.createXml()) session->known.recreateFromXml(*xml);
        auto cancel = scanCancel;
        juce::Component::SafePointer<MainComponent> safe(this);
        std::function<juce::ThreadPoolJob::JobStatus()> job = [safe, session, cancel, options] {
            alien::DiagnosticLog log(scanLogFile(), 4 * 1024 * 1024);
            alien::scan::ScanHooks hooks;
            hooks.progress = [safe](int done, int total, const juce::String& current) {
                if (current.isEmpty()) return;
                const auto text = "Scanning " + juce::String(done + 1) + " of " + juce::String(total) + ": " + current + "\nCancel scan stops after the current file.";
                juce::MessageManager::callAsync([safe, text] { if (safe) safe->pluginPanel.setStatus(text); });
            };
            hooks.checkpoint = [safe, session] {
                session->database.save(alien::scan::ScanDatabase::defaultFile());
                std::shared_ptr<juce::XmlElement> xml = session->known.createXml();
                if (xml) { pluginListFile().getParentDirectory().createDirectory(); xml->writeTo(pluginListFile()); }
                if (!session->refreshQueued.exchange(true))
                    juce::MessageManager::callAsync([safe, session, xml] {
                        session->refreshQueued = false;
                        if (!safe) return;
                        if (xml) safe->knownPlugins.recreateFromXml(*xml);
                        safe->refreshPlugins();
                    });
            };
            auto report = std::make_shared<alien::scan::ScanReport>(alien::scan::runScan(options, session->database, session->known, &alien::scan::runChildProcess, log, *cancel, hooks));
            lastScanFile().getParentDirectory().createDirectory();
            lastScanFile().replaceWithText(report->fullText());
            juce::MessageManager::callAsync([safe, session, report] { if (safe) safe->finishScan(*session, *report); });
            return juce::ThreadPoolJob::jobHasFinished;
        };
        scanPool.addJob(std::move(job));
    }
    void finishScan(ScanSession& session, const alien::scan::ScanReport& report) {
        scanning = false; scanCancel.reset(); pluginPanel.setScanning(false);
        scanDatabase = session.database;
        if (auto xml = session.known.createXml()) knownPlugins.recreateFromXml(*xml);
        // Kept for continuity with earlier versions: a plain list of files that failed to scan.
        auto failures = pluginListFile().getSiblingFile("PluginScanFailures.txt");
        for (const auto& b : report.bundles)
            if (b.action == alien::scan::BundleReport::Action::scanned && b.status != alien::scan::Status::ok && b.status != alien::scan::Status::couldNotStart) {
                failures.getParentDirectory().createDirectory(); failures.appendText(b.bundle.getFullPathName() + "\n");
            }
        refreshPlugins();
        const bool quiet = std::exchange(startupScanRunning, false) && report.pluginsAdded == 0 && report.pluginsRemoved == 0 && !report.cancelled;
        int newFailures = 0;
        for (const auto& b : report.bundles) newFailures += b.action == alien::scan::BundleReport::Action::scanned && b.status != alien::scan::Status::ok;
        if (quiet && newFailures == 0) {
            pluginPanel.setStatus("Plugin list is up to date: " + juce::String(static_cast<int>(report.bundles.size())) + " plugin file(s) checked at startup.");
            return;
        }
        auto text = report.summary();
        if (report.failedCount() > 0) text += "\nScan plugins > Show the last scan log lists each file that failed and why. Retry plugins that failed tries them again.";
        pluginPanel.setStatus(text);
    }

    // Members (order matters: construction top to bottom) -------------------
    alien::ui::StudioLookAndFeel studioLookAndFeel;
    juce::TooltipWindow tooltipWindow{this, 650};
    // PARITY-38: declared before the engine so the audio it shares outlives the plug-in workers that read it.
    std::unique_ptr<alien::ara::Coordinator> araCoordinator{newAraCoordinator()};
    std::vector<std::uint64_t> araInstances;
    ToneEngine engine;
    alien::MidiClockSync midiClockSync;
    alien::MtcSync mtcSync;
    double mtcSelectedAt{};
    alien::capture::CaptureHistory captureHistory;   // notes played live, for Edit > Capture MIDI (MIDI-04)
    juce::AudioDeviceManager audio;
    alien::OscRemote oscRemote;
    alien::OscFeedback oscFeedback;
    alien::OscSettings oscSettings;
    struct OscFeedbackSnapshot {
        bool valid{false};
        bool playing{false};
        double bpm{0.0};
        std::vector<std::uint8_t> mute, solo;
    } oscFeedbackSnapshot;
    juce::MidiKeyboardState keyboardState;
    alien::ProjectController controller{engine};
    alien::PluginMidiLearn pluginLearn;
    alien::HoverMidiMap hoverMap;   // REQ-23
    bool hoverMapArmed{false};
    juce::String pluginLearnMessage, pluginLearnName;
    std::uint64_t pluginLearnMessageInstance{};
    alien::PluginHost pluginHost{*engine.plugins, alien::DiagnosticLog::defaultFile("plugin-host.log")};
    std::uint64_t liveRackInstance{};   // the rack instrument chosen as the live MIDI destination, or 0
    alien::PluginPanel pluginPanel;
    juce::KnownPluginList knownPlugins;
    alien::scan::ScanDatabase scanDatabase;       // what has been scanned, and what happened to each file
    alien::PluginBlocklist blocklist{alien::PluginBlocklist::defaultFile()};   // plugins that crashed while hosted
    alien::PluginLibrarySettings librarySettings{alien::PluginLibrarySettings::defaultFile()};   // folders searched for plugins (PLUGMAN-01)
    bool startupScanRunning{};
    std::unique_ptr<alien::Preflight> preflight;  // the safety check before a plugin is loaded into a project
    bool scanning{};
    std::shared_ptr<std::atomic<bool>> scanCancel;
    std::vector<int> loadedFrozen;
    std::vector<alien::InstrumentAuxRoute> loadedAuxRoutes;
    std::vector<std::pair<juce::String,std::uint64_t>> loadedRackPlugins;   // the rack instruments the host last loaded
    std::vector<alien::PluginRackState> loadedRacks; // Rack states the plugin host last loaded or captured.
    alien::PluginRackState loadedMaster;
    alien::ReturnRacks loadedReturns;
    alien::BusRacks loadedBuses;

    std::unique_ptr<juce::FileChooser> pluginChooser, relinkChooser;
    std::unique_ptr<juce::FileChooser> impulseChooser;
    std::unique_ptr<juce::FileChooser> tuningChooser;   // MIDI-09
    std::uint64_t impulseRequest{};
    alien::TopBar topBar;
    alien::ApplicationToolbar applicationToolbar;
    alien::StatusBar statusBar;
    alien::HintBar hintBar;
    alien::KeyboardDock keyboardDock{keyboardState};
    alien::StepSequencerView stepsView{controller};
    alien::PianoRollEditor pianoRoll;
    alien::SessionView sessionView{controller, engine};
    alien::ControllerDispatcher controllerDispatcher;   // P0 WS-3: mapped MIDI controls to edits
    alien::AutomationWriter automationWriter;           // P0 WS-5: armed automation lanes record mixer moves
    alien::TrackMixerPanel mixerPanel{controller, engine.tracks, engine.returns, engine.masterControls, engine.buses,
                                      &engine.crossfadePosition, &engine.cueOutput, &engine.talkback,
                                      [this] { return engine.plugins->hardware.inputCount.load(); },
                                      [this] { saveTalkbackPrefs(); }};

    alien::DevicesView devicesView{engine.midi, engine.midiOutputs};
    juce::TabbedComponent tabs{juce::TabbedButtonBar::TabsAtTop};
    alien::FxDock fxDock;
    alien::CompactWorkspace workspace{tabs, devicesView, &fxDock};
    std::uint32_t fxDockScope{};
    alien::TrackId fxDockIdentity{};
    bool fxDockEditable{};
    TypingPianoRouter typingInput{*this, keyboardState};
    juce::Component::SafePointer<juce::Component> keySource;
    alien::CommandPalette palette;                       // PARITY-23: added as a child last (constructor) so it is on top
    std::vector<alien::PluginBrowser::Entry> palettePluginChoices;  // snapshot taken when the palette opens
    juce::Component::SafePointer<juce::Component> paletteReturnFocus;   // where keyboard focus goes back to
    std::unique_ptr<alien::HintTracker> hintTracker;     // destroyed before hintBar
    bool loadingClip{}, suppressPianoRollCommit{}, wasDirty{};
    // What the piano roll edits: the selected Session clip, or a Channel Rack channel in the rack's selected pattern.
    // What the piano roll edits: the selected Session clip (the default), a Channel Rack channel,
    // or a Song placement clip (placement: its library id).
    struct RollTarget { bool rack{}; int channel{}; std::uint64_t placement{}; std::uint32_t region{}; };
    alien::MultiClipEdit multiClip;
    alien::PianoRollAuditionRouter auditions;   // where each held piano-roll preview note plays   // the Session clips the piano roll edits together, while that is on
    RollTarget rollTarget;
    int rollGesture{};                  // one undo step per piano-roll gesture
    bool rollEditRefused{};             // the roll shows an edit the project refused; put it back when the gesture ends
    int statusTicks{};
    alien::DrumSamplerPanel drumPanel;
    std::array<int, alien::MidiPadBank::size> padBankColours{0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7};
    struct PadSynthVoice {
        alien::TrackId track;
        std::uint32_t scope{};
        std::uint64_t sequence{};
    };
    std::array<PadSynthVoice, alien::MidiPadBank::size> padBankSynthVoices{};
    int padBankDrumTrack{-1}, padBankSceneOffset{};
    std::uint32_t padBankProjectScope{};
    std::uint64_t padBankMouseGeneration{};
    std::array<std::uint64_t, alien::MidiPadBank::size> padBankMouseNotes{};
    std::unique_ptr<juce::DialogWindow> padBankWindow;
    std::unique_ptr<juce::FileChooser> padBankChooser;
    alien::TimelineView timelineView{controller};
    alien::AudioToolsPanel audioTools;
    alien::ChannelRackView rackView{controller};
    bool projectBusy{}, closeAfterTake{};
    bool songPlayback{};   // "Song mode" (see setSongMode)
    bool keyboardVisible{}; // starts hidden; the toolbar piano button reveals it in any view
    std::shared_ptr<alien::DiskRecording> activeCapture;
    int takeTrack{}, takeScene{};
    std::unique_ptr<juce::FileChooser> takeFileChooser, warpSourceChooser, warpFileChooser, exportFileChooser, rackPresetChooser;
    std::unique_ptr<juce::FileChooser> sharedSnapshotChooser;
    std::unique_ptr<juce::FileChooser> backupFolderChooser;   // CLOUD-01
    std::unique_ptr<juce::FileChooser> pluginsOffChooser;
    juce::File pluginsOffFile;   // the project being opened with plugins off
    juce::File lastSharedFolder;
    juce::File externalExportEncoder;
    juce::Component::SafePointer<juce::DialogWindow> audioSettingsWindow;
    juce::Component::SafePointer<juce::DialogWindow> appearanceWindow, scriptConsoleWindow, oscSettingsWindow, plugStudioWindow, chordAssistantWindow, sessionPlayersWindow;
    juce::Component::SafePointer<juce::DocumentWindow> djModuleWindow;
    alien::dj::ModuleLoader djModule;
    alien::dj::LoadResult djLoad;
    bool djModuleFound{};
    alien::dj::DjFxChain djFx;   // declared before djAudio: it is destroyed after the audio callback is gone
    alien::dj::DjRecorder djRecorder;   // before djAudio, which feeds it
    std::unique_ptr<alien::dj::DjHostAudio> djAudio;
    alien::dj::DjTrackDecoder djDecoder;
    alien::prefs::Appearance appearance;
    alien::prefs::Talkback talkbackPrefs;
    alien::keys::Keymap keymap = alien::keys::Keymap::stock();

    void saveTalkbackPrefs() {
        talkbackPrefs.dimDb = [&] {
            const float gain = engine.talkback.dimGain.load();
            return gain > 1.0e-6f ? 20.0f * std::log10(gain) : alien::talkbackMinDimDb;
        }();
        talkbackPrefs.midiChannel = engine.talkback.midiChannel.load();
        talkbackPrefs.midiControl = engine.talkback.midiControl.load();
        talkbackPrefs.midiSource = engine.talkback.midiSource.load();
        alien::prefs::saveTalkback(talkbackPrefs, alien::prefs::talkbackFile());
    }
    struct PendingVideo { juce::File source, target, mix; double videoStart{}; };   // PARITY-43
    std::optional<PendingVideo> pendingVideo;
    std::unique_ptr<juce::FileChooser> videoExportDialog;
    std::unique_ptr<alien::VideoWindow> videoWindow;
    std::shared_ptr<std::atomic<bool>> audioWorkCancellation, exportCancellation;
    std::shared_ptr<alien::RealtimeBounce> realtimeBounce;   // what the last real-time export listened to (kept: the audio thread may still hold it)
    std::atomic<std::int64_t> deviceDropouts{0};   // the device's dropout count, for the export's worker to read
    bool realtimeExport{};   // the Song is playing for a real-time export: the transport is not the user's
    juce::ThreadPool audioWorkPool{1};
    juce::ThreadPool scanPool{1};   // plugin scans can take minutes; they must not queue behind audio-tool jobs
    bool dockingAll{};
    // Destroy windows/wrappers before the original editors, typing router and controller.
    std::array<std::unique_ptr<alien::DetachableView>,alien::ApplicationToolbar::viewCount> detachableViews;
};
