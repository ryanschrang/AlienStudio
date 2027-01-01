#pragma once
// INST-08: the short list behind the plugin panel's Presets button for a stock effect: each factory preset by name, with
// its tooltip and a tick on the one the knobs match, then the person's own presets with a name box to save another.
// Clicking one loads it.
#include "../StudioWidgets.h"
#include "UserEffectPresets.h"
#include <functional>
#include <memory>

namespace alien {
class StockPresetList final : public juce::Component {
public:
    using Preset = stock_presets::Preset;
    using Loader = std::function<juce::String(const Preset&)>;   // why it was not loaded, or nothing
    using Ticked = std::function<bool(const Preset&)>;
    // The person's own presets. Without `save` the list shows the factory ones only.
    struct Own {
        std::function<std::vector<user_presets::Preset>()> list;
        std::function<juce::String(const user_presets::Preset&)> load;
        std::function<bool(const user_presets::Preset&)> ticked;
        std::function<juce::String(const juce::String&)> save;      // the effect as it stands, under that name
        std::function<bool(const user_presets::Preset&)> remove;
    };
    static constexpr int rowHeight = 28, width = 260, shownOwnRows = 6;

    StockPresetList(const juce::String& effectName, std::vector<const Preset*> factory, Loader loader, Ticked isCurrent,
                    Own ownPresets = {})
        : presets(std::move(factory)), load(std::move(loader)), ticked(std::move(isCurrent)), own(std::move(ownPresets)) {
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
        if (own.save) {
            addAndMakeVisible(heading);
            heading.setText(locale::tr(locale::Id::fxpYours), juce::dontSendNotification);
            heading.setFont(ui::font(ui::type::label));
            heading.setColour(juce::Label::textColourId, ui::colours::textDim);
            addAndMakeVisible(ownScroll);
            ownScroll.setViewedComponent(&ownRows, false);
            ownScroll.setScrollBarsShown(true, false);
            addAndMakeVisible(nameBox);
            nameBox.setName("Preset name");
            nameBox.setInputRestrictions(midifx_presets::maxNameLength);
            nameBox.setTextToShowWhenEmpty(locale::tr(locale::Id::fxpNameHint), ui::colours::textFaint);
            nameBox.onReturnKey = [this] { saveAs(nameBox.getText()); };
            addAndMakeVisible(saveButton);
            saveButton.setName("Save preset");
            saveButton.setButtonText(locale::tr(locale::Id::fxpSave));
            saveButton.onClick = [this] { saveAs(nameBox.getText()); };
        }
        addAndMakeVisible(status);
        status.setFont(ui::font(ui::type::caption));
        rebuildOwn();
    }
    ~StockPresetList() override { ownScroll.setViewedComponent(nullptr, false); }

