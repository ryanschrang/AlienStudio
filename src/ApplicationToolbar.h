#pragma once
#include "CommandPaletteSearch.h"
#include "Keymap.h"
#include "StudioWidgets.h"
#include "ViewRegistry.h"
#include <array>
#include <functional>
#include <set>
#include <vector>
#include <utility>

namespace alien {

// Window-level menus reuse the existing application actions. State is queried
// when a menu opens AND when a result arrives, so a stale popup cannot start a
// file operation after a recording/export began. All callbacks are message-thread only.
class ApplicationToolbar final : public juce::Component, public juce::MenuBarModel {
public:
    static constexpr int height = 28;
    enum Command {
        newProject = 1000, openProject, save, saveAs, savePortable, exportSong, exportLoop, quit,
        undo, redo, devices, keyboard, playStop, record, metronome, songMode,
        audioSettings, midiSettings, recordingOptions, plugins, recoverTakes, shortcuts, about,
        detachView, dockView, dockAllViews, saveWindowLayout, resetWindowLayout, keepVersionHistory,
        separateAudioStems,
        addStemsFromFolder,
        newEmptyProject, saveTemplate, saveDefaultTemplate, clearDefaultTemplate, clearRecentProjects,
        importTracks,                            // File > Import tracks from project..., REQ-08
        commandPalette,                          // Help > Command palette... (Ctrl+K), PARITY-23
        scriptConsole, publishSnapshot, openSharedSnapshot,
        oscSettings = 1070,                      // Options > OSC remote control..., PARITY-19
        importForeignProject = 1071,             // File > Import project from another DAW..., REQ-30
        exportForeignProject = 1072,             // File > Export to DAWproject..., REQ-30
        chordAssistant = 1073,                   // Tools > Chord assistant..., INTEL-01
        sessionPlayers = 1074,                   // Tools > Session players..., PLAYER-01
        djModule = 1090,                         // Tools > DJ module... (DJ-01), shown only when a DJ module file exists
        userManual = 1080, whatsNew,             // Help > User manual / What's New (PDFs beside the app)
        presetBrowser = 1100, sampleBrowser, pluginBrowser,
        exportMidi = 1050,
        savePreview = 1110,                      // File > Save preview for the Open dialog, REQ-25
        undoHistory,                             // Edit > Undo history..., REQ-26
        fileNaming,                              // File > File naming..., REQ-24
        chooseBackupFolder = 1120, backUpNow, openBackupFolder, stopBackups,   // File > Backup folder, CLOUD-01
        openPluginsOff = 1060, loadOffPlugins,
        viewBase = 2000,                         // View > one item per view, in viewMenu order
        versionBase = 2100, versionCount = 20,   // File > Open previous version, newest first (CLOUD-01)
        recentBase = 2200, recentCount = 10,     // File > Open recent, most recent first
        templateBase = 2300, templateCount = 32  // File > New from template
    };
    struct State {
        bool busy{}, recording{}, playing{}, deviceView{}, keyboardVisible{};
        bool metronome{}, songMode{}, hasSong{}, hasLoop{};
        bool viewDetached{}, hasDetachedViews{};
        views::Id view{views::steps};            // the view showing; empty for none
        juce::String undoLabel, redoLabel;
        bool pluginsOff{};
        bool djModuleFound{};
    };
    std::function<State()> queryState;
    // CLOUD-01: whether saves keep versions, and the open project's kept versions (newest first). Asked only
    // when the File menu opens, since it reads the disk.
    struct Versions { bool keep{}; juce::StringArray labels; };
    std::function<Versions()> queryVersions;
    // CLOUD-01: the folder saves are backed up to; empty when that is off. Asked only when the File menu opens.
    std::function<juce::String()> queryBackupFolder;
    struct RecentProjects { juce::StringArray labels; };
    std::function<RecentProjects()> queryRecentProjects;
    struct Templates { bool hasDefault{}; juce::StringArray labels; };
    std::function<Templates()> queryTemplates;
    std::function<void(int)> onCommand;
    keys::Keymap keymap = keys::Keymap::stock();
    void setKeymap(const keys::Keymap& next) { keymap = next; menuItemsChanged(); }

