#pragma once

#include "UserScript.h"

namespace alien {

class ScriptConsole final : public juce::Component {
public:
    explicit ScriptConsole(std::function<ProjectController*()> getProject)
        : project(std::move(getProject)) {
        instructions.setText("Open or paste a script, preview its changes, then apply them in one undo step.",
                             juce::dontSendNotification);
        source.setMultiLine(true);
        source.setReturnKeyStartsNewLine(true);
        source.setTitle("Script source");
        source.setText(R"({
  "version": 1,
  "commands": [
    { "command": "RenameTrack", "args": { "track": 0, "name": "Bass" } }
  ]
})", false);

        output.setMultiLine(true);
        output.setReadOnly(true);
        output.setTitle("Script preview and results");
        for (auto* component : std::array<juce::Component*, 6>{&instructions, &source, &output, &open, &preview, &apply})
            addAndMakeVisible(component);

        apply.setEnabled(false);
        open.onClick = [this] { openFile(); };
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
            const auto result = script.apply(*controller);
            invalidateReview(result.ok ? (result.changed ? "Script applied. Use Edit > Undo Run script to revert it."
                                                         : "The project is unchanged.")
                                       : alien::script::commandError(result));
        };

        setSize(700, 490);
    }

    void resized() override {
        auto bounds = getLocalBounds().reduced(14);
        instructions.setBounds(bounds.removeFromTop(28));
        bounds.removeFromTop(8);
        auto buttons = bounds.removeFromBottom(30);
        open.setBounds(buttons.removeFromLeft(116));
        apply.setBounds(buttons.removeFromRight(90));
        buttons.removeFromRight(8);
        preview.setBounds(buttons.removeFromRight(100));
        bounds.removeFromBottom(10);
        source.setBounds(bounds.removeFromTop(bounds.getHeight() * 3 / 5));
        bounds.removeFromTop(10);
        output.setBounds(bounds);
    }

private:
    void openFile() {
        open.setEnabled(false);
        chooser = std::make_unique<juce::FileChooser>("Open Alien Studio script", juce::File{}, "*.alienscript;*.json");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<ScriptConsole>(this)](const juce::FileChooser& dialog) {
                if (!safe) return;
                safe->open.setEnabled(true);
                const auto file = dialog.getResult();
                if (file == juce::File{}) return;
                juce::String text;
                const auto result = script::readScriptFile(file, text);
                if (result.wasOk()) safe->source.setText(text, false);
                safe->invalidateReview(result.wasOk() ? juce::String("Script loaded. Preview it before applying.")
                                                       : result.getErrorMessage());
            });
    }

    void invalidateReview(const juce::String& message) {
        script.clear();
        reviewedText.clear();
        apply.setEnabled(false);
        output.setText(message, false);
    }

    std::function<ProjectController*()> project;
    script::UserScript script;
    juce::String reviewedText;
    juce::Label instructions;
    juce::TextEditor source, output;
    juce::TextButton open{"Open script..."}, preview{"Preview"}, apply{"Apply"};
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace alien
