#pragma once
#include "StudioWidgets.h"
#include "SoundSettingsMenu.h"
#include "SynthEngine.h"
#include "SynthPatchEditor.h"
#include "UiDialogs.h"
#include "WindowChrome.h"
#include "presets/PresetNames.h"
#include <algorithm>
#include <functional>
#include <set>
#include <vector>

namespace alien {
// Browse first, apply explicitly. Factory indices stay stable in filtered rows.
class PresetBrowser final : public juce::Component, private juce::ListBoxModel {
public:
    PresetBrowser() {
        setName("Factory preset browser");
        addAndMakeVisible(search); search.setName("Factory preset search");
        search.setTextToShowWhenEmpty("Search factory presets (name or type)", ui::colours::textFaint);
        search.onTextChange = [this] { rebuild(); };
        search.onReturnKey = [this] { audition(); }; search.onEscapeKey = [this] { stop(); };
        addAndMakeVisible(list); list.setName("Factory preset results"); list.setModel(this); list.setRowHeight(26);
        list.setTooltip("Select a sound; double-click or Enter to audition. Use preset changes the live/step synth.");
        list.setColour(juce::ListBox::backgroundColourId, ui::colours::inset);
        addAndMakeVisible(empty); empty.setText("No matching presets", juce::dontSendNotification); empty.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(current); current.setFont(ui::font(11));
        for (auto* button : {&preview, &stopButton, &use, &soundButton, &editPatch, &useOnTrack, &useOnRack, &favourite, &manage}) addAndMakeVisible(*button);
        addAndMakeVisible(favouritesOnly);
        favourite.setButtonText("Favourite"); favourite.setName("Favourite preset");
        favourite.setTooltip("Star the selected sound so it comes first in the list (it is remembered between sessions)");
        favourite.onClick = [this] { toggleFavourite(); };
        favouritesOnly.setButtonText("Favourites"); favouritesOnly.setName("Show favourite presets only");
        favouritesOnly.setTooltip("Show only starred sounds");
        favouritesOnly.onClick = [this] { rebuild(); };
        manage.setButtonText("Manage..."); manage.setName("Manage the selected saved patch");
        manage.setTooltip("Rename, tag or delete the selected saved patch");
        manage.onClick = [this] { showManageMenu(); };
        useOnTrack.setButtonText("Use on track"); useOnTrack.setName("Use user patch on the selected track");
        useOnTrack.setTooltip("Play this saved patch on the selected Session track's synth (one Undo step)");
        useOnTrack.onClick = [this] {   // PARITY-15: a saved user patch on a Session track
            const int selected = selectedPreset();
            if (!applyEnabled || selected < presetCount || !onApplyUserToTrack) return;
            stop();
            onApplyUserToTrack(userPresets[static_cast<std::size_t>(selected - presetCount)]);
        };
        useOnRack.setButtonText("Use on rack");
        useOnRack.setName("Use user patch on the selected Channel Rack channel");
        useOnRack.setTooltip("Play this saved patch on the selected Channel Rack channel (one Undo step)");
        useOnRack.onClick = [this] {
            const int selected = selectedPreset();
            if (!applyEnabled || selected < presetCount || !onApplyUserToRack) return;
            stop();
            onApplyUserToRack(userPresets[static_cast<std::size_t>(selected - presetCount)]);
        };
        editPatch.setButtonText("Edit synth...");
        editPatch.onClick = [this] { showPatchEditor(); };
        soundButton.setButtonText("Settings..."); soundButton.setName("Live synth sound settings");
        soundButton.setTooltip("Drum or string settings for the live/step synth's current sound");
        soundButton.onClick = [this] { showSoundMenu(); };
        preview.setButtonText("Audition C4"); preview.setName("Audition factory preset"); preview.setTooltip("Play a short C4 preview without changing the project");
        stopButton.setButtonText("Stop"); stopButton.setName("Stop preset audition");
        use.setButtonText("Use preset"); use.setName("Use factory preset"); use.setTooltip("Use this sound for the live keyboard and step sequencer");
        preview.onClick = [this] { audition(); }; stopButton.onClick = [this] { stop(); };
        use.onClick = [this] {
            if (!canUse()) return;
            stop();
            const int selected = selectedPreset();
            if (selected >= presetCount) {
                if (onApplyUser) onApplyUser(userPresets[static_cast<std::size_t>(selected - presetCount)]);
            } else if (onApply) {
                onApply(selected);
            }
        };
        rebuild(); setCurrentPreset(0);
    }
    ~PresetBrowser() override { stop(); list.setModel(nullptr); }
    std::function<void(int)> onAudition, onApply;
    std::function<void(user_synth::Preset)> onApplyUser; // PARITY-15: Use preset for a saved user patch
    std::function<void(user_synth::Preset)> onApplyUserToRack;
    std::function<void(user_synth::Preset)> onApplyUserToTrack; // PARITY-15: the same patch on the selected Session track
    SynthPatchEditor::Audition onPatchAudition;
    void setUserPatchFile(const juce::File& file) {
        patchFile = file;
        const auto stored = user_synth::load(file);
        if (stored) userPresets = *stored;
        patchFileReadable = stored.has_value();
        rebuild();
    }
    // INST-08 part 2: starred sounds, kept in `file` (a JSON list of keys). A missing or damaged file means none.
    void setFavouritesFile(const juce::File& file) {
        favouritesFile = file;
        favourites.clear();
        const auto parsed = juce::JSON::parse(file);   // kept alive while its array is read
        if (const auto* names = parsed.getArray())
            for (const auto& name : *names) if (name.isString() && name.toString().isNotEmpty()) favourites.insert(name.toString());
        rebuild();
    }
    bool isFavourite(int preset) const { return favourites.count(keyFor(preset)) != 0; }
    bool favouritesOnlyShown() const { return favouritesOnly.getToggleState(); }
    std::function<void()> onStop;
    // INST-06 / INST-05: the live synth's drum or string settings, chosen from Settings... when the current sound is a
    // drum or a string. `menuLauncher` replaces the pop-up (tests use it).
    std::function<void(const DrumSettings&)> onDrumSettings;
    std::function<void(const StringSettings&)> onStringSettings;
    std::function<void(juce::PopupMenu, std::function<void(int)>)> menuLauncher;
    // INST-08: asks for a saved patch's new name or tags; replaces the text prompt (tests use it).
    std::function<void(const juce::String& title, const juce::String& initial, std::function<void(const juce::String&)>)> textPrompt;
    void setSoundSettings(const DrumSettings& drum, const StringSettings& strings) { liveDrum = drum; liveStrings = strings; updateButtons(); }
    void setCurrentPreset(int index) {
        if (index < 0 || index >= presetCount) return;
        currentPreset = index;
        currentCustom = false;
        current.setText("Current: " + preset_names::synthName(index), juce::dontSendNotification);
        updateButtons();
    }
    // PARITY-15: the live synth is playing a saved user patch based on a factory sound.
    void setCurrentUserPatch(const user_synth::Preset& preset) {
        if (preset.base < 0 || preset.base >= presetCount) return;
        currentPreset = preset.base;
        currentCustom = true;
        currentCustomPatch = preset.patch;
        current.setText("Current: " + preset.name + " (User)", juce::dontSendNotification);
        updateButtons();
    }
    // INST-08 item H: the sound names follow the interface language.
    void applyLanguage() {
        if (!currentCustom) setCurrentPreset(currentPreset);
        rebuild();
    }
    void setApplyEnabled(bool enabled) { applyEnabled = enabled; updateButtons(); }
    void focusSearch() { search.grabKeyboardFocus(); }
    void stop() { if (onStop) onStop(); }
    int selectedPreset() const { const int row = list.getSelectedRow(); return row >= 0 && row < static_cast<int>(matches.size()) ? matches[static_cast<std::size_t>(row)] : -1; }
    int resultCount() const noexcept { return static_cast<int>(matches.size()); }
    void resized() override {
        auto r = getLocalBounds(); current.setBounds(r.removeFromBottom(18)); r.removeFromBottom(4);
        auto editRow = r.removeFromBottom(28);
        editPatch.setBounds(editRow.removeFromLeft(96)); editRow.removeFromLeft(6); useOnTrack.setBounds(editRow.removeFromLeft(96));
        editRow.removeFromLeft(6); useOnRack.setBounds(editRow.removeFromLeft(96));
        editRow.removeFromLeft(6); favourite.setBounds(editRow.removeFromLeft(80));
        editRow.removeFromLeft(6); favouritesOnly.setBounds(editRow.removeFromLeft(90));
        r.removeFromBottom(4);
        auto buttons = r.removeFromBottom(28); preview.setBounds(buttons.removeFromLeft(96)); buttons.removeFromLeft(6);
        stopButton.setBounds(buttons.removeFromLeft(60)); buttons.removeFromLeft(6); use.setBounds(buttons.removeFromLeft(96));
        buttons.removeFromLeft(6); soundButton.setBounds(buttons.removeFromLeft(80));
        buttons.removeFromLeft(6); manage.setBounds(buttons.removeFromLeft(80));
        r.removeFromBottom(6); search.setBounds(r.removeFromTop(26)); r.removeFromTop(6); list.setBounds(r); empty.setBounds(r.reduced(8));
    }
    void visibilityChanged() override { if (!isShowing()) stop(); }
private:
    inline static constexpr std::array<const char*, presetCount> tags{"lead saw", "bass square", "pluck sine", "bass sub sine", "bass acid saw", "pad soft saw", "pad strings saw", "brass saw", "lead square", "keys organ square", "keys electric sine", "bell sine", "keys electric piano fm rhodes", "bell fm metallic", "bass fm", "pad wavetable wt sweep", "lead wavetable wt digital", "bass wavetable wt growl", "mallet modal physical wood marimba", "mallet modal physical metal vibes vibraphone", "mallet modal physical glass bell", "drum modal physical membrane percussion", "drum synth kick bass drum 808", "drum synth snare", "drum synth hat hihat closed cymbal", "drum synth hat hihat open cymbal", "drum synth clap", "drum synth tom", "keys organ additive drawbar", "pad additive glass", "keys additive bright electric", "lead additive hollow odd", "pluck string physical guitar nylon acoustic", "pluck string physical harp", "bass pluck string physical upright", "string bowed physical cello violin", "mpe pad wavetable expressive pressure", "mpe fm voice expressive pressure", "mpe string bowed swell expressive pressure", "mpe lead saw expressive pressure", "mpe pad wavetable morph expressive slide", "mpe keys additive slide expressive", "mpe lead saw square layer dual expressive pressure", "lead saw layer detuned wide", "keys piano string physical stiff acoustic hammer", "pluck string physical stiff wire metallic bell", "drum synth rim rimshot sidestick", "drum synth cowbell bell metal percussion", "keys piano concert grand string physical stiff acoustic hammer", "strings violin bow bowed mpe expressive pressure physical", "lead pwm pulse width modulation analog", "bass pwm pulse width modulation analog", "pad pwm pulse width modulation analog", "lead unison supersaw detuned analog", "bass unison supersaw detuned analog", "pad unison supersaw detuned analog", "lead supersaw edm unison detuned", "pluck supersaw edm short", "chords supersaw edm future bass", "pad supersaw trance edm", "bass reese supersaw edm dnb", "bass sub sine 808 trap", "bass fm deep house edm", "bass fm donk bounce edm", "keys electric piano fm pop", "brass supersaw synth pop", "drum synth kick edm big room", "drum synth kick trap 808", "drum synth clap edm", "drum synth hat hihat closed trap", "keys electric piano fm operator six dx tine", "bell fm operator six metallic", "bass fm operator six slap", "keys organ fm operator six drawbar", "brass fm operator four synth"};
    static_assert(tags.back() != nullptr, "every factory preset needs its search words");
    // A star follows a factory sound by name and a saved patch by its name, so it survives new presets being added.
    juce::String keyFor(int preset) const {
        if (preset < 0) return {};
        return preset < presetCount ? "f:" + juce::String(presetNames[static_cast<std::size_t>(preset)])
                                    : "u:" + userPresets[static_cast<std::size_t>(preset - presetCount)].name.toLowerCase();
    }
    void toggleFavourite() {
        const auto key = keyFor(selectedPreset());
        if (key.isEmpty()) return;
        if (!favourites.erase(key)) favourites.insert(key);
        saveFavourites();
        rebuild();
    }
    void saveFavourites() {
        if (favouritesFile == juce::File{}) return;
        juce::Array<juce::var> names;
        for (const auto& name : favourites) names.add(name);
        if (!favouritesFile.getParentDirectory().createDirectory().wasOk()) return;
        juce::TemporaryFile temp(favouritesFile);
        if (temp.getFile().replaceWithText(juce::JSON::toString(juce::var(names)))) temp.overwriteTargetFileWithTemporary();
    }
    bool canUse() const {
        const int selected = selectedPreset();
        if (!applyEnabled || selected < 0) return false;
        if (selected >= presetCount) {
            const auto& preset = userPresets[static_cast<std::size_t>(selected - presetCount)];
            return !currentCustom || preset.base != currentPreset || !user_synth::sameEditable(preset.patch, currentCustomPatch);
        }
        return !currentCustom && selected != currentPreset;
    }
    static constexpr int maxEditorHeight = 640;
    void showPatchEditor() {
        const int selected = selectedPreset();
        if (selected < 0) return;
        const auto initial = selected < presetCount
            ? user_synth::Preset{{}, selected, presets[static_cast<std::size_t>(selected)]}
            : userPresets[static_cast<std::size_t>(selected - presetCount)];
        juce::Component::SafePointer<PresetBrowser> safe(this);
        juce::DialogWindow::LaunchOptions dialog;
        dialog.dialogTitle = "Edit synth";
        dialog.dialogBackgroundColour = ui::colours::inset;
        dialog.componentToCentreAround = this;
        dialog.useNativeTitleBar = true;
        dialog.resizable = false;
        auto editor = std::make_unique<SynthPatchEditor>(initial,
            [safe](Patch patch, bool retrigger) { if (safe && safe->onPatchAudition) safe->onPatchAudition(patch, retrigger); },
            [safe](user_synth::Preset preset) { return safe && safe->saveUserPatch(std::move(preset)); },
            [safe] { if (safe) safe->stop(); });
        const bool faced = editor->desk() != nullptr;   // a Field Station face is as large as the screen allows, and scrolls only on one too small for it
        const auto screen = stock::station::Board::screenArea();
        if (editor->getHeight() > (faced ? screen.getHeight() - 60 : maxEditorHeight)) {   // PARITY-15: a long editor scrolls
            auto view = std::make_unique<juce::Viewport>();
            const int bar = view->getScrollBarThickness(), wide = editor->getWidth() + bar;
            const bool sideways = faced && wide > screen.getWidth() - 16;
            view->setScrollBarsShown(true, sideways);
            if (faced) view->setSize(sideways ? screen.getWidth() - 16 : wide, std::min(screen.getHeight() - 60, editor->getHeight() + (sideways ? bar : 0)));
            else view->setSize(wide, maxEditorHeight);
            view->setViewedComponent(editor.release(), true);
            dialog.content.setOwned(view.release());
        } else {
            dialog.content.setOwned(editor.release());
        }
        if (auto* window = ui::launchThemedDialog(dialog)) ui::keepFrameOnScreen(*window);
    }
    bool saveUserPatch(user_synth::Preset preset) {
        if (patchFile == juce::File{} || !patchFileReadable) return false;
        auto updated = userPresets;
        const auto found = std::find_if(updated.begin(), updated.end(),
            [&](const auto& saved) { return saved.name.equalsIgnoreCase(preset.name); });
        if (found == updated.end()) updated.push_back(std::move(preset));
        else {
            if (preset.tags.isEmpty()) preset.tags = found->tags;   // the editor knows nothing of them
            *found = std::move(preset);
        }
        if (!user_synth::save(patchFile, updated)) return false;
        userPresets = std::move(updated);
        rebuild();
        return true;
    }
    // INST-08: rename, tag and delete, for the selected saved patch. Factory sounds are fixed.
    enum ManageItem { manageRename = 1, manageTags, manageDelete };
    void showManageMenu() {
        const int selected = selectedPreset();
        if (selected < presetCount) return;
        const auto name = userPresets[static_cast<std::size_t>(selected - presetCount)].name;
        juce::PopupMenu menu, remove;
        menu.addItem(manageRename, "Rename...");
        menu.addItem(manageTags, "Tags...");
        remove.addItem(manageDelete, "Delete \"" + name + "\" (cannot be undone)");   // a second step, as there is no Undo for it
        menu.addSubMenu("Delete", remove);
        juce::Component::SafePointer<PresetBrowser> safe(this);
        std::function<void(int)> done = [safe, name](int item) { if (safe != nullptr && item != 0) safe->manageChosen(name, item); };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&manage), std::move(done));
    }
    void ask(const juce::String& title, const juce::String& message, const juce::String& initial, int maxChars, std::function<void(const juce::String&)> accept) {
        if (textPrompt) textPrompt(title, initial, std::move(accept));
        else ui::promptText(title, message, initial, this, std::move(accept), maxChars);
    }
    std::vector<user_synth::Preset>::iterator savedPatch(std::vector<user_synth::Preset>& list, const juce::String& name) const {
        return std::find_if(list.begin(), list.end(), [&](const auto& saved) { return saved.name.equalsIgnoreCase(name); });
    }
    void manageChosen(const juce::String& name, int item) {
        const auto found = savedPatch(userPresets, name);
        if (found == userPresets.end()) return;
        juce::Component::SafePointer<PresetBrowser> safe(this);
        if (item == manageRename)
            ask("Rename patch", "Name", found->name, user_synth::maxNameLength, [safe, name](const juce::String& text) { if (safe != nullptr) safe->renamePatch(name, text.trim()); });
        else if (item == manageTags)
            ask("Tags", "Search words for this patch, separated by spaces", found->tags, user_synth::maxTagsLength,
                [safe, name](const juce::String& text) { if (safe != nullptr) safe->tagPatch(name, text.trim()); });
        else if (item == manageDelete) deletePatch(name);
    }
    void renamePatch(const juce::String& from, const juce::String& to) {
        auto updated = userPresets;
        const auto found = savedPatch(updated, from);
        if (found == updated.end() || to == found->name) return;
        if (to.isEmpty()) { say("A patch needs a name."); return; }
        if (const auto other = savedPatch(updated, to); other != updated.end() && other != found) { say("Another saved patch is called " + other->name + "."); return; }
        found->name = to;
        if (!storePatches(std::move(updated))) return;
        if (favourites.erase("u:" + from.toLowerCase())) { favourites.insert("u:" + to.toLowerCase()); saveFavourites(); }   // its star goes with it
        rebuild();
    }
    void tagPatch(const juce::String& name, const juce::String& words) {
        auto updated = userPresets;
        const auto found = savedPatch(updated, name);
        if (found == updated.end() || words == found->tags) return;
        found->tags = words;
        if (storePatches(std::move(updated))) rebuild();
    }
    void deletePatch(const juce::String& name) {
        auto updated = userPresets;
        const auto found = savedPatch(updated, name);
        if (found == updated.end()) return;
        updated.erase(found);
        if (!storePatches(std::move(updated))) return;
        if (favourites.erase("u:" + name.toLowerCase())) saveFavourites();
        list.deselectAllRows();   // the rows after it move up: keep none of them selected by accident
        rebuild();
    }
    bool storePatches(std::vector<user_synth::Preset> updated) {
        if (patchFile == juce::File{} || !patchFileReadable || !user_synth::save(patchFile, updated)) {
            say("The saved patches could not be written.");
            return false;
        }
        userPresets = std::move(updated);
        return true;
    }
    void say(const juce::String& text) { current.setText(text, juce::dontSendNotification); }

    void updateButtons() {
        manage.setEnabled(selectedPreset() >= presetCount);
        editPatch.setEnabled(selectedPreset() >= 0);
        favourite.setEnabled(selectedPreset() >= 0);
        favourite.setButtonText(isFavourite(selectedPreset()) ? "Unstar" : "Favourite");
        preview.setEnabled(selectedPreset() >= 0); use.setEnabled(canUse());
        useOnTrack.setEnabled(applyEnabled && selectedPreset() >= presetCount);
        useOnRack.setEnabled(applyEnabled && selectedPreset() >= presetCount); empty.setVisible(matches.empty());
        soundButton.setEnabled(applyEnabled && (currentKind() == Waveform::drum || currentKind() == Waveform::string));
    }
    Waveform currentKind() const { return presets[static_cast<std::size_t>(currentPreset)].waveform; }
    void showSoundMenu() {
        if (!soundButton.isEnabled()) return;
        const bool drum = currentKind() == Waveform::drum, bowed = presets[static_cast<std::size_t>(currentPreset)].stringBow != 0;
        auto menu = drum ? sound_menu::drumMenu(1, liveDrum, true) : sound_menu::stringMenu(1, liveStrings, true, bowed);
        juce::Component::SafePointer<PresetBrowser> safe(this);
        std::function<void(int)> done = [safe, drum, bowed](int id) {
            if (safe == nullptr || id == 0) return;
            if (drum) { if (const auto d = sound_menu::chooseDrum(1, id, safe->liveDrum); d && safe->onDrumSettings) safe->onDrumSettings(*d); }
            else if (const auto s = sound_menu::chooseStrings(1, id, safe->liveStrings, bowed); s && safe->onStringSettings) safe->onStringSettings(*s);
        };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&soundButton), std::move(done));
    }
    void rebuild() {
        const int previous = selectedPreset(); stop(); matches.clear();
        const auto terms = juce::StringArray::fromTokens(search.getText().toLowerCase(), false);
        for (int i = 0; i < presetCount; ++i) {
            if (favouritesOnly.getToggleState() && !isFavourite(i)) continue;
            const auto text = (juce::String(presetNames[static_cast<std::size_t>(i)]) + " " + preset_names::synthName(i) + " " + tags[static_cast<std::size_t>(i)] + (isFavourite(i) ? " favourite fav" : "")).toLowerCase();
            bool match = true; for (const auto& term : terms) if (term.isNotEmpty() && !text.contains(term)) match = false;
            if (match) matches.push_back(i);
        }
        for (std::size_t i = 0; i < userPresets.size(); ++i) {
            if (favouritesOnly.getToggleState() && !isFavourite(presetCount + static_cast<int>(i))) continue;
            const auto text = (userPresets[i].name + " user " + userPresets[i].tags + " " + tags[static_cast<std::size_t>(userPresets[i].base)]
                               + (isFavourite(presetCount + static_cast<int>(i)) ? " favourite fav" : "")).toLowerCase();
            if (std::all_of(terms.begin(), terms.end(), [&](const auto& term) { return term.isEmpty() || text.contains(term); }))
                matches.push_back(presetCount + static_cast<int>(i));
        }
        std::stable_partition(matches.begin(), matches.end(), [this](int preset) { return isFavourite(preset); });   // starred first
        list.updateContent();
        const auto found = std::find(matches.begin(), matches.end(), previous);
        if (matches.empty()) list.deselectAllRows();
        else list.selectRow(found != matches.end() ? static_cast<int>(found - matches.begin()) : 0);
        updateButtons(); repaint();
    }
    void audition() {
        const int selected = selectedPreset();
        if (selected >= presetCount && onPatchAudition)
            onPatchAudition(userPresets[static_cast<std::size_t>(selected - presetCount)].patch, true);
        else if (selected >= 0 && selected < presetCount && onAudition) onAudition(selected);
    }
    int getNumRows() override { return resultCount(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
        if (row < 0 || row >= resultCount()) return;
        if (selected) g.fillAll(ui::colours::accent.withAlpha(.2f));
        g.setColour(ui::colours::text); g.setFont(ui::font(12));
        const int preset = matches[static_cast<std::size_t>(row)];
        const auto label = juce::String(isFavourite(preset) ? juce::CharPointer_UTF8("\xe2\x98\x85 ") : juce::CharPointer_UTF8(""))
            + (preset < presetCount ? preset_names::synthName(preset)
                                    : userPresets[static_cast<std::size_t>(preset - presetCount)].name + " (User)");
        g.drawText(label, 8, 0, width - 16, height, juce::Justification::centredLeft);
    }
    void selectedRowsChanged(int) override { stop(); updateButtons(); }
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override { audition(); }
    void returnKeyPressed(int) override { audition(); }
    void deleteKeyPressed(int) override { stop(); }
    juce::TextEditor search;
    juce::ListBox list;
    juce::Label empty, current;
    juce::TextButton preview, stopButton, use, soundButton, editPatch, useOnTrack, useOnRack, favourite, manage;
    juce::ToggleButton favouritesOnly;
    juce::File favouritesFile;
    std::set<juce::String> favourites;
    juce::File patchFile;
    std::vector<user_synth::Preset> userPresets;
    bool patchFileReadable{};
    DrumSettings liveDrum;
    StringSettings liveStrings;
    std::vector<int> matches;
    int currentPreset{};
    bool currentCustom{};
    Patch currentCustomPatch{};
    bool applyEnabled{true};
};
} // namespace alien
