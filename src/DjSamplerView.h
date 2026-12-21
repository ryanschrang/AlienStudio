#pragma once
// DJ-10: the sampler strip under the decks. Eight pads: click an empty one (or drop a file on it) to load, click
// to play, right-click to loop, shift-click to empty.
#include "DjControlMap.h"
#include "DjDeckView.h"

namespace alien::dj::detail {

class SamplePad final : public juce::TextButton, public juce::FileDragAndDropTarget {
public:
    std::function<void(const juce::File&)> onFile;
    std::function<void()> onRightClick;
    bool isInterestedInFileDrag(const juce::StringArray& files) override { return files.size() == 1; }
    void filesDropped(const juce::StringArray& files, int, int) override { if (files.size() == 1 && onFile) onFile(juce::File(files[0])); }
    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu()) { if (onRightClick) onRightClick(); return; }
        juce::TextButton::mouseDown(e);
    }
};

class SamplerView final : public juce::Component {
public:
    explicit SamplerView(DeckHost& owner) : panel(owner) {
        for (int k = 0; k < ALIEN_DJ_SAMPLE_PADS; ++k) {
            auto& pad = pads[static_cast<std::size_t>(k)];
            pad.setButtonText(juce::String(k + 1) + "  +");
            pad.setTriggeredOnMouseDown(true);
            pad.setTooltip("Sample pad " + juce::String(k + 1) + ": click to load or play, right-click to loop, press Clear then the pad to empty it");
            pad.onClick = [this, k] { press(k); };
            pad.onRightClick = [this, k] { panel.send(ALIEN_DJ_CMD_SAMPLE_LOOP, 0, (loops >> k) & 1u ? 0.0 : 1.0, k); };
            pad.onFile = [this, k](const juce::File& file) { load(k, file); };
            addAndMakeVisible(pad);
        }
        clearPads.setClickingTogglesState(true);
        clearPads.setColour(juce::TextButton::buttonOnColourId, ui::colours::danger);
        clearPads.setTooltip("Empty a pad: press this, then the pad");
        clearPads.onClick = [this] { if (clearPads.getToggleState()) panel.setStatus("Click a sample pad to empty it"); };
        addAndMakeVisible(clearPads);
        panel.setupSlider(level, juce::Slider::LinearHorizontal, 0.0, 1.5, 1.0);
        level.setTooltip("Sampler level");
        level.onValueChange = [this] { panel.send(ALIEN_DJ_CMD_SAMPLER_LEVEL, 0, level.getValue()); };
        addAndMakeVisible(level);
        label.setColour(juce::Label::textColourId, ui::colours::textDim);
        addAndMakeVisible(label);
    }
    // DJ-06
    void registerControls(controls::Registry& r) {
        // An empty pad opens a file window when clicked; a controller or key must not do that mid-set.
        for (std::size_t k = 0; k < pads.size(); ++k)
            r.button("sampler" + std::to_string(k + 1), controls::deckNone, pads[k], [this, k] {
                if ((loaded >> k) & 1u) return true;
                panel.setStatus("Load a sample on that pad first");
                return false;
            });
        r.slider("samplerlevel", controls::deckNone, level);
    }
    void resized() override {
        auto area = getLocalBounds();
        label.setBounds(area.removeFromLeft(80));
        level.setBounds(area.removeFromRight(160).reduced(4, 6));
        clearPads.setBounds(area.removeFromRight(64).reduced(2));
        const int width = area.getWidth() / ALIEN_DJ_SAMPLE_PADS;
        for (auto& pad : pads) pad.setBounds(area.removeFromLeft(width).reduced(2));
    }
    void refresh(const AlienDjState& s) {
        loaded = s.sampleLoaded;
        loops = s.sampleLoop;
        clearPads.setEnabled(loaded != 0);
        if (loaded == 0) clearPads.setToggleState(false, juce::dontSendNotification);
        for (int k = 0; k < ALIEN_DJ_SAMPLE_PADS; ++k) {
            auto& pad = pads[static_cast<std::size_t>(k)];
            const bool has = (s.sampleLoaded >> k) & 1u, on = (s.samplePlaying >> k) & 1u;
            auto text = has ? juce::String::fromUTF8(s.sampleName[k]) : juce::String(k + 1) + "  +";
            if (has && ((s.sampleLoop >> k) & 1u)) text = "Loop: " + text;
            const auto& refused = refusals[static_cast<std::size_t>(k)];
            if (juce::Time::getMillisecondCounter() < refused.until) text = refused.text;
            if (pad.getButtonText() != text) pad.setButtonText(text);
            pad.setColour(juce::TextButton::buttonColourId, on ? ui::colours::accent : ui::colours::control);
            pad.setColour(juce::TextButton::textColourOffId, on ? juce::Colours::black : has ? ui::colours::text : ui::colours::textDim);
        }
    }

private:
    void press(int k) {
        const bool clear = clearPads.getToggleState() || juce::ModifierKeys::getCurrentModifiers().isShiftDown();
        clearPads.setToggleState(false, juce::dontSendNotification);
        if ((loaded >> k) & 1u) { panel.send(clear ? ALIEN_DJ_CMD_SAMPLE_CLEAR : ALIEN_DJ_CMD_SAMPLE_TRIGGER, 0, 1.0, k); return; }
        chooser = std::make_unique<juce::FileChooser>("Load a sample", juce::File::getSpecialLocation(juce::File::userMusicDirectory),
                                                      audio_import::wildcard);
        juce::Component::SafePointer<SamplerView> safe(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe, k](const juce::FileChooser& c) {
            if (safe && c.getResult() != juce::File{}) safe->load(k, c.getResult());
        });
    }
    void load(int k, const juce::File& file) {
        const auto& s = panel.services();
        juce::Component::SafePointer<SamplerView> safe(this);
        refusals[static_cast<std::size_t>(k)] = {};
        s.decoder->loadSample(*s.module, k, file, s.audio->sampleRate(), [safe, k](bool ok, const juce::String& message) {
            if (!safe || ok) return;
            safe->panel.setStatus(message);
            // The status line is easy to miss: the pad itself says why it stayed as it was.
            safe->refusals[static_cast<std::size_t>(k)] = {message == DjTrackDecoder::sampleTooLong ? "Over 1 minute" : "Can't load",
                                                           juce::Time::getMillisecondCounter() + 4000};
        });
    }

    struct Refusal { juce::String text; juce::uint32 until{}; };

    DeckHost& panel;
    std::array<SamplePad, ALIEN_DJ_SAMPLE_PADS> pads;
    std::array<Refusal, ALIEN_DJ_SAMPLE_PADS> refusals;
    juce::Slider level;
    juce::TextButton clearPads{"Clear"};
    juce::Label label{{}, "Sampler"};
    std::unique_ptr<juce::FileChooser> chooser;
    std::uint32_t loaded{}, loops{};
};

}  // namespace alien::dj::detail
