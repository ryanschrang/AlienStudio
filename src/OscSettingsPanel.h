#pragma once
// PARITY-19 slice 2: Settings UI for OSC listen + feedback. Edits apply when Apply is pressed; machine-local only.
#include "OscRemote.h"
#include "StudioTheme.h"
#include "UiLocale.h"

namespace alien {

class OscSettingsPanel final : public juce::Component {
public:
    // Called after a successful save with the settings that were written. Caller starts/stops listen + feedback.
    std::function<void(const OscSettings&)> onApplied;
    // Live listen/feedback status text from the app (listening port, bind failure, feedback peer, etc.).
    void setRuntimeStatus(const juce::String& text) {
        runtime.setText(text, juce::dontSendNotification);
    }

    explicit OscSettingsPanel(OscSettings initial)
        : settings(std::move(initial)) {
        auto styleLabel = [](juce::Label& label, const juce::String& text) {
            label.setText(text, juce::dontSendNotification);
            label.setJustificationType(juce::Justification::centredLeft);
        };
        styleLabel(title, locale::tr(locale::Id::oscSettingsTitle));
        title.setFont(ui::font(16.0f));
        addAndMakeVisible(title);

        enableListen.setButtonText(locale::tr(locale::Id::oscEnableListen));
        enableListen.setName(locale::tr(locale::Id::oscEnableListen));
        enableListen.setToggleState(settings.enabled, juce::dontSendNotification);
        addAndMakeVisible(enableListen);

        styleLabel(portLabel, locale::tr(locale::Id::oscListenPort));
        addAndMakeVisible(portLabel);
        portEditor.setName(locale::tr(locale::Id::oscListenPort));
        portEditor.setInputRestrictions(5, "0123456789");
        portEditor.setText(juce::String(settings.port), juce::dontSendNotification);
        addAndMakeVisible(portEditor);

        enableFeedback.setButtonText(locale::tr(locale::Id::oscEnableFeedback));
        enableFeedback.setName(locale::tr(locale::Id::oscEnableFeedback));
        enableFeedback.setToggleState(settings.feedbackEnabled, juce::dontSendNotification);
        addAndMakeVisible(enableFeedback);

        styleLabel(hostLabel, locale::tr(locale::Id::oscFeedbackHost));
        addAndMakeVisible(hostLabel);
        hostEditor.setName(locale::tr(locale::Id::oscFeedbackHost));
        hostEditor.setText(settings.feedbackHost, juce::dontSendNotification);
        addAndMakeVisible(hostEditor);

        styleLabel(feedbackPortLabel, locale::tr(locale::Id::oscFeedbackPort));
        addAndMakeVisible(feedbackPortLabel);
        feedbackPortEditor.setName(locale::tr(locale::Id::oscFeedbackPort));
        feedbackPortEditor.setInputRestrictions(5, "0123456789");
        feedbackPortEditor.setText(juce::String(settings.feedbackPort), juce::dontSendNotification);
        addAndMakeVisible(feedbackPortEditor);

        enableClockFollow.setButtonText(locale::tr(locale::Id::oscEnableClockFollow));
        enableClockFollow.setName(locale::tr(locale::Id::oscEnableClockFollow));
        enableClockFollow.setToggleState(settings.clockFollowEnabled, juce::dontSendNotification);
        addAndMakeVisible(enableClockFollow);

        styleLabel(clockHint, locale::tr(locale::Id::oscClockHint));
        clockHint.setColour(juce::Label::textColourId, ui::colours::textDim);
        clockHint.setFont(ui::font(12.0f));
        addAndMakeVisible(clockHint);

        applyButton.setButtonText(locale::tr(locale::Id::oscApply));
        applyButton.setName(locale::tr(locale::Id::oscApply));
        applyButton.onClick = [this] { apply(); };
        addAndMakeVisible(applyButton);

        styleLabel(hint, locale::tr(locale::Id::oscSecurityHint));
        hint.setColour(juce::Label::textColourId, ui::colours::textDim);
        hint.setFont(ui::font(12.0f));
        addAndMakeVisible(hint);

        styleLabel(runtime, {});
        runtime.setName("OSC runtime status");
        runtime.setColour(juce::Label::textColourId, ui::colours::textDim);
        addAndMakeVisible(runtime);

        styleLabel(formStatus, {});
        formStatus.setName("OSC form status");
        addAndMakeVisible(formStatus);

        setSize(480, 420);
    }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }

