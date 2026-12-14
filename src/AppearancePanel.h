#pragma once
#include "AppearancePrefs.h"
#include "Keymap.h"

// Options panel for the theme, the UI scale and the window keymap. Edits apply as soon as they are made.
namespace alien {

class AppearancePanel final : public juce::Component, private juce::ListBoxModel, private juce::KeyListener {
public:
    std::function<void(const prefs::Appearance&, const keys::Keymap&)> onChanged;

    AppearancePanel(prefs::Appearance appearanceIn, keys::Keymap keymapIn)
        : appearance(std::move(appearanceIn)), keymap(std::move(keymapIn)) {
        setName("Theme, shortcuts and scaling");
        addAndMakeVisible(themeLabel); themeLabel.setText("Theme", juce::dontSendNotification);
        addAndMakeVisible(theme);
        theme.setName("Theme");
        for (int i = 0; i < static_cast<int>(prefs::builtinThemes.size()); ++i)
            theme.addItem(prefs::builtinThemes[static_cast<std::size_t>(i)].label, i + 1);
        theme.addItem("Custom skin", customComboId());
        theme.setSelectedId(comboIdFor(appearance.theme), juce::dontSendNotification);
        theme.onChange = [this] { themePicked(); };
        addAndMakeVisible(customFile);
        customFile.setButtonText("Open skin...");
        customFile.setName("Open custom skin");
        customFile.onClick = [this] { browseSkin(); };
        addAndMakeVisible(saveSkinButton);
        saveSkinButton.setButtonText("Save skin...");
        saveSkinButton.setName("Save theme skin");
        saveSkinButton.onClick = [this] { saveSkin(); };
        addAndMakeVisible(scaleLabel); scaleLabel.setText("Display scaling", juce::dontSendNotification);
        addAndMakeVisible(scale);
        scale.setName("Display scaling");
        for (int i = 0; i < static_cast<int>(prefs::uiScales.size()); ++i)
            scale.addItem(prefs::scaleLabel(prefs::uiScales[static_cast<std::size_t>(i)]), i + 1);
        scale.setSelectedId(scaleIdFor(appearance.scale), juce::dontSendNotification);
        scale.onChange = [this] { scalePicked(); };
        addAndMakeVisible(list);
        list.setName("Shortcuts");
        list.setModel(this);
        list.setRowHeight(28);
        list.setColour(juce::ListBox::backgroundColourId, ui::colours::inset);
        addAndMakeVisible(setKey); setKey.setButtonText("Set shortcut"); setKey.setName("Set shortcut");
        setKey.onClick = [this] { beginCapture(); };
        addAndMakeVisible(clearKey); clearKey.setButtonText("Clear"); clearKey.setName("Clear shortcut");
        clearKey.onClick = [this] { clearSelected(); };
        addAndMakeVisible(resetKeys); resetKeys.setButtonText("Reset shortcuts"); resetKeys.setName("Reset shortcuts");
        resetKeys.onClick = [this] { keymap = keys::Keymap::stock(); list.updateContent(); publish("Shortcuts reset."); };
        addAndMakeVisible(status);
        status.setName("Appearance status");
        status.setJustificationType(juce::Justification::centredLeft);
        const auto resolved = prefs::resolveTheme(appearance);
        if (resolved.usedFallback) status.setText("Custom skin could not be read. Showing Graphite.", juce::dontSendNotification);
        else status.setText("Saved on this computer. Song files are unchanged. Editors keep their own keys.", juce::dontSendNotification);
        setWantsKeyboardFocus(true);
        setSize(560, 460);
    }

    const juce::ComboBox& themeBox() const noexcept { return theme; }

    bool keyPressed(const juce::KeyPress& key) override { return keyPressed(key, nullptr); }

    ~AppearancePanel() override {
        list.setModel(nullptr);
        endCapture();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::surface);
        g.setColour(ui::colours::textDim);
        g.setFont(ui::font(12.0f));
        g.drawText("Shortcuts", 16, 78, 200, 18, juce::Justification::centredLeft);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(16);
        auto row = area.removeFromTop(28);
        themeLabel.setBounds(row.removeFromLeft(120));
        saveSkinButton.setBounds(row.removeFromRight(104));
        row.removeFromRight(6);
        customFile.setBounds(row.removeFromRight(104));
        row.removeFromRight(6);
        theme.setBounds(row);
        area.removeFromTop(8);
        row = area.removeFromTop(28);
        scaleLabel.setBounds(row.removeFromLeft(120));
        scale.setBounds(row.removeFromLeft(160));
        area.removeFromTop(22);
        status.setBounds(area.removeFromBottom(36));
        area.removeFromBottom(8);
        auto buttons = area.removeFromBottom(28);
        resetKeys.setBounds(buttons.removeFromRight(140));
        buttons.removeFromRight(8);
        clearKey.setBounds(buttons.removeFromRight(80));
        buttons.removeFromRight(8);
        setKey.setBounds(buttons.removeFromRight(120));
        list.setBounds(area);
    }

private:
    static constexpr int customComboId() noexcept { return static_cast<int>(prefs::builtinThemes.size()) + 1; }

    static int comboIdFor(prefs::ThemeId theme) {
        if (theme == prefs::ThemeId::custom) return customComboId();
        for (int i = 0; i < static_cast<int>(prefs::builtinThemes.size()); ++i)
            if (prefs::builtinThemes[static_cast<std::size_t>(i)].id == theme) return i + 1;
        return 1;
    }

