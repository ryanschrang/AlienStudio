#pragma once
#include "BeaconSkin.h"
#include "BinaryPulsarSkin.h"
#include "CropCircleSkin.h"
#include "SaucerDrumSkin.h"
#include "CropLineSkin.h"
#include "MonolithSkin.h"
#include "FormationSkin.h"
#include "DebrisFieldSkin.h"
#include "MothershipSkin.h"
#include "StudioWidgets.h"
#include "TractorBeamSkin.h"
#include "UserSynthPatch.h"
#include "WavetableImport.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace alien {
// INST-03 part 2: the 64 harmonic levels of one wavetable frame, drawn with the mouse. `onEdited` fires when a stroke ends.
class HarmonicBars final : public juce::Component {
public:
    std::function<void()> onEdited;
    std::array<float, wavetable::userHarmonics> levels{};
    HarmonicBars() { setName("Wavetable harmonics"); }
    void paint(juce::Graphics& g) override {
        if (dynamic_cast<synthstation::PartLook*>(&getLookAndFeel()) != nullptr) {   // in the Field Station case
            tractorbeam::paintBars(g, getLocalBounds().toFloat(), getLocalBounds().toFloat().reduced(2.0f), levels, getProperties()["asleep"]);
            return;
        }
        g.fillAll(ui::colours::inset);
        const auto area = getLocalBounds().toFloat().reduced(2.0f);
        const float width = area.getWidth() / wavetable::userHarmonics;
        g.setColour(ui::colours::accent);
        for (int h = 0; h < wavetable::userHarmonics; ++h) {
            const float height = area.getHeight() * levels[static_cast<std::size_t>(h)];
            g.fillRect(area.getX() + h * width + 0.5f, area.getBottom() - height, std::max(1.0f, width - 1.0f), height);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override { last = -1; draw(e); }
    void mouseDrag(const juce::MouseEvent& e) override { draw(e); }
    void mouseUp(const juce::MouseEvent&) override { if (onEdited) onEdited(); }
    // Sets harmonic `h` (0-based) to `level`; used by the mouse and by tests.
    void set(int h, float level) {
        if (h >= 0 && h < wavetable::userHarmonics) levels[static_cast<std::size_t>(h)] = std::clamp(level, 0.0f, 1.0f);
        repaint();
    }
private:
    void draw(const juce::MouseEvent& e) {
        const auto area = getLocalBounds().toFloat().reduced(2.0f);
        const int h = std::clamp(static_cast<int>((e.position.x - area.getX()) / area.getWidth() * wavetable::userHarmonics), 0, wavetable::userHarmonics - 1);
        const float level = std::clamp(1.0f - (e.position.y - area.getY()) / area.getHeight(), 0.0f, 1.0f);
        const int from = last < 0 ? h : last;   // fill any bars a fast drag skipped
        for (int i = std::min(from, h); i <= std::max(from, h); ++i) set(i, level);
        last = h;
    }
    int last{-1};
};

class SynthPatchEditor final : public juce::Component {
public:
    using Audition = std::function<void(Patch, bool)>;
    using Save = std::function<bool(user_synth::Preset)>;
    SynthPatchEditor(user_synth::Preset initial, Audition audition, Save save, std::function<void()> stop)
        : preset(std::move(initial)), onAudition(std::move(audition)), onSave(std::move(save)), onStop(std::move(stop)) {
        int visibleRows = 0;
        for (std::size_t i = 0; i < sliders.size(); ++i) {
            const auto& control = user_synth::controls[i];
            if (!control.appliesTo(preset.patch)) continue;
            if (!user_synth::isModulationKey(control.key)) ++visibleRows;   // the LFOs and matrix share rows below
            auto& slider = sliders[i];
            labels[i].setText(control.label, juce::dontSendNotification);
            slider.setName(control.label);
            slider.setSliderStyle(juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
            slider.setRange(control.min, control.max, control.step);
            slider.setSkewFactorFromMidPoint(control.midpoint);
            slider.setValue(preset.patch.*control.field, juce::dontSendNotification);
            if (control.retrigger) slider.setTooltip("Retriggers the audition note to hear this change.");
            slider.onValueChange = [this, i] {
                const auto& edited = user_synth::controls[i];
                preset.patch.*edited.field = sliders[i].getValue();
                changed(edited.retrigger);
            };
            if (!user_synth::isModulationKey(control.key)) addAndMakeVisible(labels[i]);
            addAndMakeVisible(slider);
        }
        for (std::size_t i = 0; i < choices.size(); ++i) {   // INST-05: whole-number choices, such as the struck material
            const auto& control = user_synth::intControls[i];
            if (!control.appliesTo(preset.patch)) continue;
            const bool inMatrix = user_synth::isModulationKey(control.key);
            if (!inMatrix) ++visibleRows;
            choiceLabels[i].setText(control.label, juce::dontSendNotification);
            auto& box = choices[i];
            box.setName(control.label);
            for (int option = control.min; option <= control.max; ++option) box.addItem(choiceName(i, option), option - control.min + 1);
            box.setSelectedId(preset.patch.*control.field - control.min + 1, juce::dontSendNotification);
            box.setTooltip("Retriggers the audition note to hear this change.");
            box.onChange = [this, i] {
                const auto& edited = user_synth::intControls[i];
                preset.patch.*edited.field = choices[i].getSelectedId() - 1 + edited.min;
                if (std::string_view(edited.key) == "fmAlgorithm") listOperators();   // 4 or 6 operators
                changed(true);
            };
            if (!inMatrix) addAndMakeVisible(choiceLabels[i]);
            addAndMakeVisible(box);
        }
        for (std::size_t row = 0; row < matrixLabels.size(); ++row) {   // PARITY-15: two LFO rows and four matrix rows
            ++visibleRows;
            matrixLabels[row].setText(row < 2 ? "LFO " + juce::String(row + 1) : "Mod " + juce::String(row - 1), juce::dontSendNotification);
            addAndMakeVisible(matrixLabels[row]);
        }
        if (user_synth::usesLevels(preset.patch)) {   // INST-04: drawbar levels of the first eight harmonics
            for (std::size_t k = 0; k < levelSliders.size(); ++k) {
                ++visibleRows;
                auto& slider = levelSliders[k];
                levelLabels[k].setText("Harmonic " + juce::String(k + 1) + (k == 0 ? " (fundamental)" : juce::String{}), juce::dontSendNotification);
                slider.setName("Harmonic " + juce::String(k + 1) + " level");
                slider.setSliderStyle(juce::Slider::LinearHorizontal);
                slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
                slider.setRange(0.0, 1.0, 0.001);
                slider.setValue(preset.patch.addLevels[k], juce::dontSendNotification);
                slider.setTooltip("Retriggers the audition note to hear this change.");
                slider.onValueChange = [this, k] {
                    preset.patch.addLevels[k] = static_cast<float>(levelSliders[k].getValue());
                    changed(true);
                };
                addAndMakeVisible(levelLabels[k]);
                addAndMakeVisible(slider);
            }
        }
        if (preset.patch.waveform == Waveform::wavetable) {   // INST-03 part 2: user wavetables
            const auto* current = wavetable::userTables().get(preset.patch.wtUser);
            if (current != nullptr) { working = current->harmonics; workingFrames = current->frames; }
            else { working.fill(0.0f); working[0] = 1.0f; workingFrames = 1; }
            tableLabel.setName("Wavetable source");
            importButton.setName("Import wavetable"); builtInButton.setName("Built-in wavetable");
            addFrameButton.setName("Add wavetable frame"); removeFrameButton.setName("Remove wavetable frame");
            importButton.setTooltip("Read a WAV file as a wavetable: a single cycle, or several 2048-sample cycles one after another.");
            builtInButton.setTooltip("Go back to the built-in table (sine, triangle, saw, square, pulse).");
            frameSlider.setName("Wavetable frame");
            frameSlider.setSliderStyle(juce::Slider::LinearHorizontal);
            frameSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 40, 22);
            frameSlider.setRange(1, wavetable::userMaxFrames, 1);
            frameSlider.onValueChange = [this] { shownFrame = static_cast<int>(frameSlider.getValue()) - 1; showFrame(); };
            bars.onEdited = [this] { storeShownFrame(); commitTable(); };
            importButton.onClick = [this] { chooseWavetable(); };
            builtInButton.onClick = [this] { useBuiltIn(); };
            addFrameButton.onClick = [this] { addFrame(); };
            removeFrameButton.onClick = [this] { removeFrame(); };
            for (auto* c : std::initializer_list<juce::Component*>{&tableLabel, &importButton, &builtInButton, &frameSlider, &addFrameButton, &removeFrameButton, &bars})
                addAndMakeVisible(*c);
            showFrame(); updateTableLabel();
            tableHeight = 34 + 34 + 124;
        }
        if (preset.patch.waveform == Waveform::operators) {   // INST-04: one operator's settings at a time
            operatorBox.setName("FM operator");
            operatorLabel.setText("Operator", juce::dontSendNotification);
            operatorBox.onChange = [this] { showOperator(operatorBox.getSelectedId() - 1); };
            for (std::size_t k = 0; k < operatorSliders.size(); ++k) {
                const auto& control = user_synth::operatorControls[k];
                auto& slider = operatorSliders[k];
                operatorLabels[k].setText(juce::String(control.label).fromFirstOccurrenceOf("Operator ", false, false), juce::dontSendNotification);
                slider.setName(control.label);
                slider.setSliderStyle(juce::Slider::LinearHorizontal);
                slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 22);
                slider.setRange(control.min, control.max, control.step);
                if (control.min >= 0) slider.setSkewFactorFromMidPoint(control.midpoint);
                slider.setTooltip("Retriggers the audition note to hear this change.");
                slider.onValueChange = [this, k] {
                    preset.patch.fmOps[static_cast<std::size_t>(shownOperator)].*user_synth::operatorControls[k].field = operatorSliders[k].getValue();
                    changed(true);
                };
                addAndMakeVisible(operatorLabels[k]);
                addAndMakeVisible(slider);
            }
            addAndMakeVisible(operatorLabel);
            addAndMakeVisible(operatorBox);
            listOperators();
            tableHeight = static_cast<int>(operatorSliders.size() + 1) * 34;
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
        if (auto page = ui::stationFaces ? stationPage(preset.patch) : nullptr) wear(std::move(page));
        else setSize(460, visibleRows * 34 + 82 + tableHeight);
    }
    ~SynthPatchEditor() override { if (onStop) onStop(); }

    void paint(juce::Graphics& g) override { if (face) face->paint(g); }
    void lookAndFeelChanged() override { if (face) face->followTheme(); }
    void mouseMove(const juce::MouseEvent& e) override {
        if (face) setMouseCursor(face->targetAt(e.position) >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown(const juce::MouseEvent& e) override { if (face) face->press(e.position); }
    // The Field Station case round this window's controls, or null in the standard window.
    synthstation::Desk* desk() noexcept { return face.get(); }

    void resized() override {
        if (face) { face->resized(); return; }
        auto area = getLocalBounds().reduced(12);
        for (std::size_t i = 0; i < sliders.size(); ++i) {
            if (!sliders[i].isVisible() || user_synth::isModulationKey(user_synth::controls[i].key)) continue;
            auto row = area.removeFromTop(34);
            labels[i].setBounds(row.removeFromLeft(150));
            sliders[i].setBounds(row);
        }
        for (std::size_t i = 0; i < choices.size(); ++i) {
            if (!choices[i].isVisible() || user_synth::isModulationKey(user_synth::intControls[i].key)) continue;
            auto row = area.removeFromTop(34);
            choiceLabels[i].setBounds(row.removeFromLeft(150));
            choices[i].setBounds(row.reduced(0, 3));
        }
        for (std::size_t k = 0; k < levelSliders.size(); ++k) {
            if (!levelSliders[k].isVisible()) continue;
            auto levelRow = area.removeFromTop(34);
            levelLabels[k].setBounds(levelRow.removeFromLeft(150));
            levelSliders[k].setBounds(levelRow);
        }
        for (std::size_t n = 0; n < matrixLabels.size(); ++n) {
            auto row = area.removeFromTop(34);
            matrixLabels[n].setBounds(row.removeFromLeft(56));
            const auto number = juce::String(n < 2 ? n + 1 : n - 1);
            if (n < 2) {   // shape, then rate
                choiceFor("lfo" + number + "Shape").setBounds(row.removeFromLeft(110).reduced(0, 3));
                row.removeFromLeft(6);
                sliderFor("lfo" + number + "Rate").setBounds(row);
            } else {   // source, target, then amount
                choiceFor("modSource" + number).setBounds(row.removeFromLeft(100).reduced(0, 3));
                row.removeFromLeft(6);
                choiceFor("modTarget" + number).setBounds(row.removeFromLeft(110).reduced(0, 3));
                row.removeFromLeft(6);
                sliderFor("modAmount" + number).setBounds(row);
            }
        }
        if (preset.patch.waveform == Waveform::operators) {
            auto operatorRow = area.removeFromTop(34);
            operatorLabel.setBounds(operatorRow.removeFromLeft(150));
            operatorBox.setBounds(operatorRow.reduced(0, 3));
            for (std::size_t k = 0; k < operatorSliders.size(); ++k) {
                auto row = area.removeFromTop(34);
                operatorLabels[k].setBounds(row.removeFromLeft(150));
                operatorSliders[k].setBounds(row);
            }
        } else if (tableHeight > 0) {
            auto tableRow = area.removeFromTop(34);
            builtInButton.setBounds(tableRow.removeFromRight(100));
            tableRow.removeFromRight(6);
            importButton.setBounds(tableRow.removeFromRight(130));
            tableLabel.setBounds(tableRow);
            auto frameRow = area.removeFromTop(34);
            removeFrameButton.setBounds(frameRow.removeFromRight(76));
            frameRow.removeFromRight(6);
            addFrameButton.setBounds(frameRow.removeFromRight(76));
            frameRow.removeFromRight(6);
            frameSlider.setBounds(frameRow);
            bars.setBounds(area.removeFromTop(120));
            area.removeFromTop(4);
        }
        auto row = area.removeFromTop(32);
        preview.setBounds(row.removeFromLeft(104));
        row.removeFromLeft(6);
        saveButton.setBounds(row.removeFromRight(104));
        row.removeFromRight(6);
        name.setBounds(row);
        status.setBounds(area);
    }

    // Reads a WAV file as the patch's wavetable. Returns an empty string, or why it could not.
    juce::String importWavetable(const juce::File& file) {
        if (preset.patch.waveform != Waveform::wavetable) return "This sound is not a wavetable.";
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (!reader) return "This file could not be read as audio.";
        if (reader->lengthInSamples > wavetable_import::maxSamples) return "This file is too long for a wavetable.";
        const auto length = static_cast<int>(reader->lengthInSamples);
        juce::AudioBuffer<float> audio(static_cast<int>(reader->numChannels), length);
        if (length < 1 || !reader->read(&audio, 0, length, 0, true, true)) return "This file could not be read as audio.";
        std::vector<float> mono(static_cast<std::size_t>(length), 0.0f);
        for (int c = 0; c < audio.getNumChannels(); ++c)
            for (int i = 0; i < length; ++i) mono[static_cast<std::size_t>(i)] += audio.getSample(c, i) / static_cast<float>(audio.getNumChannels());
        const auto result = wavetable_import::analyse(mono);
        if (!result.ok()) return result.error;
        working = result.harmonics; workingFrames = result.frames; shownFrame = 0;
        showFrame();
        return commitTable() ? juce::String{} : juce::String("There is no room for another wavetable in this session.");
    }
    int wavetableFrames() const noexcept { return workingFrames; }
    HarmonicBars& harmonicBars() noexcept { return bars; }

private:
    // The Field Station page for a sound, or null for one that has none yet and keeps the standard window.
    static std::unique_ptr<synthstation::Page> stationPage(const Patch& patch) {
        switch (patch.waveform) {
            case Waveform::sine: case Waveform::saw: case Waveform::square: return std::make_unique<mothership::Page>();
            case Waveform::operators: return std::make_unique<cropcircle::Page>();
            case Waveform::modal: return std::make_unique<debrisfield::Page>();
            case Waveform::wavetable: return std::make_unique<tractorbeam::Page>();
            case Waveform::pulse: return std::make_unique<beacon::Page>();
            case Waveform::unison: return std::make_unique<formation::Page>();
            case Waveform::fm: return std::make_unique<binarypulsar::Page>();
            case Waveform::additive: return std::make_unique<monolith::Page>();
            case Waveform::string: return std::make_unique<cropline::Page>(patch.stringBow != 0);
            case Waveform::drum: return std::make_unique<saucerdrum::Page>();
            default: return nullptr;
        }
    }
    // The page with the controls every sound has, for a sound whose own page leaves them out.
    static std::unique_ptr<synthstation::Page> voicePage(const Patch& patch) {
        switch (patch.waveform) {
            case Waveform::operators: return std::make_unique<mothership::Page>("OPERATOR FM");
            case Waveform::modal: return std::make_unique<mothership::Page>("STRUCK");
            case Waveform::wavetable: return std::make_unique<mothership::Page>("WAVETABLE");
            case Waveform::pulse: return std::make_unique<mothership::Page>("PULSE");
            case Waveform::unison: return std::make_unique<mothership::Page>("UNISON");
            case Waveform::fm: return std::make_unique<mothership::Page>("TWO-OPERATOR FM");
            case Waveform::additive: return std::make_unique<mothership::Page>("ADDITIVE");
            case Waveform::string: return std::make_unique<mothership::Page>("STRING");
            case Waveform::drum: return std::make_unique<mothership::Page>("DRUM");
            default: return nullptr;
        }
    }
    // Puts the controls made above into the Field Station case, in place of the rows of the standard window.
    void wear(std::unique_ptr<synthstation::Page> page) {
        face = std::make_unique<synthstation::Desk>(*this, preset.patch);
        for (std::size_t i = 0; i < sliders.size(); ++i) if (sliders[i].isVisible()) face->add(user_synth::controls[i], sliders[i]);
        for (std::size_t i = 0; i < choices.size(); ++i) if (choices[i].isVisible()) face->add(user_synth::intControls[i].key, choices[i]);
        face->add("name", name); face->add("audition", preview); face->add("save", saveButton); face->add("status", status);
        if (preset.patch.waveform == Waveform::operators) {
            static constexpr std::array<const char*, user_synth::operatorControls.size()> keys{"opRatio", "opDetune", "opLevel", "opAttack", "opDecay", "opSustain", "opRelease"};
            face->add("operator", operatorBox);
            for (std::size_t k = 0; k < keys.size(); ++k) face->add(keys[k], user_synth::operatorControls[k], operatorSliders[k]);
            operatorLabel.setVisible(false);
            for (auto& label : operatorLabels) label.setVisible(false);
        }
        if (preset.patch.waveform == Waveform::wavetable) {
            cow = std::make_unique<tractorbeam::Cow>(sliderFor("wtPosition"));
            addAndMakeVisible(*cow);
            face->add("cow", *cow); face->add("tableBars", bars); face->add("tableFrame", frameSlider);
            face->add("tableImport", importButton); face->add("tableBuiltIn", builtInButton); face->add("tableAdd", addFrameButton); face->add("tableRemove", removeFrameButton);
            tableLabel.setVisible(false);
        }
        if (user_synth::usesLevels(preset.patch)) {
            for (std::size_t k = 0; k < levelSliders.size(); ++k) {
                face->add("level" + juce::String(k), levelSliders[k]);
                levelSliders[k].textFromValueFunction = [](double value) { return synthstation::valueText(synthstation::Unit::percent, value); };
                levelSliders[k].valueFromTextFunction = [](const juce::String& text) { return juce::jlimit(0.0, 1.0, text.getDoubleValue() / 100.0); };
                levelLabels[k].setVisible(false);
            }
        }
        const auto hide = [](auto& all) { for (auto& label : all) label.setVisible(false); };
        hide(labels); hide(choiceLabels); hide(matrixLabels);
        setOpaque(true);
        face->show(std::move(page), voicePage(preset.patch));
        const auto size = synthstation::DeskBoard::sizeFor(synthstation::DeskBoard::scaleFor(stock::station::Board::screenArea()));
        setSize(size.x, size.y);
    }
    void changed(bool retrigger) {
        if (face) face->settingChanged();
        if (onAudition) onAudition(preset.patch, retrigger);
    }
    void chooseWavetable() {
        chooser = std::make_shared<juce::FileChooser>("Import a wavetable", juce::File{}, "*.wav;*.aif;*.aiff;*.flac");
        juce::Component::SafePointer<SynthPatchEditor> self(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [self, keep = chooser](const juce::FileChooser& picked) {
            const auto file = picked.getResult();
            if (self != nullptr && file != juce::File{}) {
                const auto problem = self->importWavetable(file);
                self->showStatus(problem.isEmpty() ? juce::String("Wavetable imported.") : problem);
            }
        });
    }
    void showFrame() {
        shownFrame = std::clamp(shownFrame, 0, workingFrames - 1);
        for (int h = 0; h < wavetable::userHarmonics; ++h)
            bars.levels[static_cast<std::size_t>(h)] = working[static_cast<std::size_t>(shownFrame * wavetable::userHarmonics + h)];
        frameSlider.setValue(shownFrame + 1, juce::dontSendNotification);
        frameSlider.setEnabled(workingFrames > 1);
        bars.repaint();
        if (face) face->settingChanged();   // its picture marks the frame shown
    }
    void storeShownFrame() {
        for (int h = 0; h < wavetable::userHarmonics; ++h)
            working[static_cast<std::size_t>(shownFrame * wavetable::userHarmonics + h)] = bars.levels[static_cast<std::size_t>(h)];
    }
    // Adds the working table to the session and puts it on the patch; false when there is no room.
    bool commitTable() {
        const int slot = wavetable::userTables().add(working, workingFrames);
        if (slot == 0) { showStatus("There is no room for another wavetable in this session."); return false; }
        preset.patch.wtUser = slot;
        updateTableLabel();
        changed(true);
        return true;
    }
    void useBuiltIn() {
        preset.patch.wtUser = 0;
        working.fill(0.0f); working[0] = 1.0f; workingFrames = 1; shownFrame = 0;
        showFrame(); updateTableLabel();
        changed(true);
    }
    void addFrame() {
        if (workingFrames >= wavetable::userMaxFrames) { showStatus("A wavetable has at most 8 frames."); return; }
        storeShownFrame();
        for (int h = 0; h < wavetable::userHarmonics; ++h)   // the new frame starts as a copy of the one shown
            working[static_cast<std::size_t>(workingFrames * wavetable::userHarmonics + h)] = working[static_cast<std::size_t>(shownFrame * wavetable::userHarmonics + h)];
        shownFrame = workingFrames++;
        showFrame(); commitTable();
    }
    void removeFrame() {
        if (workingFrames <= 1) { showStatus("A wavetable needs at least one frame."); return; }
        storeShownFrame();
        for (int f = shownFrame; f + 1 < workingFrames; ++f)
            for (int h = 0; h < wavetable::userHarmonics; ++h)
                working[static_cast<std::size_t>(f * wavetable::userHarmonics + h)] = working[static_cast<std::size_t>((f + 1) * wavetable::userHarmonics + h)];
        for (int h = 0; h < wavetable::userHarmonics; ++h) working[static_cast<std::size_t>((workingFrames - 1) * wavetable::userHarmonics + h)] = 0.0f;
        --workingFrames;
        showFrame(); commitTable();
    }
    void updateTableLabel() {
        tableLabel.setText(preset.patch.wtUser == 0 ? "Wavetable: built-in" : "Wavetable: custom, " + juce::String(workingFrames) + (workingFrames == 1 ? " frame" : " frames"),
                           juce::dontSendNotification);
    }
    juce::Slider& sliderFor(const juce::String& key) {
        std::size_t i = 0;
        while (i + 1 < sliders.size() && key != user_synth::controls[i].key) ++i;
        return sliders[i];
    }
    juce::ComboBox& choiceFor(const juce::String& key) {
        std::size_t i = 0;
        while (i + 1 < choices.size() && key != user_synth::intControls[i].key) ++i;
        return choices[i];
    }
    // The name shown for option `option` of whole-number choice `i`.
    static juce::String choiceName(std::size_t i, int option) {
        const std::string_view key = user_synth::intControls[i].key;
        if (key == "fmAlgorithm") return fm::algorithms[static_cast<std::size_t>(option)].name;
        if (key == "material") return modal::materials[static_cast<std::size_t>(option)].name;
        if (key == "layerWave") { static constexpr const char* names[]{"Off", "Sine", "Saw", "Square"}; return names[option]; }
        if (key.substr(0, 3) == "lfo") { static constexpr const char* names[]{"Sine", "Triangle", "Saw", "Square"}; return names[option]; }
        if (key.substr(0, 9) == "modSource") { static constexpr const char* names[]{"Off", "LFO 1", "LFO 2", "Filter env", "Velocity", "Mod wheel"}; return names[option]; }
        if (key.substr(0, 9) == "modTarget") { static constexpr const char* names[]{"Off", "Pitch", "Cutoff", "Level", "Wave / FM", "Resonance", "Pulse width"}; return names[option]; }
        return juce::String(option);
    }
    void listOperators() {
        const int count = fm::algorithms[static_cast<std::size_t>(std::clamp(preset.patch.fmAlgorithm, 0, fm::algorithmCount - 1))].operators;
        operatorBox.clear(juce::dontSendNotification);
        for (int i = 1; i <= count; ++i) operatorBox.addItem("Operator " + juce::String(i), i);
        showOperator(std::min(shownOperator, count - 1));
    }
    void showOperator(int index) {
        shownOperator = std::clamp(index, 0, fm::operators - 1);
        operatorBox.setSelectedId(shownOperator + 1, juce::dontSendNotification);
        for (std::size_t k = 0; k < operatorSliders.size(); ++k)
            operatorSliders[k].setValue(preset.patch.fmOps[static_cast<std::size_t>(shownOperator)].*user_synth::operatorControls[k].field,
                                        juce::dontSendNotification);
        if (face) face->settingChanged();
    }
    void showStatus(const juce::String& text) { status.setText(text, juce::dontSendNotification); }

    user_synth::Preset preset;
    Audition onAudition;
    Save onSave;
    std::function<void()> onStop;
    std::unique_ptr<synthstation::Desk> face;   // before the controls: they use its looks until they are gone
    std::array<juce::Slider, user_synth::controls.size()> sliders;
    std::array<juce::Label, user_synth::controls.size()> labels;
    std::array<juce::ComboBox, user_synth::intControls.size()> choices;
    std::array<juce::Label, user_synth::intControls.size()> choiceLabels;
    std::array<juce::Label, 6> matrixLabels;
    std::array<juce::Slider, 8> levelSliders;
    std::array<juce::Label, 8> levelLabels;
    int shownOperator{};   // INST-04
    juce::ComboBox operatorBox;
    juce::Label operatorLabel;
    std::array<juce::Slider, user_synth::operatorControls.size()> operatorSliders;
    std::array<juce::Label, user_synth::operatorControls.size()> operatorLabels;
    wavetable::Harmonics working{};
    int workingFrames{1}, shownFrame{0}, tableHeight{0};
    juce::Label tableLabel;
    juce::TextButton importButton{"Import WAV..."}, builtInButton{"Built-in"}, addFrameButton{"Add frame"}, removeFrameButton{"Remove"};
    juce::Slider frameSlider;
    HarmonicBars bars;
    std::unique_ptr<tractorbeam::Cow> cow;   // after the sliders: it moves one of them
    std::shared_ptr<juce::FileChooser> chooser;
    juce::TextEditor name;
    juce::Label status;
    juce::TextButton preview{"Audition C4"}, saveButton{"Save preset"};
};
} // namespace alien
