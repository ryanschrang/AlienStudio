#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../AudioImportFormats.h"
#include "../CommandEngine.h"
#include "../DrumSampler.h"
#include "../LaunchpadX.h"
#include "../MidiPadBank.h"
#include "../MidiPadBankPanel.h"
#include "../ProjectController.h"
#include "../StudioTheme.h"
#include "../ToneEngine.h"
#include "../WindowChrome.h"
#include <array>
#include <functional>
#include <memory>

namespace alien {

// UISCALE-08: the MIDI Pad Bank, moved out of MainComponent.h. It owns the Pad Bank window, the pad colours and MIDI
// assignments (PadBank.xml in the application-data folder), and the notes a pad is holding. The main window gives it
// the pad bank the MIDI input fills, the project and the engine, and answers the few things it cannot know through Host.
class PadBankCoordinator final {
public:
    // What the rest of the application does for the Pad Bank. Every member is set before the first call.
    struct Host {
        std::function<bool()> projectBusy;                                      // a save, import or export is running
        std::function<void(const juce::String&)> status;                        // one line on the status bar
        std::function<launchpad_x::ClipState(int track, int scene)> clipState;  // what a Session slot holds
        std::function<void(int track, int scene)> launchSessionClip;            // shows the Session view and launches the slot
        std::function<void(int track)> routeDrums;                              // live MIDI plays this track's drum pads (-1: none)
        std::function<void(int track, int pad)> hitDrum;                        // auditions one drum pad
        std::function<juce::String()> connectMpk, connectMpd218, connectFlkey;   // find a pad controller; the answer is shown in the window
        juce::Component* dialogParent{};                                        // the window is centred on it
    };

    PadBankCoordinator(MidiPadBank& padBank, ProjectController& projectController, ToneEngine& toneEngine)
        : pads(padBank), controller(projectController), engine(toneEngine) {}
    ~PadBankCoordinator() { masterReference.clear(); }

    Host host;

    // Closes the window and any open file dialog. Called before the audio device goes.
    void closeWindows() { padBankWindow.reset(); padBankChooser.reset(); }
    bool windowOpen() const noexcept { return padBankWindow != nullptr && padBankWindow->isVisible(); }
    const std::array<int, MidiPadBank::size>& colours() const noexcept { return padBankColours; }
    int firstScene() const noexcept { return padBankSceneOffset; }

    static juce::File padBankSettingsFile() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("Alien Studio/PadBank.xml");
    }

    void loadSettings() {
        auto& bank = pads;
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
        const auto& bank = pads;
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
        host.status("Could not save Pad Bank colors and MIDI assignments.");
    }

    void show() {
        if (padBankWindow == nullptr) {
            auto panel = std::make_unique<alien::MidiPadBankPanel>(pads, padBankColours);
            panel->onMode = [this, padPanel = panel.get()](alien::MidiPadBank::Mode mode) {
                auto& bank = pads;
                if (bank.getMode() == alien::MidiPadBank::Mode::drums && mode != alien::MidiPadBank::Mode::drums
                    && engine.liveDrumTrack.load() == padBankDrumTrack) host.routeDrums(-1);
                if (mode == alien::MidiPadBank::Mode::drums) {
                    padBankDrumTrack = controller.document().selectedTrack;
                    host.routeDrums(padBankDrumTrack);
                } else if (mode == alien::MidiPadBank::Mode::clips) {
                    padPanel->setFirstScene(controller.document().selectedScene);
                }
                bank.setMode(mode);
                tick();
            };
            panel->onFirstScene = [this](int offset) {
                padBankSceneOffset = offset;
                pads.clearPending();
            };
            panel->onUseSelectedScene = [this, padPanel = panel.get()] {
                padPanel->setFirstScene(controller.document().selectedScene);
                tick();
            };
            panel->onBrowse = [this](int pad) { browsePadSample(pad); };
            panel->onPlay = [this](int pad) {
                const auto mode = pads.getMode();
                if (mode == alien::MidiPadBank::Mode::clips) launchPadClip(pad);
                else if (mode == alien::MidiPadBank::Mode::synth) playSynthPad(pad, 0.8f);
                else if (mode == alien::MidiPadBank::Mode::drums && controller.isRecording()) recordMousePad(pad);
                else host.hitDrum(controller.document().selectedTrack, pad);
            };
            panel->onSave = [this] { savePadBankSettings(); };
            panel->onConnectMpk = [this] { return host.connectMpk(); };
            panel->onConnectMpd = [this] { return host.connectMpd218(); };
            panel->onConnectFlkey = [this] { return host.connectFlkey(); };
            const auto& project = controller.document();
            using Mode = alien::MidiPadBank::Mode;
            using ClipState = alien::launchpad_x::ClipState;
            const auto selected = host.clipState(project.selectedTrack, project.selectedScene);
            const auto initial = selected != ClipState::empty && selected != ClipState::offline ? Mode::clips
                : project.tracks[project.selectedTrack].settings.instrument == 1 ? Mode::drums : Mode::synth;
            panel->setMode(initial);
            panel->onMode(initial);
            juce::DialogWindow::LaunchOptions options;
            options.dialogTitle = "MIDI Pad Bank";
            options.dialogBackgroundColour = alien::ui::colours::surface;
            options.componentToCentreAround = host.dialogParent;
            options.useNativeTitleBar = true;
            options.escapeKeyTriggersCloseButton = true;
            options.resizable = false;
            options.content.setOwned(panel.release());
            padBankWindow.reset(options.create());
        }
        padBankWindow->setVisible(true);
        alien::ui::applyBrandTitleBar(*padBankWindow);
        padBankWindow->toFront(true);
        tick();
    }