    ApplicationToolbar() : menus(this) {
        setName("Application settings toolbar");
        addAndMakeVisible(menus);
        menus.setName("Application menus");
        menus.setColour(juce::PopupMenu::backgroundColourId, ui::colours::raised);
        addAndMakeVisible(audio); addAndMakeVisible(midi);
        audio.onClick = [this] { menuItemSelected(audioSettings, 4); };
        midi.onClick = [this] { menuItemSelected(midiSettings, 4); };
        addAndMakeVisible(piano);
        piano.setGlyph(ui::Glyph::piano); piano.setIconOnly(true);
        piano.setClickingTogglesState(true);
        piano.onClick = [this] { menuItemSelected(keyboard, 2); };
        addAndMakeVisible(detach);
        detach.setGlyph(ui::Glyph::detach); detach.setIconOnly(true);
        detach.onClick = [this] { menuItemSelected(detachView, 2); };
        applyLanguageLabels();
    }
    ~ApplicationToolbar() override { menus.setModel(nullptr); }

    void applyLanguageLabels() {
        audio.setButtonText(locale::tr(locale::Id::toolbarAudioSettings));
        midi.setButtonText(locale::tr(locale::Id::toolbarMidi));
        audio.setName(locale::tr(locale::Id::openAudioSettingsName));
        midi.setName(locale::tr(locale::Id::openMidiSettingsName));
        audio.setTooltip(locale::tr(locale::Id::tooltipAudioSettings));
        midi.setTooltip(locale::tr(locale::Id::tooltipMidiSettings));
        piano.setButtonText("Piano");
        piano.setName(locale::tr(locale::Id::showHidePianoName));
        detach.setButtonText(locale::tr(locale::Id::detachCurrentView));
        detach.setName(locale::tr(locale::Id::detachWorkspaceName));
        refreshState();
        menuItemsChanged();
    }

