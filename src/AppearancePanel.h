#pragma once
#include "AppearancePrefs.h"
#include "Keymap.h"
#include "NoteLabel.h"
#include <juce_gui_extra/juce_gui_extra.h>

// Options panel for language, theme, UI scale and the window keymap. Edits apply as soon as they are made.
namespace alien {

class AppearancePanel final : public juce::Component, private juce::ListBoxModel, private juce::KeyListener {
public:
    std::function<void(const prefs::Appearance&, const keys::Keymap&)> onChanged;

    AppearancePanel(prefs::Appearance appearanceIn, keys::Keymap keymapIn)
        : appearance(std::move(appearanceIn)), keymap(std::move(keymapIn)) {
        locale::setLanguage(appearance.language);
        addAndMakeVisible(languageLabel);
        addAndMakeVisible(language);
        language.setName("Language");
        for (int i = 0; i < static_cast<int>(locale::languages.size()); ++i)
            language.addItem(locale::languageLabel(locale::languages[static_cast<std::size_t>(i)].id), i + 1);
        language.setSelectedId(languageIdFor(appearance.language), juce::dontSendNotification);
        language.onChange = [this] { languagePicked(); };
        addAndMakeVisible(themeLabel);
        addAndMakeVisible(theme);
        theme.setName("Theme");
        for (int i = 0; i < static_cast<int>(prefs::builtinThemes.size()); ++i)
            theme.addItem(prefs::builtinThemes[static_cast<std::size_t>(i)].label, i + 1);
        theme.addItem(locale::tr(locale::Id::appearanceCustomSkin), customComboId());
        theme.setSelectedId(comboIdFor(appearance.theme), juce::dontSendNotification);
        theme.onChange = [this] { themePicked(); };
        addAndMakeVisible(customFile);
        customFile.onClick = [this] { browseSkin(); };
        addAndMakeVisible(saveSkinButton);
        saveSkinButton.onClick = [this] { saveSkin(); };
        addAndMakeVisible(scaleLabel);
        addAndMakeVisible(scale);
        scale.setName("Display scaling");
        for (int i = 0; i < static_cast<int>(prefs::uiScales.size()); ++i)
            scale.addItem(prefs::scaleLabel(prefs::uiScales[static_cast<std::size_t>(i)]), i + 1);
        scale.setSelectedId(scaleIdFor(appearance.scale), juce::dontSendNotification);
        scale.onChange = [this] { scalePicked(); };
        addAndMakeVisible(wheel);
        wheel.setToggleState(appearance.wheelMovesControls, juce::dontSendNotification);
        wheel.onClick = [this] { appearance.wheelMovesControls = wheel.getToggleState(); publish({}); };
        addAndMakeVisible(editorTabs);
        editorTabs.setToggleState(appearance.tabbedPluginEditors, juce::dontSendNotification);
        editorTabs.onClick = [this] { appearance.tabbedPluginEditors = editorTabs.getToggleState(); publish({}); };
        addAndMakeVisible(stationFaces);
        stationFaces.setToggleState(appearance.stationFaces, juce::dontSendNotification);
        stationFaces.onClick = [this] { appearance.stationFaces = stationFaces.getToggleState(); publish(locale::tr(locale::Id::appearanceStatusSaved)); };
        addAndMakeVisible(noteColoursLabel);
        for (int i = 0; i < 12; ++i) {
            auto& swatch = noteSwatches[static_cast<std::size_t>(i)];
            addAndMakeVisible(swatch);
            swatch.setButtonText(juce::MidiMessage::getMidiNoteName(i, true, false, 4));
            swatch.setName("Colour for " + swatch.getButtonText());
            swatch.onClick = [this, i] { pickNoteColour(i); };
        }
        showNoteColours();
        addAndMakeVisible(resetNoteColours);
        resetNoteColours.onClick = [this] {
            appearance.noteColours = {};
            showNoteColours();
            publish(locale::tr(locale::Id::appearanceStatusSaved));
        };
        addAndMakeVisible(list);
        list.setName("Shortcuts");
        list.setModel(this);
        list.setRowHeight(28);
        list.setColour(juce::ListBox::backgroundColourId, ui::colours::inset);
        addAndMakeVisible(setKey);
        setKey.onClick = [this] { beginCapture(); };
        addAndMakeVisible(clearKey);
        clearKey.onClick = [this] { clearSelected(); };
        addAndMakeVisible(resetKeys);
        resetKeys.onClick = [this] {
            keymap = keys::Keymap::stock();
            list.updateContent();
            publish(locale::tr(locale::Id::appearanceStatusShortcutsReset));
        };
        addAndMakeVisible(status);
        status.setName("Appearance status");
        status.setJustificationType(juce::Justification::centredLeft);
        applyStaticLabels();
        const auto resolved = prefs::resolveTheme(appearance);
        if (resolved.usedFallback) status.setText(locale::tr(locale::Id::appearanceStatusFallback), juce::dontSendNotification);
        else status.setText(locale::tr(locale::Id::appearanceStatusSaved), juce::dontSendNotification);
        setWantsKeyboardFocus(true);
        setSize(560, 592);
    }