    void browsePadSample(int pad) {
        if (projectBusy() || controller.isBusy() || controller.isRecording()) return;
        const auto& doc = controller.document();
        const auto scope = doc.identityScope;
        const auto track = doc.trackId(alien::TrackRole::session, doc.selectedTrack);
        const auto mode = pads.getMode();
        if (mode == alien::MidiPadBank::Mode::synth) return;
        const bool clipMode = mode == alien::MidiPadBank::Mode::clips;
        const int row = doc.selectedTrack, scene = padBankSceneOffset + pad;
        if (clipMode && (!doc.isValidCell(row, scene) || doc.cellClip(row, scene))) {
            host.status("Choose a pad assigned to an empty Session slot.");
            return;
        }
        const auto sceneId = clipMode ? doc.scenes[scene].id : 0;
        padBankChooser = std::make_unique<juce::FileChooser>("Load audio into pad " + juce::String(pad + 1),
            juce::File{}, alien::audio_import::wildcard);
        juce::WeakReference<PadBankCoordinator> safe(this);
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
        if (generation != 0) engine.notes.push(note, 0.0f, juce::Time::getMillisecondCounterHiRes());
        generation = ++padBankMouseGeneration;
        engine.notes.push(note, 0.8f, juce::Time::getMillisecondCounterHiRes());
        juce::WeakReference<PadBankCoordinator> safe(this);
        juce::Timer::callAfterDelay(65, [safe, pad, note, pressed = generation] {
            if (safe && safe->padBankMouseNotes[pad] == pressed) {
                safe->padBankMouseNotes[pad] = 0;
                safe->engine.notes.push(note, 0.0f, juce::Time::getMillisecondCounterHiRes());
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
        if (projectBusy() || controller.isBusy() || pad < 0 || pad >= pads.count()) return;
        const auto& doc = controller.document();
        const int row = doc.selectedTrack;
        if (row < 0 || row >= doc.trackCount()) return;
        releaseSynthPad(pad);
        const auto sequence = ++padBankMouseGeneration;
        padBankSynthVoices[pad] = {doc.trackId(alien::TrackRole::session, row), doc.identityScope, sequence};
        engine.trackAuditions.push(ToneEngine::trackAuditionEvent(row, alien::MidiPadBank::synthNote(pad)), velocity);
        juce::WeakReference<PadBankCoordinator> safe(this);
        juce::Timer::callAfterDelay(180, [safe, pad, sequence] {
            if (safe && safe->padBankSynthVoices[pad].sequence == sequence) safe->releaseSynthPad(pad);
        });
    }

    void launchPadClip(int pad) {
        if (projectBusy() || controller.isBusy() || pad < 0 || pad >= pads.count()) return;
        const int track = controller.document().selectedTrack;
        const int scene = padBankSceneOffset + pad;
        using State = alien::launchpad_x::ClipState;
        const auto state = host.clipState(track, scene);
        if (state == State::empty || state == State::offline) {
            host.status(state == State::empty ? "This pad has an empty Session slot." : "This pad's audio is offline.");
            return;
        }
        host.launchSessionClip(track, scene);
    }

    // The main timer's part: learned pads, pads played from MIDI, and the window's labels.
    void tick() {
        using Mode = alien::MidiPadBank::Mode;
        auto& bank = pads;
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
            host.routeDrums(track);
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
                      !projectBusy() && !controller.isBusy() && !controller.isRecording()
                          && !controller.isTrackFrozen(track), hits);
    }


private:
    bool projectBusy() const { return host.projectBusy && host.projectBusy(); }

    MidiPadBank& pads;   // owned by the MIDI input panel; the audio thread fills it
    ProjectController& controller;
    ToneEngine& engine;
    std::array<int, MidiPadBank::size> padBankColours{0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2, 3, 4, 5, 6, 7};
    struct PadSynthVoice {
        TrackId track;
        std::uint32_t scope{};
        std::uint64_t sequence{};
    };
    std::array<PadSynthVoice, MidiPadBank::size> padBankSynthVoices{};
    int padBankDrumTrack{-1}, padBankSceneOffset{};
    std::uint32_t padBankProjectScope{};
    std::uint64_t padBankMouseGeneration{};
    std::array<std::uint64_t, MidiPadBank::size> padBankMouseNotes{};
    std::unique_ptr<juce::DialogWindow> padBankWindow;
    std::unique_ptr<juce::FileChooser> padBankChooser;
    JUCE_DECLARE_WEAK_REFERENCEABLE(PadBankCoordinator)
};

}  // namespace alien