    juce::StringArray getMenuBarNames() override {
        return {
            locale::tr(locale::Id::menuFile),
            locale::tr(locale::Id::menuEdit),
            locale::tr(locale::Id::menuView),
            locale::tr(locale::Id::menuTransport),
            locale::tr(locale::Id::menuOptions),
            locale::tr(locale::Id::menuHelp),
            locale::tr(locale::Id::menuTools)
        };
    }
    // The View menu's view items, in the order shown. A command id is viewBase plus the place here.
    struct ViewItem { views::Id view; locale::Id name; };
    static constexpr std::array<ViewItem, 9> viewMenu{{
        {views::steps, locale::Id::viewSteps}, {views::pianoRoll, locale::Id::viewPianoRoll}, {views::session, locale::Id::viewSession},
        {views::mixer, locale::Id::viewMixer}, {views::drums, locale::Id::viewDrums}, {views::song, locale::Id::viewSong},
        {views::audioLab, locale::Id::viewAudioLab}, {views::plugins, locale::Id::viewPlugins}, {views::rack, locale::Id::viewChannelRack}
    }};
    // The view a View-menu command shows, or the empty id for any other command.
    static constexpr views::Id viewForCommand(int id) noexcept {
        return id >= viewBase && id < viewBase + static_cast<int>(viewMenu.size()) ? viewMenu[static_cast<std::size_t>(id - viewBase)].view : views::Id{};
    }
    // The View-menu command that shows a view, or 0 for a view the menu does not list.
    static constexpr int commandForView(views::Id view) noexcept {
        for (std::size_t i = 0; i < viewMenu.size(); ++i) if (viewMenu[i].view == view) return viewBase + static_cast<int>(i);
        return 0;
    }
    State currentState() const { return queryState ? queryState() : State{}; }
    static bool enabled(int id, const State& s) {
        if (!viewForCommand(id).empty()) return true;
        const bool idle = !s.busy && !s.recording;
        if (id >= versionBase && id < versionBase + versionCount) return idle;
        if (id >= recentBase && id < recentBase + recentCount) return idle;
        if (id >= templateBase && id < templateBase + templateCount) return idle;
        switch (id) {
            case newProject: case openProject: case save: case saveAs: case savePortable:
            case newEmptyProject: case saveTemplate: case saveDefaultTemplate: case clearDefaultTemplate: case clearRecentProjects:
            case saveWindowLayout: case resetWindowLayout: case openPluginsOff: case importTracks: case importForeignProject: case exportForeignProject: return idle;
            case loadOffPlugins: return idle && s.pluginsOff;
            case djModule: return true;
            case separateAudioStems: case addStemsFromFolder: case scriptConsole: case publishSnapshot: case openSharedSnapshot: return idle;
            case exportSong: return idle && s.hasSong;
            case exportLoop: return idle && s.hasSong && s.hasLoop;
            case exportMidi: return idle && s.hasSong;
            case savePreview: return idle && s.hasSong;
            case undoHistory: case fileNaming: return idle;
            case undo: return idle && s.undoLabel.isNotEmpty();
            case redo: return idle && s.redoLabel.isNotEmpty();
            case audioSettings: case recordingOptions: case recoverTakes: case songMode: case oscSettings: case chordAssistant: case sessionPlayers: return idle;
            case record: return !s.busy || s.recording;
            case devices: case keyboard: case playStop: case metronome: case midiSettings:
            case plugins: case sampleBrowser: case presetBrowser: case pluginBrowser: case shortcuts: case about: case quit: case commandPalette:
            case userManual: case whatsNew:
            case keepVersionHistory: case chooseBackupFolder: case openBackupFolder: case stopBackups: return true;
            case backUpNow: return idle;
            case detachView: return !s.deviceView && !s.view.empty();
            case dockView: return !s.deviceView && s.viewDetached;
            case dockAllViews: return s.hasDetachedViews;
            default: return false;
        }
    }
    juce::PopupMenu getMenuForIndex(int index, const juce::String&) override { return buildMenu(index); }
    // PARITY-23: every menu action a person can run with no arguments, for the command palette. Built from the
    // live menus so labels (Undo ...), shortcuts and enabled state always match what the menus show.
    std::vector<palette::Entry> paletteEntries() const {
        std::vector<palette::Entry> out; std::set<int> seen;
        const auto names = const_cast<ApplicationToolbar*>(this)->getMenuBarNames();
        std::function<void(const juce::PopupMenu&, const juce::String&)> walk = [&](const juce::PopupMenu& menu, const juce::String& group) {
            juce::PopupMenu::MenuItemIterator it(menu, false);
            while (it.next()) {
                const auto& item = it.getItem();
                if (item.isSeparator || item.isSectionHeader) continue;
                if (auto* sub = item.subMenu.get()) { walk(*sub, group + " > " + item.text); continue; }
                if (item.itemID == 0 || item.text.isEmpty() || !seen.insert(item.itemID).second) continue;
                out.push_back({item.itemID, item.text, group, item.shortcutKeyDescription, item.isEnabled});
            }
        };
        for (int i = 0; i < names.size(); ++i) walk(buildMenu(i), names[i]);
        return out;
    }
    juce::PopupMenu buildMenu(int index) const {
        const auto s = currentState(); juce::PopupMenu menu;
        auto item = [&](int id, juce::String text, juce::String shortcut = {}, bool ticked = false) {
            juce::PopupMenu::Item entry(text); entry.itemID = id; entry.isEnabled = enabled(id, s);
            entry.isTicked = ticked; entry.shortcutKeyDescription = shortcut; menu.addItem(std::move(entry));
        };
        switch (index) {
            case 0:
                item(newProject, locale::tr(locale::Id::newProject), keymap.shortcutFor(keys::Action::newProject));
                {
                    const auto templates = queryTemplates ? queryTemplates() : Templates{};
                    juce::PopupMenu fromTemplate;
                    auto subItem = [&](int id, juce::String text, bool isEnabled) {
                        juce::PopupMenu::Item entry(text); entry.itemID = id; entry.isEnabled = isEnabled;
                        fromTemplate.addItem(std::move(entry));
                    };
                    subItem(newEmptyProject, locale::tr(locale::Id::emptySession), enabled(newEmptyProject, s));
                    if (templates.labels.size() > 0) {
                        fromTemplate.addSeparator();
                        for (int i = 0; i < templates.labels.size() && i < templateCount; ++i)
                            subItem(templateBase + i, templates.labels[i], enabled(templateBase + i, s));
                    }
                    fromTemplate.addSeparator();
                    subItem(saveTemplate, locale::tr(locale::Id::saveAsTemplate), enabled(saveTemplate, s));
                    subItem(saveDefaultTemplate, locale::tr(locale::Id::saveAsDefaultTemplate), enabled(saveDefaultTemplate, s));
                    subItem(clearDefaultTemplate, locale::tr(locale::Id::clearDefaultTemplate),
                            enabled(clearDefaultTemplate, s) && templates.hasDefault);
                    menu.addSubMenu(locale::tr(locale::Id::newFromTemplate), fromTemplate, enabled(newEmptyProject, s));
                }
                item(openProject, locale::tr(locale::Id::openProject), keymap.shortcutFor(keys::Action::openProject));
                item(openPluginsOff, locale::tr(locale::Id::openPluginsOff));
                item(importTracks, locale::tr(locale::Id::importTracks));
                item(importForeignProject, locale::tr(locale::Id::importForeignProject));
                if (s.pluginsOff) item(loadOffPlugins, locale::tr(locale::Id::loadOffPlugins));
                {
                    const auto recent = queryRecentProjects ? queryRecentProjects() : RecentProjects{};
                    juce::PopupMenu recentMenu;
                    for (int i = 0; i < recent.labels.size() && i < recentCount; ++i) {
                        juce::PopupMenu::Item entry(recent.labels[i]); entry.itemID = recentBase + i;
                        entry.isEnabled = enabled(recentBase + i, s);
                        recentMenu.addItem(std::move(entry));
                    }
                    if (recent.labels.size() > 0) {
                        recentMenu.addSeparator();
                        juce::PopupMenu::Item clearEntry(locale::tr(locale::Id::clearRecentProjects));
                        clearEntry.itemID = clearRecentProjects;
                        clearEntry.isEnabled = enabled(clearRecentProjects, s);
                        recentMenu.addItem(std::move(clearEntry));
                    }
                    menu.addSubMenu(locale::tr(locale::Id::openRecent), recentMenu,
                                    recent.labels.size() > 0 && enabled(recentBase, s));
                }
                menu.addSeparator();
                item(save, locale::tr(locale::Id::save), keymap.shortcutFor(keys::Action::save));
                item(saveAs, locale::tr(locale::Id::saveAs), keymap.shortcutFor(keys::Action::saveAs));
                item(savePortable, locale::tr(locale::Id::savePortable)); menu.addSeparator();
                item(publishSnapshot, locale::tr(locale::Id::publishSharedSnapshot));
                item(openSharedSnapshot, locale::tr(locale::Id::openSharedSnapshot));
                menu.addSeparator();
                {
                    const auto versions = queryVersions ? queryVersions() : Versions{};
                    item(keepVersionHistory, locale::tr(locale::Id::keepVersionHistory), {}, versions.keep);
                    juce::PopupMenu earlier;
                    for (int i = 0; i < versions.labels.size() && i < versionCount; ++i) {
                        juce::PopupMenu::Item entry(versions.labels[i]); entry.itemID = versionBase + i;
                        entry.isEnabled = enabled(versionBase + i, s);
                        earlier.addItem(std::move(entry));
                    }
                    menu.addSubMenu(locale::tr(locale::Id::openPreviousVersion), earlier,
                                    versions.labels.size() > 0 && enabled(versionBase, s));
                }
                {   // CLOUD-01
                    const auto folder = queryBackupFolder ? queryBackupFolder() : juce::String{};
                    juce::PopupMenu backup;
                    const auto subItem = [&](int id, juce::String text) {
                        juce::PopupMenu::Item entry(text); entry.itemID = id; entry.isEnabled = enabled(id, s);
                        backup.addItem(std::move(entry));
                    };
                    if (folder.isNotEmpty()) backup.addSectionHeader(folder);
                    subItem(chooseBackupFolder, locale::tr(locale::Id::chooseBackupFolder));
                    if (folder.isNotEmpty()) {
                        subItem(backUpNow, locale::tr(locale::Id::backUpNow));
                        subItem(openBackupFolder, locale::tr(locale::Id::openBackupFolder));
                        subItem(stopBackups, locale::tr(locale::Id::stopBackups));
                    }
                    menu.addSubMenu(locale::tr(locale::Id::backupFolder), backup);
                }
                menu.addSeparator();
                item(exportSong, locale::tr(locale::Id::exportSong));
                item(exportLoop, locale::tr(locale::Id::exportLoop));
                item(exportMidi, locale::tr(locale::Id::exportMidi));
                item(exportForeignProject, locale::tr(locale::Id::exportForeignProject));
                item(savePreview, "Save preview for the Open dialog");
                item(fileNaming, "File naming...");
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
                item(separateAudioStems, locale::tr(locale::Id::separateAudioStems));
#endif
                item(addStemsFromFolder, locale::tr(locale::Id::addStemsFromFolder));
                menu.addSeparator(); item(quit, locale::tr(locale::Id::exitApp)); break;
            case 1:
                item(undo, s.undoLabel.isEmpty() ? locale::tr(locale::Id::undo)
                                                 : locale::tr(locale::Id::undoNamed) + s.undoLabel,
                     keymap.shortcutFor(keys::Action::undo));
                item(redo, s.redoLabel.isEmpty() ? locale::tr(locale::Id::redo)
                                                 : locale::tr(locale::Id::redoNamed) + s.redoLabel,
                     keymap.shortcutFor(keys::Action::redo)); item(undoHistory, "Undo history..."); break;
            case 2: {
                for (std::size_t i = 0; i < viewMenu.size(); ++i)
                    item(viewBase + static_cast<int>(i), locale::tr(viewMenu[i].name), {}, !s.deviceView && s.view == viewMenu[i].view);
                menu.addSeparator();
                item(presetBrowser, locale::tr(locale::Id::factoryPresetBrowser));
                item(sampleBrowser, locale::tr(locale::Id::localSampleBrowser));
                item(pluginBrowser, locale::tr(locale::Id::pluginBrowser));
                item(devices, locale::tr(locale::Id::devicesMidiInput), {}, s.deviceView);
                item(keyboard, locale::tr(locale::Id::showOnScreenKeyboard), {}, s.keyboardVisible);
                menu.addSeparator();
                item(detachView, s.viewDetached ? locale::tr(locale::Id::showDetachedView)
                                                : locale::tr(locale::Id::detachCurrentView));
                item(dockView, locale::tr(locale::Id::dockCurrentView));
                item(dockAllViews, locale::tr(locale::Id::dockAllViews));
                menu.addSeparator();
                item(saveWindowLayout, locale::tr(locale::Id::saveWindowLayout));
                item(resetWindowLayout, locale::tr(locale::Id::resetWindowLayout)); break;
            }
            case 3:
                item(playStop, s.playing ? locale::tr(locale::Id::stopPlayback)
                                         : locale::tr(locale::Id::startPlayback));
                item(record, s.recording ? locale::tr(locale::Id::stopRecording)
                                         : locale::tr(locale::Id::record)); menu.addSeparator();
                item(metronome, locale::tr(locale::Id::metronome), {}, s.metronome);
                item(songMode, locale::tr(locale::Id::songMode), {}, s.songMode);
                item(recordingOptions, locale::tr(locale::Id::recordingOptions)); break;
            case 4:
                item(audioSettings, locale::tr(locale::Id::audioSettings),
                     keymap.shortcutFor(keys::Action::audioSettings));
                item(midiSettings, locale::tr(locale::Id::midiInputControllerSettings));
                item(oscSettings, locale::tr(locale::Id::oscRemoteSettings));
                item(recordingOptions, locale::tr(locale::Id::recordingOptions));
                item(plugins, locale::tr(locale::Id::pluginInstrumentsFx));
                menu.addSeparator(); item(recoverTakes, locale::tr(locale::Id::recoverRecordedTakes));
                menu.addSeparator(); item(shortcuts, locale::tr(locale::Id::themeShortcutsScaling)); break;
            case 5:
                item(userManual, locale::tr(locale::Id::userManual));
                item(whatsNew, locale::tr(locale::Id::whatsNew));
                menu.addSeparator();
                item(shortcuts, locale::tr(locale::Id::themeShortcutsScaling));
                item(commandPalette, locale::tr(locale::Id::commandPalette),
                     keymap.shortcutFor(keys::Action::commandPalette));
                item(about, locale::tr(locale::Id::aboutAlienStudio)); break;
            case 6:
                item(scriptConsole, locale::tr(locale::Id::scriptConsole));
                item(chordAssistant, "Chord assistant...");
                item(sessionPlayers, "Session players...");
                if (s.djModuleFound) item(djModule, locale::tr(locale::Id::djModule));
                break;
            default: break;
        }
        return menu;
    }
    void menuItemSelected(int id, int) override {
        if (enabled(id, currentState()) && onCommand) onCommand(id);
    }
    void openMenus() { menus.showMenu(0); }
    void refreshState() {
        const auto s = currentState();
        audio.setEnabled(enabled(audioSettings, s)); midi.setEnabled(enabled(midiSettings, s));
        piano.setToggleState(s.keyboardVisible, juce::dontSendNotification);
        piano.setTooltip(s.keyboardVisible ? locale::tr(locale::Id::tooltipHidePiano)
                                           : locale::tr(locale::Id::tooltipShowPiano));
        detach.setEnabled(enabled(detachView, s));
        detach.setToggleState(s.viewDetached, juce::dontSendNotification);
        detach.setTooltip(s.viewDetached ? locale::tr(locale::Id::tooltipFocusDetachedView)
                                         : locale::tr(locale::Id::tooltipDetachView));
    }
    void resized() override {
        auto r = getLocalBounds().reduced(8, 2);
        midi.setBounds(r.removeFromRight(64)); r.removeFromRight(6);
        audio.setBounds(r.removeFromRight(108)); r.removeFromRight(8);
        piano.setBounds(r.removeFromRight(34)); r.removeFromRight(8);
        detach.setBounds(r.removeFromRight(34)); r.removeFromRight(8);
        menus.setBounds(r);
    }
    void paint(juce::Graphics& g) override {
        g.fillAll(ui::colours::raised); g.setColour(ui::colours::lineStrong);
        g.fillRect(0, getHeight() - 1, getWidth(), 1);
    }
private:
    juce::MenuBarComponent menus;
    juce::TextButton audio, midi;
    ui::GlyphButton piano, detach;
};
}