    void resized() override {
        auto area = getLocalBounds().reduced(16);
        title.setBounds(area.removeFromTop(24));
        area.removeFromTop(12);
        enableListen.setBounds(area.removeFromTop(28));
        area.removeFromTop(6);
        auto row = area.removeFromTop(28);
        portLabel.setBounds(row.removeFromLeft(120));
        portEditor.setBounds(row.removeFromLeft(100));
        area.removeFromTop(14);
        enableFeedback.setBounds(area.removeFromTop(28));
        area.removeFromTop(6);
        row = area.removeFromTop(28);
        hostLabel.setBounds(row.removeFromLeft(120));
        hostEditor.setBounds(row.removeFromLeft(200));
        area.removeFromTop(6);
        row = area.removeFromTop(28);
        feedbackPortLabel.setBounds(row.removeFromLeft(120));
        feedbackPortEditor.setBounds(row.removeFromLeft(100));
        area.removeFromTop(14);
        enableClockFollow.setBounds(area.removeFromTop(28));
        area.removeFromTop(4);
        clockHint.setBounds(area.removeFromTop(36));
        area.removeFromTop(12);
        applyButton.setBounds(area.removeFromTop(28).removeFromLeft(120));
        area.removeFromTop(10);
        formStatus.setBounds(area.removeFromTop(24));
        area.removeFromTop(6);
        runtime.setBounds(area.removeFromTop(36));
        area.removeFromTop(6);
        hint.setBounds(area.removeFromTop(48));
    }

private:
    void apply() {
        OscSettings next = settings;
        next.enabled = enableListen.getToggleState();
        next.feedbackEnabled = enableFeedback.getToggleState();
        next.clockFollowEnabled = enableClockFollow.getToggleState();
        next.port = portEditor.getText().getIntValue();
        next.feedbackPort = feedbackPortEditor.getText().getIntValue();
        next.feedbackHost = hostEditor.getText().trim();

        if (!OscSettings::validPort(next.port)) {
            formStatus.setText(locale::tr(locale::Id::oscBadListenPort), juce::dontSendNotification);
            return;
        }
        if (!OscSettings::validHost(next.feedbackHost)) {
            formStatus.setText(locale::tr(locale::Id::oscBadHost), juce::dontSendNotification);
            return;
        }
        if (!OscSettings::validPort(next.feedbackPort)) {
            formStatus.setText(locale::tr(locale::Id::oscBadFeedbackPort), juce::dontSendNotification);
            return;
        }
        if (next.enabled && next.feedbackEnabled && next.port == next.feedbackPort
            && (next.feedbackHost == "127.0.0.1" || next.feedbackHost.equalsIgnoreCase("localhost"))) {
            formStatus.setText(locale::tr(locale::Id::oscSamePortWarning), juce::dontSendNotification);
            return;
        }
        if (!saveOscSettings(oscSettingsFile(), next)) {
            formStatus.setText(locale::tr(locale::Id::oscSaveFailed), juce::dontSendNotification);
            return;
        }
        settings = next;
        formStatus.setText(locale::tr(locale::Id::oscSaved), juce::dontSendNotification);
        if (onApplied) onApplied(settings);
    }

    OscSettings settings;
    juce::Label title, portLabel, hostLabel, feedbackPortLabel, clockHint, hint, runtime, formStatus;
    juce::ToggleButton enableListen, enableFeedback, enableClockFollow;
    juce::TextEditor portEditor, hostEditor, feedbackPortEditor;
    juce::TextButton applyButton;
};

}