    // A colour for one note name (0 is C), or the default again.
    void chooseNoteColour(int pitchClass, std::optional<juce::Colour> colour) {
        if (pitchClass < 0 || pitchClass >= 12) return;
        appearance.noteColours[static_cast<std::size_t>(pitchClass)] = colour;
        showNoteColours();
        publish(locale::tr(locale::Id::appearanceStatusSaved));
    }
    juce::Button& resetNoteColoursButton() noexcept { return resetNoteColours; }
    juce::Button& stationFacesButton() noexcept { return stationFaces; }
    const juce::ComboBox& themeBox() const noexcept { return theme; }
    const juce::ComboBox& languageBox() const noexcept { return language; }

    bool keyPressed(const juce::KeyPress& key) override { return keyPressed(key, nullptr); }

    // What a row of the shortcut list shows in its key column. UISCALE-14: a chord that a command of another
    // scope also holds says so, with which command runs where.
    juce::String shortcutColumnText(int row) const {
        if (row < 0 || row >= static_cast<int>(keymap.bindings.size())) return {};
        const auto& binding = keymap.bindings[static_cast<std::size_t>(row)];
        const auto text = keys::shortcutText(binding);
        if (text.isEmpty()) return locale::tr(locale::Id::appearanceNone);
        const auto other = keymap.sharedWith(row);
        if (other.isEmpty()) return text;
        return text + "  (" + locale::tr(keys::isSongCommand(other) ? locale::Id::appearanceRowSharedSong
                                                                    : locale::Id::appearanceRowSharedElsewhere)
               + keys::actionLabel(other) + ")";
    }
    juce::String statusText() const { return status.getText(); }
    juce::ListBox& shortcutList() noexcept { return list; }
    juce::Button& resetShortcutsButton() noexcept { return resetKeys; }
    // Gives the selected row a chord, as pressing it after "Set shortcut" does.
    void assignToSelectedRow(const juce::KeyPress& key) { capturing = true; keyPressed(key, nullptr); }

    ~AppearancePanel() override {
        list.setModel(nullptr);
        endCapture();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::surface);
        g.setColour(ui::colours::textDim);
        g.setFont(ui::font(12.0f));
        g.drawText(locale::tr(locale::Id::appearanceShortcutsHeading), 16, list.getY() - 20, 200, 18, juce::Justification::centredLeft);
    }

