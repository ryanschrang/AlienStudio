#pragma once
// INST-08: the short list behind the plugin panel's Presets button for a stock effect: each factory preset by name, with
// its tooltip and a tick on the one the knobs match. Clicking one loads it.
#include "../StudioWidgets.h"
#include "StockPresets.h"
#include <functional>
#include <memory>

namespace alien {
class StockPresetList final : public juce::Component {
public:
    using Preset = stock_presets::Preset;
    using Loader = std::function<juce::String(const Preset&)>;   // why it was not loaded, or nothing
    using Ticked = std::function<bool(const Preset&)>;
    static constexpr int rowHeight = 28, width = 260;

    StockPresetList(const juce::String& effectName, std::vector<const Preset*> list, Loader loader, Ticked isCurrent)
        : presets(std::move(list)), load(std::move(loader)), ticked(std::move(isCurrent)) {
        setName("Stock preset list");
        addAndMakeVisible(title);
        title.setText(locale::tr(locale::Id::fxpTitle).replace("%1", effectName), juce::dontSendNotification);
        title.setFont(ui::font(ui::type::body));
        for (std::size_t i = 0; i < presets.size(); ++i) {
            auto* button = buttons.add(std::make_unique<juce::TextButton>());
            addAndMakeVisible(button);
            button->setName(presets[i]->id);
            button->setTooltip(locale::tr(presets[i]->tip));
            button->onClick = [this, i] { choose(static_cast<int>(i)); };
        }
        addAndMakeVisible(status);
        status.setFont(ui::font(ui::type::caption));
        refresh();
        setSize(width, 22 + 8 + rowHeight * static_cast<int>(presets.size()) + 36 + 16);
    }
    bool choose(int row) {
        if (row < 0 || row >= static_cast<int>(presets.size()) || !load) return false;
        const auto& preset = *presets[static_cast<std::size_t>(row)];
        const auto why = load(preset);
        status.setText(why.isEmpty() ? locale::tr(locale::Id::fxpLoaded).replace("%1", locale::tr(preset.name)) : why,
                       juce::dontSendNotification);
        status.setTooltip(status.getText());
        refresh();
        return why.isEmpty();
    }
    int size() const noexcept { return static_cast<int>(presets.size()); }
    bool isTicked(int row) const { return buttons[row] != nullptr && buttons[row]->getToggleState(); }
    juce::String rowText(int row) const { return buttons[row] != nullptr ? buttons[row]->getButtonText() : juce::String{}; }
    juce::String statusText() const { return status.getText(); }
    void resized() override {
        auto r = getLocalBounds().reduced(8);
        title.setBounds(r.removeFromTop(22));
        r.removeFromTop(8);
        for (auto* button : buttons) button->setBounds(r.removeFromTop(rowHeight).reduced(0, 2));
        status.setBounds(r);
    }

private:
    void refresh() {
        for (int i = 0; i < buttons.size(); ++i) {
            const auto& preset = *presets[static_cast<std::size_t>(i)];
            const bool current = ticked && ticked(preset);
            buttons[i]->setToggleState(current, juce::dontSendNotification);
            const auto tick = current ? juce::String::charToString(static_cast<juce::juce_wchar>(0x2713)) + " " : juce::String{};
            buttons[i]->setButtonText(tick + locale::tr(preset.name));
        }
    }
    std::vector<const Preset*> presets;
    Loader load;
    Ticked ticked;
    juce::Label title, status;
    juce::OwnedArray<juce::TextButton> buttons;
};
} // namespace alien
