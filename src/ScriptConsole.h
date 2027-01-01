#pragma once

#include "UserScript.h"
#include "ProjectDiff.h"
#include "ProjectMergeView.h"
#include "WindowChrome.h"
#include "SessionProject.h"

namespace alien {

class ScriptConsole final : public juce::Component {
public:
    explicit ScriptConsole(std::function<ProjectController*()> getProject, std::function<void()> capturePlugins = {},
                           std::function<void()> rebuildPlugins = {})
        : project(std::move(getProject)), capture(std::move(capturePlugins)), rebuild(std::move(rebuildPlugins)) {
        instructions.setText("Open or paste a JSON or JavaScript script, preview its changes, then apply them in one undo step.",
                             juce::dontSendNotification);
        source.setMultiLine(true);
        source.setReturnKeyStartsNewLine(true);
        source.setTitle("Script source");
        source.setText(exampleSessionSetup(), false);

        output.setMultiLine(true);
        output.setReadOnly(true);
        output.setTitle("Script preview and results");
        for (auto* component : std::array<juce::Component*, 11>{
                 &instructions, &source, &output, &open, &save, &examples, &commands, &compare, &merge, &preview, &apply})
            addAndMakeVisible(component);

        apply.setEnabled(false);
        open.onClick = [this] { openFile(); };
        save.onClick = [this] { saveFile(); };
        compare.onClick = [this] { compareWithFile(); };
        merge.setTooltip("Combine the open project with a copy somebody else changed");
        merge.onClick = [this] { openMerge(); };
        examples.onClick = [this] { showExamples(); };
        commands.onClick = [this] {
            invalidateReview(script::describeSupportedCommands());
        };
        source.onTextChange = [this] {
            if (apply.isEnabled() && source.getText() != reviewedText) invalidateReview("Script edited. Preview it again.");
        };
        preview.onClick = [this] {
            invalidateReview({});
            auto* controller = project();
            if (controller == nullptr) {
                output.setText("Wait for the project operation or recording to finish.", false);
                return;
            }
            const auto text = source.getText();
            const auto review = script.preview(*controller, text);
            if (review.canApply) reviewedText = text;
            output.setText(review.text, false);
            apply.setEnabled(review.canApply);
        };
        apply.onClick = [this] {
            if (source.getText() != reviewedText) {
                invalidateReview("Script edited. Preview it again.");
                return;
            }
            auto* controller = project();
            if (controller == nullptr) {
                invalidateReview("Wait for the project operation or recording to finish and preview again.");
                return;
            }
            const auto result = script.apply(*controller, capture, rebuild);
            invalidateReview(result.ok ? (result.changed ? "Script applied. Use Edit > Undo Run script to revert it."
                                                         : "The project is unchanged.")
                                       : alien::script::commandError(result));
        };

        setSize(860, 520);
    }

