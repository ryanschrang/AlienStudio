#pragma once
#include "StudioWidgets.h"
#include "UserSynthPatch.h"

namespace alien {
class SynthPatchEditor final : public juce::Component {
public:
    using Audition = std::function<void(Patch, bool)>;
    using Save = std::function<bool(user_synth::Preset)>;
    SynthPatchEditor(user_synth::Preset initial, Audition audition, Save save, std::function<void()> stop)
        : preset(std::move(initial)), onAudition(std::move(audition)), onSave(std::move(save)), onStop(std::move(stop)) {
        setSize(460, 372);
        for (std::size_t i = 0; i < sliders.size(); ++i) {
            const auto& control = user_synth::controls[i];
            auto& slider = sliders[i];
            labels[i].setText(control.label, juce::dontSendNotification);
            slider.setName(control.label);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
            slider.setRange(control.min, control.max, control.step);
            slider.setSkewFactorFromMidPoint(control.midpoint);
            slider.setValue(preset.patch.*control.field, juce::dontSendNotification);
            const bool envelope = control.field == &Patch::attack || control.field == &Patch::decay
                || control.field == &Patch::sustain || control.field == &Patch::release;
            if (envelope) slider.setTooltip("Retriggers the audition note to hear the new envelope.");
            slider.onValueChange = [this, i, envelope] {
                preset.patch.*user_synth::controls[i].field = sliders[i].getValue();
                if (onAudition) onAudition(preset.patch, envelope);
            };
            const bool wavetable = control.field == &Patch::wtPosition;
            const bool fm = control.field == &Patch::fmRatio || control.field == &Patch::fmIndex;
            slider.setEnabled((!wavetable || preset.patch.waveform == Waveform::wavetable)
                              && (!fm || preset.patch.waveform == Waveform::fm));
            addAndMakeVisible(labels[i]);
            addAndMakeVisible(slider);
        }
        name.setName("Preset name");
        name.setInputRestrictions(64);
        name.setText(preset.name, false);
        name.setTextToShowWhenEmpty("Preset name", ui::colours::textFaint);
        addAndMakeVisible(name);
        addAndMakeVisible(status);
        for (auto* button : {&preview, &saveButton}) addAndMakeVisible(*button);
        preview.onClick = [this] { if (onAudition) onAudition(preset.patch, true); };
        saveButton.onClick = [this] {
            preset.name = name.getText().trim();
            if (!user_synth::valid(preset)) { showStatus("Enter a preset name."); return; }
            showStatus(onSave && onSave(preset) ? "Preset saved." : "Could not save this preset.");
        };
    }
    ~SynthPatchEditor() override { if (onStop) onStop(); }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        for (std::size_t i = 0; i < sliders.size(); ++i) {
            auto row = area.removeFromTop(34);
            labels[i].setBounds(row.removeFromLeft(150));
            sliders[i].setBounds(row);
        }
        auto row = area.removeFromTop(32);
        preview.setBounds(row.removeFromLeft(104));
        row.removeFromLeft(6);
        saveButton.setBounds(row.removeFromRight(104));
        row.removeFromRight(6);
        name.setBounds(row);
        status.setBounds(area);
    }

private:
    void showStatus(const juce::String& text) { status.setText(text, juce::dontSendNotification); }

    user_synth::Preset preset;
    Audition onAudition;
    Save onSave;
    std::function<void()> onStop;
    std::array<juce::Slider, user_synth::controls.size()> sliders;
    std::array<juce::Label, user_synth::controls.size()> labels;
    juce::TextEditor name;
    juce::Label status;
    juce::TextButton preview{"Audition C4"}, saveButton{"Save preset"};
};
} // namespace alien