    void resized() override {
        auto area = getLocalBounds().reduced(16);
        auto row = area.removeFromTop(28);
        languageLabel.setBounds(row.removeFromLeft(120));
        language.setBounds(row.removeFromLeft(200));
        area.removeFromTop(8);
        row = area.removeFromTop(28);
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
        area.removeFromTop(8);
        wheel.setBounds(area.removeFromTop(28));
        editorTabs.setBounds(area.removeFromTop(28));
        stationFaces.setBounds(area.removeFromTop(28));
        area.removeFromTop(4);
        row = area.removeFromTop(28);
        resetNoteColours.setBounds(row.removeFromRight(160));
        noteColoursLabel.setBounds(row);
        area.removeFromTop(4);
        row = area.removeFromTop(28);
        for (int i = 0; i < 12; ++i)
            noteSwatches[static_cast<std::size_t>(i)].setBounds(row.removeFromLeft(row.getWidth() / (12 - i)).reduced(1, 0));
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
    // A colour wheel in a call-out; the pick is applied once, when the call-out closes.
    struct NoteColourPicker final : juce::Component {
        NoteColourPicker(juce::Colour start, std::function<void(juce::Colour)> doneIn) : initial(start), done(std::move(doneIn)) {
            selector.setCurrentColour(start, juce::dontSendNotification);
            addAndMakeVisible(selector);
            setSize(260, 280);
        }
        ~NoteColourPicker() override {
            if (selector.getCurrentColour() != initial && done) done(selector.getCurrentColour());
        }
        void resized() override { selector.setBounds(getLocalBounds()); }
        juce::ColourSelector selector{juce::ColourSelector::showColourAtTop | juce::ColourSelector::showSliders
                                      | juce::ColourSelector::showColourspace};
        juce::Colour initial;
        std::function<void(juce::Colour)> done;
    };

    void pickNoteColour(int pitchClass) {
        const auto start = appearance.noteColours[static_cast<std::size_t>(pitchClass)].value_or(juce::Colour(0xff3fc9a2));
        auto picker = std::make_unique<NoteColourPicker>(start,
            [safe = juce::Component::SafePointer<AppearancePanel>(this), pitchClass](juce::Colour colour) {
                if (safe != nullptr) safe->chooseNoteColour(pitchClass, colour);
            });
        juce::CallOutBox::launchAsynchronously(std::move(picker), noteSwatches[static_cast<std::size_t>(pitchClass)].getScreenBounds(), nullptr);
    }

    void showNoteColours() {
        for (int i = 0; i < 12; ++i) {
            auto& swatch = noteSwatches[static_cast<std::size_t>(i)];
            const auto& colour = appearance.noteColours[static_cast<std::size_t>(i)];
            if (colour) {
                swatch.setColour(juce::TextButton::buttonColourId, *colour);
                swatch.setColour(juce::TextButton::textColourOffId, noteInk(*colour));
            } else {
                swatch.removeColour(juce::TextButton::buttonColourId);
                swatch.removeColour(juce::TextButton::textColourOffId);
            }
        }
    }

    static constexpr int customComboId() noexcept { return static_cast<int>(prefs::builtinThemes.size()) + 1; }

    static int languageIdFor(locale::Language language) {
        for (int i = 0; i < static_cast<int>(locale::languages.size()); ++i)
            if (locale::languages[static_cast<std::size_t>(i)].id == language) return i + 1;
        return 1;
    }

    static locale::Language languageForComboId(int id) {
        const int idx = id - 1;
        if (idx >= 0 && idx < static_cast<int>(locale::languages.size()))
            return locale::languages[static_cast<std::size_t>(idx)].id;
        return locale::Language::english;
    }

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

    void applyStaticLabels() {
        setName(locale::tr(locale::Id::appearanceTitle));
        languageLabel.setText(locale::tr(locale::Id::appearanceLanguage), juce::dontSendNotification);
        themeLabel.setText(locale::tr(locale::Id::appearanceTheme), juce::dontSendNotification);
        scaleLabel.setText(locale::tr(locale::Id::appearanceDisplayScaling), juce::dontSendNotification);
        customFile.setButtonText(locale::tr(locale::Id::appearanceOpenSkin));
        customFile.setName(locale::tr(locale::Id::appearanceOpenSkin));
        saveSkinButton.setButtonText(locale::tr(locale::Id::appearanceSaveSkin));
        saveSkinButton.setName(locale::tr(locale::Id::appearanceSaveSkin));
        setKey.setButtonText(locale::tr(locale::Id::appearanceSetShortcut));
        setKey.setName(locale::tr(locale::Id::appearanceSetShortcut));
        clearKey.setButtonText(locale::tr(locale::Id::appearanceClear));
        clearKey.setName(locale::tr(locale::Id::appearanceClear));
        editorTabs.setButtonText(locale::tr(locale::Id::appearanceEditorTabs));
        editorTabs.setName(locale::tr(locale::Id::appearanceEditorTabs));
        stationFaces.setButtonText(locale::tr(locale::Id::appearanceStationFaces));
        stationFaces.setName(locale::tr(locale::Id::appearanceStationFaces));
        wheel.setButtonText(locale::tr(locale::Id::appearanceWheel));
        wheel.setName(locale::tr(locale::Id::appearanceWheel));
        resetKeys.setButtonText(locale::tr(locale::Id::appearanceResetShortcuts));
        resetKeys.setName(locale::tr(locale::Id::appearanceResetShortcuts));
        noteColoursLabel.setText(locale::tr(locale::Id::appearanceNoteColours), juce::dontSendNotification);
        resetNoteColours.setButtonText(locale::tr(locale::Id::appearanceDefaultNoteColours));
        resetNoteColours.setName(locale::tr(locale::Id::appearanceDefaultNoteColours));
        const int customId = theme.getSelectedId();
        theme.clear(juce::dontSendNotification);
        for (int i = 0; i < static_cast<int>(prefs::builtinThemes.size()); ++i)
            theme.addItem(prefs::builtinThemes[static_cast<std::size_t>(i)].label, i + 1);
        theme.addItem(locale::tr(locale::Id::appearanceCustomSkin), customComboId());
        theme.setSelectedId(customId > 0 ? customId : comboIdFor(appearance.theme), juce::dontSendNotification);
        list.updateContent();
        repaint();
    }

    void publish(const juce::String& note) {
        status.setText(note, juce::dontSendNotification);
        if (onChanged) onChanged(appearance, keymap);
    }

    void languagePicked() {
        appearance.language = languageForComboId(language.getSelectedId());
        locale::setLanguage(appearance.language);
        applyStaticLabels();
        publish(locale::tr(locale::Id::appearanceStatusSaved));
    }

    void themePicked() {
        appearance.theme = themeForComboId(theme.getSelectedId());
        const auto resolved = prefs::resolveTheme(appearance);
        publish(resolved.usedFallback ? locale::tr(locale::Id::appearanceStatusFallback)
                                      : locale::tr(locale::Id::appearanceStatusThemeUpdated));
    }

    void scalePicked() {
        const int id = scale.getSelectedId();
        if (id < 1 || id > static_cast<int>(prefs::uiScales.size())) return;
        appearance.scale = prefs::uiScales[static_cast<std::size_t>(id - 1)];
        publish(locale::tr(locale::Id::appearanceStatusScaleSet) + prefs::scaleLabel(appearance.scale) + ".");
    }

    void browseSkin() {
        chooser = std::make_unique<juce::FileChooser>(locale::tr(locale::Id::appearanceOpenSkinDialog),
                                                      juce::File(appearance.customPath), "*.json");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this](const juce::FileChooser& dialog) {
                const auto file = dialog.getResult();
                if (!file.existsAsFile()) return;
                appearance.customPath = file.getFullPathName();
                appearance.theme = prefs::ThemeId::custom;
                theme.setSelectedId(customComboId(), juce::dontSendNotification);
                const auto resolved = prefs::resolveTheme(appearance);
                publish(resolved.usedFallback ? locale::tr(locale::Id::appearanceStatusSkinBad)
                                              : locale::tr(locale::Id::appearanceStatusSkinApplied));
            });
    }

    void saveSkin() {
        const auto defaultName = prefs::themeId(appearance.theme) + ".alienstudio-theme.json";
        const auto initial = juce::File(appearance.customPath).getParentDirectory().isDirectory()
            ? juce::File(appearance.customPath).getParentDirectory().getChildFile(defaultName)
            : prefs::appearanceFile().getParentDirectory().getChildFile(defaultName);
        chooser = std::make_unique<juce::FileChooser>(locale::tr(locale::Id::appearanceSaveSkinDialog), initial, "*.json");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                 | juce::FileBrowserComponent::warnAboutOverwriting,
            [this](const juce::FileChooser& dialog) {
                auto file = dialog.getResult();
                if (file == juce::File()) return;
                if (file.getFileExtension().isEmpty()) file = file.withFileExtension(".json");
                const auto palette = prefs::resolveTheme(appearance).palette;
                if (prefs::saveThemeFile(palette, file))
                    status.setText(locale::tr(locale::Id::appearanceStatusSkinSaved) + file.getFileName() + ".",
                                   juce::dontSendNotification);
                else
                    status.setText(locale::tr(locale::Id::appearanceStatusSkinWriteFailed), juce::dontSendNotification);
            });
    }

    void beginCapture() {
        if (list.getSelectedRow() < 0) {
            status.setText(locale::tr(locale::Id::appearanceStatusSelectShortcut), juce::dontSendNotification);
            return;
        }
        capturing = true;
        status.setText(locale::tr(locale::Id::appearanceStatusCapture), juce::dontSendNotification);
        if (auto* top = getTopLevelComponent()) top->addKeyListener(this);
        grabKeyboardFocus();
    }

    void endCapture() {
        capturing = false;
        if (auto* top = getTopLevelComponent()) top->removeKeyListener(this);
    }

    void clearSelected() {
        const int row = list.getSelectedRow();
        if (row < 0) {
            status.setText(locale::tr(locale::Id::appearanceStatusSelectShortcut), juce::dontSendNotification);
            return;
        }
        keymap.clear(row);
        list.updateContent();
        publish(keys::actionLabel(keymap.bindings[static_cast<std::size_t>(row)].action)
                + locale::tr(locale::Id::appearanceStatusNoShortcut));
    }

    bool keyPressed(const juce::KeyPress& key, juce::Component*) override {
        if (!capturing) return false;
        if (key.getKeyCode() == juce::KeyPress::escapeKey) {
            endCapture();
            status.setText(locale::tr(locale::Id::appearanceStatusUnchanged), juce::dontSendNotification);
            return true;
        }
        const int row = list.getSelectedRow();
        const auto result = keymap.tryRebind(row, key);
        if (!result.ok) { status.setText(result.message, juce::dontSendNotification); return true; }
        endCapture();
        list.updateContent();
        publish(keys::actionLabel(keymap.bindings[static_cast<std::size_t>(row)].action)
                + locale::tr(locale::Id::appearanceStatusNowBound)
                + keys::shortcutText(keymap.bindings[static_cast<std::size_t>(row)]) + "."
                + (result.displaced.isEmpty() ? juce::String()
                       : " " + keys::actionLabel(result.displaced) + locale::tr(locale::Id::appearanceStatusLostKey))
                + (result.shared.isEmpty() ? juce::String()
                       : locale::tr(keys::isSongCommand(result.shared) ? locale::Id::appearanceStatusSharedSong
                                                                       : locale::Id::appearanceStatusSharedElsewhere)
                             + keys::actionLabel(result.shared) + "."));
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
        g.setColour(ui::colours::textDim);
        g.drawText(shortcutColumnText(row), area, juce::Justification::centredLeft, true);
    }

    prefs::Appearance appearance;
    keys::Keymap keymap;
    juce::Label languageLabel, themeLabel, scaleLabel, status, noteColoursLabel;
    std::array<juce::TextButton, 12> noteSwatches;
    juce::ComboBox language, theme, scale;
    juce::ToggleButton wheel;   // REQ-14
    juce::ToggleButton editorTabs;   // REQ-15
    juce::ToggleButton stationFaces;
    juce::TextButton customFile, saveSkinButton, setKey, clearKey, resetKeys, resetNoteColours;
    juce::ListBox list;
    std::unique_ptr<juce::FileChooser> chooser;
    bool capturing{false};
};

} // namespace alien