    void resized() override {
        auto bounds = getLocalBounds().reduced(14);
        instructions.setBounds(bounds.removeFromTop(28));
        bounds.removeFromTop(8);
        auto buttons = bounds.removeFromBottom(30);
        open.setBounds(buttons.removeFromLeft(104));
        buttons.removeFromLeft(8);
        save.setBounds(buttons.removeFromLeft(104));
        buttons.removeFromLeft(8);
        examples.setBounds(buttons.removeFromLeft(100));
        buttons.removeFromLeft(8);
        commands.setBounds(buttons.removeFromLeft(100));
        buttons.removeFromLeft(8);
        compare.setBounds(buttons.removeFromLeft(96));
        buttons.removeFromLeft(8);
        merge.setBounds(buttons.removeFromLeft(90));
        apply.setBounds(buttons.removeFromRight(90));
        buttons.removeFromRight(8);
        preview.setBounds(buttons.removeFromRight(100));
        bounds.removeFromBottom(10);
        source.setBounds(bounds.removeFromTop(bounds.getHeight() * 3 / 5));
        bounds.removeFromTop(10);
        output.setBounds(bounds);
    }

private:
    static juce::String exampleRenameTrack() {
        return R"({
  "version": 1,
  "commands": [
    { "command": "RenameTrack", "args": { "track": 0, "name": "Bass" } },
    { "command": "SetTrackPan", "args": { "track": 0, "pan": -0.25 } },
    { "command": "SetTempo", "args": { "bpm": 124 } }
  ]
})";
    }

    static juce::String exampleSessionSetup() {
        return R"({
  "version": 1,
  "commands": [
    { "command": "CreateTrack", "args": {} },
    { "command": "CreateScene", "args": {} },
    { "command": "RenameScene", "args": { "scene": 0, "name": "Intro" } },
    { "command": "ColorTrack", "args": { "track": 0, "colour": 2 } },
    { "command": "SetTrackVolume", "args": { "track": 0, "gain": 0.85 } },
    { "command": "SetTrackSolo", "args": { "track": 0, "soloed": true } },
    { "command": "CreateClip", "args": { "track": 0, "scene": 0 } },
    { "command": "SetTempo", "args": { "bpm": 128 } },
    { "command": "SetLaunchQuantization", "args": { "steps": 4 } }
  ]
})";
    }

    static juce::String exampleMidiExtension() {
        return R"({
  "version": 1,
  "commands": [
    {
      "command": "InstallMidiDevice",
      "args": {
        "track": 0,
        "devices": [
          { "kind": "pitch", "on": true, "params": [12] },
          { "kind": "velocity", "on": true, "params": [40, 110, 0] }
        ]
      }
    },
    {
      "command": "MapController",
      "args": { "source": "cc", "channel": 0, "controller": 16, "target": "pan", "track": 0 }
    }
  ]
})";
    }

    bool fileDialogBusy() const { return !open.isEnabled() || !save.isEnabled() || !compare.isEnabled(); }

    // PARITY-42: what differs between a project file and the project that is open. "-" is only in the file, "+" only in the
    // open project, and "~" is a value that changed from the file's to the open project's.
    void compareWithFile() {
        if (fileDialogBusy()) return;
        if (project() == nullptr) { invalidateReview("Wait for the project operation or recording to finish."); return; }
        open.setEnabled(false);
        save.setEnabled(false);
        compare.setEnabled(false);
        chooser = std::make_unique<juce::FileChooser>("Choose a project to compare with the open one", juce::File{}, "*.alienstudio");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<ScriptConsole>(this)](const juce::FileChooser& dialog) {
                if (!safe) return;
                safe->open.setEnabled(true);
                safe->save.setEnabled(true);
                safe->compare.setEnabled(true);
                const auto file = dialog.getResult();
                if (file == juce::File{}) return;
                auto* controller = safe->project();
                if (controller == nullptr) { safe->invalidateReview("Wait for the project operation or recording to finish."); return; }
                if (!file.existsAsFile() || file.getSize() <= 0 || file.getSize() > 64 * 1024 * 1024) {
                    safe->invalidateReview("Choose a saved project file (up to 64 MiB).");
                    return;
                }
                project_diff::Result result;
                juce::String error;
                const auto open = serializeSessionProject(toProjectData(controller->document()));
                if (!project_diff::compareText(file.loadFileAsString(), open, result, error)) { safe->invalidateReview(error); return; }
                safe->invalidateReview("The open project compared with " + file.getFileName() + "\n(- only in the file, + only in the open project, ~ changed from the file's value)\n\n"
                                       + project_diff::describe(result));
            });
    }

    // PARITY-42: the open project, a copy somebody else changed and the version both started from, merged into a new file.
    void openMerge() {
        if (mergeWindow) { mergeWindow->toFront(true); return; }
        auto view = std::make_unique<ProjectMergeView>([getProject = project] {
            auto* controller = getProject();
            SessionProjectData data;   // with the live mixer and plug-in settings, as a save would take them
            if (controller == nullptr || !controller->snapshotSession(data)) return project_merge::Side{};
            return project_merge::Side{controller->currentFile(), serializeSessionProject(data)};
        });
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(view.release());
        options.dialogTitle = "Merge projects";
        options.dialogBackgroundColour = ui::colours::surface;
        options.componentToCentreAround = this;
        options.useNativeTitleBar = true;
        options.resizable = true;
        mergeWindow = ui::launchThemedDialog(options);
    }

    void openFile() {
        if (fileDialogBusy()) return;
        open.setEnabled(false);
        save.setEnabled(false);
        chooser = std::make_unique<juce::FileChooser>("Open Alien Studio script", juce::File{}, "*.alienscript;*.js;*.json");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<ScriptConsole>(this)](const juce::FileChooser& dialog) {
                if (!safe) return;
                safe->open.setEnabled(true);
                safe->save.setEnabled(true);
                const auto file = dialog.getResult();
                if (file == juce::File{}) return;
                juce::String text;
                const auto result = script::readScriptFile(file, text);
                if (result.wasOk()) safe->source.setText(text, false);
                safe->invalidateReview(result.wasOk() ? juce::String("Script loaded. Preview it before applying.")
                                                       : result.getErrorMessage());
            });
    }

    void saveFile() {
        if (fileDialogBusy()) return;
        open.setEnabled(false);
        save.setEnabled(false);
        chooser = std::make_unique<juce::FileChooser>("Save Alien Studio script", juce::File{}, "*.alienscript;*.js;*.json");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe = juce::Component::SafePointer<ScriptConsole>(this)](const juce::FileChooser& dialog) {
                if (!safe) return;
                safe->open.setEnabled(true);
                safe->save.setEnabled(true);
                auto file = dialog.getResult();
                if (file == juce::File{}) return;
                if (file.getFileExtension().isEmpty()) file = file.withFileExtension(script::isJavaScript(safe->source.getText()) ? "js" : "alienscript");
                const auto result = script::writeScriptFile(file, safe->source.getText());
                safe->output.setText(result.wasOk() ? ("Saved " + file.getFileName()) : result.getErrorMessage(), false);
            });
    }

    void showExamples() {
        juce::PopupMenu menu;
        menu.addItem(1, "Session setup (tracks, scene, clip)");
        menu.addItem(2, "Rename, pan and tempo");
        menu.addItem(3, "MIDI device and controller map");
        menu.addSeparator();
        menu.addItem(4, "JavaScript: drum pattern");
        menu.addItem(5, "JavaScript: number, pan and colour the tracks");
        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&examples),
            [safe = juce::Component::SafePointer<ScriptConsole>(this)](int selected) {
                if (!safe || selected == 0) return;
                juce::String text;
                if (selected == 1) text = exampleSessionSetup();
                else if (selected == 2) text = exampleRenameTrack();
                else if (selected == 3) text = exampleMidiExtension();
                else if (selected == 4) text = script::exampleDrumPatternProgram();
                else if (selected == 5) text = script::exampleTrackSetupProgram();
                safe->source.setText(text, false);
                safe->invalidateReview("Example loaded. Preview it before applying.");
            });
    }

    void invalidateReview(const juce::String& message) {
        script.clear();
        reviewedText.clear();
        apply.setEnabled(false);
        output.setText(message, false);
    }

    std::function<ProjectController*()> project;
    std::function<void()> capture, rebuild;
    script::UserScript script;
    juce::String reviewedText;
    juce::Label instructions;
    juce::TextEditor source, output;
    juce::TextButton open{"Open script..."}, save{"Save script..."}, examples{"Examples"},
        commands{"Commands"}, compare{"Compare..."}, merge{"Merge..."}, preview{"Preview"}, apply{"Apply"};
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Component::SafePointer<juce::DialogWindow> mergeWindow;
};

} // namespace alien