    static prefs::ThemeId themeForComboId(int id) {
        if (id == customComboId()) return prefs::ThemeId::custom;
        const int idx = id - 1;
        if (idx >= 0 && idx < static_cast<int>(prefs::builtinThemes.size()))
            return prefs::builtinThemes[static_cast<std::size_t>(idx)].id;
        return prefs::ThemeId::graphite;
    }

    static int scaleIdFor(float value) {
        const float snapped = prefs::snapUiScale(value);
        for (int i = 0; i < static_cast<int>(prefs::uiScales.size()); ++i)
            if (prefs::uiScales[static_cast<std::size_t>(i)] == snapped) return i + 1;
        return 2;
    }

    void publish(const juce::String& note) {
        status.setText(note, juce::dontSendNotification);
        if (onChanged) onChanged(appearance, keymap);
    }

    void themePicked() {
        appearance.theme = themeForComboId(theme.getSelectedId());
        const auto resolved = prefs::resolveTheme(appearance);
        publish(resolved.usedFallback ? "Custom skin could not be read. Showing Graphite." : "Theme updated.");
    }

    void scalePicked() {
        const int id = scale.getSelectedId();
        if (id < 1 || id > static_cast<int>(prefs::uiScales.size())) return;
        appearance.scale = prefs::uiScales[static_cast<std::size_t>(id - 1)];
        publish("Display scaling set to " + prefs::scaleLabel(appearance.scale) + ".");
    }

    void browseSkin() {
        chooser = std::make_unique<juce::FileChooser>("Open a theme skin", juce::File(appearance.customPath), "*.json");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& dialog) {
                const auto file = dialog.getResult();
                if (!file.existsAsFile()) return;
                appearance.customPath = file.getFullPathName();
                appearance.theme = prefs::ThemeId::custom;
                theme.setSelectedId(customComboId(), juce::dontSendNotification);
                const auto resolved = prefs::resolveTheme(appearance);
                publish(resolved.usedFallback ? "That skin could not be read. Showing Graphite." : "Custom skin applied.");
            });
    }

    void saveSkin() {
        const auto defaultName = prefs::themeId(appearance.theme) + ".alienstudio-theme.json";
        const auto initial = juce::File(appearance.customPath).getParentDirectory().isDirectory()
            ? juce::File(appearance.customPath).getParentDirectory().getChildFile(defaultName)
            : prefs::appearanceFile().getParentDirectory().getChildFile(defaultName);
        chooser = std::make_unique<juce::FileChooser>("Save current theme as JSON skin", initial, "*.json");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
            [this](const juce::FileChooser& dialog) {
                auto file = dialog.getResult();
                if (file == juce::File()) return;
                if (file.getFileExtension().isEmpty()) file = file.withFileExtension(".json");
                const auto palette = prefs::resolveTheme(appearance).palette;
                if (prefs::saveThemeFile(palette, file))
                    status.setText("Saved skin to " + file.getFileName() + ".", juce::dontSendNotification);
                else
                    status.setText("Could not write that skin file.", juce::dontSendNotification);
            });
    }

    void beginCapture() {
        if (list.getSelectedRow() < 0) { status.setText("Select a shortcut first.", juce::dontSendNotification); return; }
        capturing = true;
        status.setText("Press the new shortcut. Escape cancels.", juce::dontSendNotification);
        if (auto* top = getTopLevelComponent()) top->addKeyListener(this);
        grabKeyboardFocus();
    }

    void endCapture() {
        capturing = false;
        if (auto* top = getTopLevelComponent()) top->removeKeyListener(this);
    }

    void clearSelected() {
        const int row = list.getSelectedRow();
        if (row < 0) { status.setText("Select a shortcut first.", juce::dontSendNotification); return; }
        keymap.clear(row);
        list.updateContent();
        publish(keys::actionLabel(keymap.bindings[static_cast<std::size_t>(row)].action) + " has no shortcut.");
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (!capturing) return false;
        if (key.getKeyCode() == juce::KeyPress::escapeKey) {
            endCapture();
            status.setText("Shortcut unchanged.", juce::dontSendNotification);
            return true;
        }
        const int row = list.getSelectedRow();
        const auto result = keymap.tryRebind(row, key);
        if (!result.ok) { status.setText(result.message, juce::dontSendNotification); return true; }
        endCapture();
        list.updateContent();
        publish(keys::actionLabel(keymap.bindings[static_cast<std::size_t>(row)].action) + " is now " + keys::shortcutText(keymap.bindings[static_cast<std::size_t>(row)]) + ".");
        return true;
    }

    int getNumRows() override { return static_cast<int>(keymap.bindings.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        if (row < 0 || row >= getNumRows()) return;
        if (selected) g.fillAll(ui::colours::accent.withAlpha(0.18f));
        const auto& binding = keymap.bindings[static_cast<std::size_t>(row)];
        auto area = juce::Rectangle<int>(0, 0, width, height).reduced(8, 0);
        g.setColour(ui::colours::text);
        g.setFont(ui::font(13.0f));
        g.drawText(keys::actionLabel(binding.action), area.removeFromLeft(area.getWidth() / 2), juce::Justification::centredLeft, true);
        const auto text = keys::shortcutText(binding);
        g.setColour(ui::colours::textDim);
        g.drawText(text.isEmpty() ? "None" : text, area, juce::Justification::centredLeft, true);
    }

    prefs::Appearance appearance;
    keys::Keymap keymap;
    juce::Label themeLabel, scaleLabel, status;
    juce::ComboBox theme, scale;
    juce::TextButton customFile, saveSkinButton, setKey, clearKey, resetKeys;
    juce::ListBox list;
    std::unique_ptr<juce::FileChooser> chooser;
    bool capturing{false};
};

} // namespace alien