    bool choose(int row) {
        if (row < 0 || row >= static_cast<int>(presets.size()) || !load) return false;
        const auto& preset = *presets[static_cast<std::size_t>(row)];
        const auto why = load(preset);
        report(why, locale::Id::fxpLoaded, locale::tr(preset.name));
        refresh();
        return why.isEmpty();
    }
    bool chooseOwn(int row) {
        if (row < 0 || row >= static_cast<int>(saved.size()) || !own.load) return false;
        const auto preset = saved[static_cast<std::size_t>(row)];
        const auto why = own.load(preset);
        report(why, locale::Id::fxpLoaded, preset.name);
        refresh();
        return why.isEmpty();
    }
    bool saveAs(const juce::String& name) {
        if (!own.save) return false;
        const auto stem = midifx_presets::fileStem(name);
        bool replacing = false;
        for (const auto& preset : saved) replacing = replacing || preset.name.equalsIgnoreCase(stem);
        const auto why = own.save(name);
        report(why, replacing ? locale::Id::fxpReplaced : locale::Id::fxpSaved, stem);
        if (why.isEmpty()) {
            nameBox.clear();
            rebuildOwn();
        }
        return why.isEmpty();
    }
    bool removeOwn(int row) {
        if (row < 0 || row >= static_cast<int>(saved.size()) || !own.remove) return false;
        const auto preset = saved[static_cast<std::size_t>(row)];
        const bool gone = own.remove(preset);
        report(gone ? juce::String{} : locale::tr(locale::Id::fxpDeleteFailed), locale::Id::fxpDeleted, preset.name);
        rebuildOwn();
        return gone;
    }
    int size() const noexcept { return static_cast<int>(presets.size()); }
    int ownSize() const noexcept { return static_cast<int>(saved.size()); }
    bool isTicked(int row) const { return buttons[row] != nullptr && buttons[row]->getToggleState(); }
    bool isOwnTicked(int row) const { return ownButtons[row] != nullptr && ownButtons[row]->getToggleState(); }
    juce::String rowText(int row) const { return buttons[row] != nullptr ? buttons[row]->getButtonText() : juce::String{}; }
    juce::String ownRowText(int row) const {
        return ownButtons[row] != nullptr ? ownButtons[row]->getButtonText() : juce::String{};
    }
    juce::String statusText() const { return status.getText(); }
    void resized() override {
        auto r = getLocalBounds().reduced(8);
        title.setBounds(r.removeFromTop(22));
        r.removeFromTop(8);
        for (auto* button : buttons) button->setBounds(r.removeFromTop(rowHeight).reduced(0, 2));
        if (own.save) {
            r.removeFromTop(6);
            heading.setBounds(r.removeFromTop(20));
            ownScroll.setBounds(r.removeFromTop(ownHeight()));
            const int rowWidth = ownScroll.getWidth()
                - (static_cast<int>(saved.size()) > shownOwnRows ? ownScroll.getScrollBarThickness() : 0);
            ownRows.setSize(rowWidth, rowHeight * juce::jmax(1, static_cast<int>(saved.size())));
            auto rows = ownRows.getLocalBounds();
            if (saved.empty()) none.setBounds(rows.removeFromTop(rowHeight));
            for (int i = 0; i < ownButtons.size(); ++i) {
                auto row = rows.removeFromTop(rowHeight).reduced(0, 2);
                deleteButtons[i]->setBounds(row.removeFromRight(28));
                row.removeFromRight(4);
                ownButtons[i]->setBounds(row);
            }
            r.removeFromTop(6);
            auto entry = r.removeFromTop(rowHeight).reduced(0, 2);
            saveButton.setBounds(entry.removeFromRight(68));
            entry.removeFromRight(4);
            nameBox.setBounds(entry);
        }
        status.setBounds(r);
    }

private:
    int ownHeight() const { return rowHeight * juce::jlimit(1, shownOwnRows, static_cast<int>(saved.size())); }
    void report(const juce::String& why, locale::Id done, const juce::String& name) {
        status.setText(why.isEmpty() ? locale::tr(done).replace("%1", name) : why, juce::dontSendNotification);
        status.setTooltip(status.getText());
    }
    void rebuildOwn() {
        saved = own.list ? own.list() : std::vector<user_presets::Preset>{};
        ownButtons.clear();
        deleteButtons.clear();
        if (own.save) {
            ownRows.addChildComponent(none);
            none.setText(locale::tr(locale::Id::fxpNoneYet), juce::dontSendNotification);
            none.setColour(juce::Label::textColourId, ui::colours::textFaint);
            none.setVisible(saved.empty());
            for (std::size_t i = 0; i < saved.size(); ++i) {
                auto* button = ownButtons.add(std::make_unique<juce::TextButton>());
                ownRows.addAndMakeVisible(button);
                button->setName(saved[i].name);
                button->onClick = [this, i] { chooseOwn(static_cast<int>(i)); };
                auto* trash = deleteButtons.add(std::make_unique<juce::TextButton>());
                ownRows.addAndMakeVisible(trash);
                trash->setName("Delete preset");
                trash->setButtonText(juce::String::charToString(static_cast<juce::juce_wchar>(0x00d7)));
                trash->setTooltip(locale::tr(locale::Id::fxpDeleteTip));
                // Not from inside the click: rebuilding the rows destroys this button.
                trash->onClick = [safe = juce::Component::SafePointer<StockPresetList>(this), i] {
                    juce::MessageManager::callAsync([safe, i] { if (safe != nullptr) safe->removeOwn(static_cast<int>(i)); });
                };
            }
        }
        refresh();
        const int factoryHeight = rowHeight * static_cast<int>(presets.size());
        const int ownPart = own.save ? 6 + 20 + ownHeight() + 6 + rowHeight : 0;
        setSize(width, 22 + 8 + factoryHeight + ownPart + 36 + 16);
        resized();
    }
    static juce::String named(bool current, const juce::String& name) {
        return current ? juce::String::charToString(static_cast<juce::juce_wchar>(0x2713)) + " " + name : name;
    }
    void refresh() {
        for (int i = 0; i < buttons.size(); ++i) {
            const auto& preset = *presets[static_cast<std::size_t>(i)];
            const bool current = ticked && ticked(preset);
            buttons[i]->setToggleState(current, juce::dontSendNotification);
            buttons[i]->setButtonText(named(current, locale::tr(preset.name)));
        }
        for (int i = 0; i < ownButtons.size(); ++i) {
            const auto& preset = saved[static_cast<std::size_t>(i)];
            const bool current = own.ticked && own.ticked(preset);
            ownButtons[i]->setToggleState(current, juce::dontSendNotification);
            ownButtons[i]->setButtonText(named(current, preset.name));
        }
    }
    std::vector<const Preset*> presets;
    Loader load;
    Ticked ticked;
    Own own;
    std::vector<user_presets::Preset> saved;
    juce::Label title, heading, none, status;
    juce::Viewport ownScroll;
    juce::Component ownRows;
    juce::OwnedArray<juce::TextButton> buttons, ownButtons, deleteButtons;
    juce::TextEditor nameBox;
    juce::TextButton saveButton;
};
} // namespace alien
