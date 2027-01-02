#pragma once
#include "CommandPaletteSearch.h"
#include "Keymap.h"
#include "StudioWidgets.h"
#include "ViewRegistry.h"
#include <array>
#include <functional>
#include <optional>
#include <vector>
#include <utility>

namespace alien {

// Window-level menus reuse the existing application actions. State is queried
// when a menu opens AND when a result arrives, so a stale popup cannot start a
// file operation after a recording/export began. All callbacks are message-thread only.
class ApplicationToolbar final : public juce::Component, public juce::MenuBarModel, public commands::AppIds {
public:
    static constexpr int height = 28;
    using State = commands::AppState;
    std::function<State()> queryState;
    // CLOUD-01: whether saves keep versions, and the open project's kept versions (newest first). Asked only
    // when the File menu opens, since it reads the disk.
    using Versions = commands::AppVersions;
    std::function<Versions()> queryVersions;
    // CLOUD-01: the folder saves are backed up to; empty when that is off. Asked only when the File menu opens.
    std::function<juce::String()> queryBackupFolder;
    using RecentProjects = commands::AppRecentProjects;
    std::function<RecentProjects()> queryRecentProjects;
    using Templates = commands::AppTemplates;
    std::function<Templates()> queryTemplates;
    std::function<void(int)> onCommand;
    keys::Keymap keymap = keys::Keymap::stock();
    void setKeymap(const keys::Keymap& next) { keymap = next; menuItemsChanged(); }

    ApplicationToolbar() : menus(this) {
        // UISCALE-05: the commands, bound to this toolbar's state. The menus and the palette below read them.
        commands::registerAppCommands(registry, {
            [this] { return currentState(); },
            [this] { return currentVersions(); },
            [this] { return currentBackupFolder(); },
            [this] { return currentRecentProjects(); },
            [this] { return currentTemplates(); },
            [this](int number) { if (onCommand) onCommand(number); }
        });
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

    // Every command of the main window, in the order they were declared (AppCommands.h).
    const commands::Registry& commandRegistry() const noexcept { return registry; }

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
    using ViewItem = commands::ViewItem;
    static constexpr const std::array<ViewItem, 8>& viewMenu = commands::viewMenu;
    // The view a View-menu command shows, or the empty id for any other command.
    static constexpr views::Id viewForCommand(int id) noexcept {
        return id >= viewBase && id < viewBase + static_cast<int>(viewMenu.size()) ? viewMenu[static_cast<std::size_t>(id - viewBase)].view : views::Id{};
    }
    // The View-menu command that shows a view, or 0 for a view the menu does not list.
    static constexpr int commandForView(views::Id view) noexcept {
        for (std::size_t i = 0; i < viewMenu.size(); ++i) if (viewMenu[i].view == view) return viewBase + static_cast<int>(i);
        return 0;
    }
    // Inside a menu or palette build each query is asked once and kept until the build ends.
    State currentState() const { return asked(frameState, queryState); }
    // The rows that are data rather than commands (a recent project, a template, a kept version).
    static bool isListRow(int id) noexcept {
        return (id >= versionBase && id < versionBase + versionCount) || (id >= recentBase && id < recentBase + recentCount)
            || (id >= templateBase && id < templateBase + templateCount);
    }
    // Whether a command's enabled test passes for a state. The registry holds the tests (AppCommands.h).
    static bool enabled(int id, const State& s) {
        if (isListRow(id)) return commands::appIdle(s);
        return commands::appEnabled(id, s);
    }
    juce::PopupMenu getMenuForIndex(int index, const juce::String&) override { return buildMenu(index); }
    // PARITY-23: every action a person can run with no arguments, for the command palette: the registry's
    // commands that are shown now, then the list rows. Labels (Undo ...), shortcuts and enabled state are the
    // ones the menus show, because both read the registry.
    std::vector<palette::Entry> paletteEntries() const {
        const Frame frame(*this);
        auto out = palette::entriesFor(registry, [this](const juce::String& id) { return keymap.shortcutFor(id); });
        const bool idle = commands::appIdle(currentState());
        const auto fileMenu = locale::tr(locale::Id::menuFile) + " > ";
        const auto rows = [&](const juce::StringArray& labels, int base, int count, locale::Id subMenu) {
            for (int i = 0; i < labels.size() && i < count; ++i)
                if (labels[i].isNotEmpty()) out.push_back({base + i, labels[i], fileMenu + locale::tr(subMenu), {}, idle});
        };
        rows(currentTemplates().labels, templateBase, templateCount, locale::Id::newFromTemplate);
        rows(currentRecentProjects().labels, recentBase, recentCount, locale::Id::openRecent);
        rows(currentVersions().labels, versionBase, versionCount, locale::Id::openPreviousVersion);
        return out;
    }
    // The order of each menu is written here; what an item says and whether it is enabled, ticked or shown
    // comes from the registry.
    juce::PopupMenu buildMenu(int index) const {
        const Frame frame(*this);
        const bool idle = commands::appIdle(currentState());
        juce::PopupMenu menu;
        const auto addTo = [&](juce::PopupMenu& target, int id) {
            const auto* command = registry.findNumber(id);
            if (command == nullptr || !command->visible()) return;
            juce::PopupMenu::Item entry(command->text()); entry.itemID = id; entry.isEnabled = command->enabled();
            entry.isTicked = command->ticked(); entry.shortcutKeyDescription = keymap.shortcutFor(command->id);
            target.addItem(std::move(entry));
        };
        const auto item = [&](int id) { addTo(menu, id); };
        const auto rows = [&](juce::PopupMenu& target, const juce::StringArray& labels, int base, int count) {
            for (int i = 0; i < labels.size() && i < count; ++i) {
                juce::PopupMenu::Item entry(labels[i]); entry.itemID = base + i; entry.isEnabled = idle;
                target.addItem(std::move(entry));
            }
        };
        switch (index) {
            case 0:
                item(newProject);
                {
                    const auto templates = currentTemplates();
                    juce::PopupMenu fromTemplate;
                    addTo(fromTemplate, newEmptyProject);
                    fromTemplate.addSeparator();
                    for (const int genre : {genreEdm, genrePop, genreRock, genrePunk}) addTo(fromTemplate, genre);
                    if (templates.labels.size() > 0) {
                        fromTemplate.addSeparator();
                        rows(fromTemplate, templates.labels, templateBase, templateCount);
                    }
                    fromTemplate.addSeparator();
                    addTo(fromTemplate, saveTemplate);
                    addTo(fromTemplate, saveDefaultTemplate);
                    addTo(fromTemplate, clearDefaultTemplate);
                    menu.addSubMenu(locale::tr(locale::Id::newFromTemplate), fromTemplate, idle);
                }
                item(openProject);
                item(openPluginsOff);
                item(importTracks);
                item(importForeignProject);
                item(loadOffPlugins);
                {
                    const auto recent = currentRecentProjects();
                    juce::PopupMenu recentMenu;
                    rows(recentMenu, recent.labels, recentBase, recentCount);
                    if (recent.labels.size() > 0) {
                        recentMenu.addSeparator();
                        addTo(recentMenu, clearRecentProjects);
                    }
                    menu.addSubMenu(locale::tr(locale::Id::openRecent), recentMenu, recent.labels.size() > 0 && idle);
                }
                menu.addSeparator();
                item(save);
                item(saveAs);
                item(savePortable); menu.addSeparator();
                item(publishSnapshot);
                item(openSharedSnapshot);
                menu.addSeparator();
                {
                    const auto versions = currentVersions();
                    item(keepVersionHistory);
                    juce::PopupMenu earlier;
                    rows(earlier, versions.labels, versionBase, versionCount);
                    menu.addSubMenu(locale::tr(locale::Id::openPreviousVersion), earlier, versions.labels.size() > 0 && idle);
                }
                {   // CLOUD-01
                    const auto folder = currentBackupFolder();
                    juce::PopupMenu backup;
                    if (folder.isNotEmpty()) backup.addSectionHeader(folder);
                    addTo(backup, chooseBackupFolder);
                    addTo(backup, backUpNow);
                    addTo(backup, openBackupFolder);
                    addTo(backup, stopBackups);
                    menu.addSubMenu(locale::tr(locale::Id::backupFolder), backup);
                }
                menu.addSeparator();
                item(exportSong);
                item(exportLoop);
                item(exportDdp);
                item(exportMidi);
                item(exportForeignProject);
                item(savePreview);
                item(fileNaming);
                item(separateAudioStems);   // registered only in a build with stem separation
                item(addStemsFromFolder);
                menu.addSeparator(); item(quit); break;
            case 1:
                item(undo); item(redo); item(undoHistory); break;
            case 2:
                for (std::size_t i = 0; i < viewMenu.size(); ++i) item(viewBase + static_cast<int>(i));
                menu.addSeparator();
                item(presetBrowser);
                item(sampleBrowser);
                item(pluginBrowser);
                item(devices);
                item(keyboard);
                menu.addSeparator();
                item(detachView);
                item(dockView);
                item(dockAllViews);
                menu.addSeparator();
                item(saveWindowLayout);
                item(resetWindowLayout); break;
            case 3:
                item(playStop);
                item(record); menu.addSeparator();
                item(metronome);
                item(songMode);
                item(recordingOptions); break;
            case 4:
                item(audioSettings);
                item(midiSettings);
                item(oscSettings);
                item(recordingOptions);
                item(plugins);
                menu.addSeparator(); item(recoverTakes);
                menu.addSeparator(); item(shortcuts); break;
            case 5:
                item(userManual);
                item(whatsNew);
                menu.addSeparator();
                item(shortcuts);
                item(commandPalette);
                item(about); break;
            case 6:
                item(scriptConsole);
                item(chordAssistant);
                item(askAssistant);
                item(chordPads);
                item(sessionPlayers);
                item(djModule);
                break;
            default: break;
        }
        return menu;
    }
    // State is asked again here, so a menu opened before a recording or export began cannot start anything.
    void menuItemSelected(int id, int) override {
        if (isListRow(id)) { if (commands::appIdle(currentState()) && onCommand) onCommand(id); return; }
        registry.runNumber(id);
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
    // One build of a menu or the palette: the queries are asked once and dropped when the last build ends.
    struct Frame {
        explicit Frame(const ApplicationToolbar& owner) : toolbar(owner) { ++toolbar.frames; }
        ~Frame() {
            if (--toolbar.frames > 0) return;
            toolbar.frameState.reset(); toolbar.frameVersions.reset(); toolbar.frameBackupFolder.reset();
            toolbar.frameRecent.reset(); toolbar.frameTemplates.reset();
        }
        const ApplicationToolbar& toolbar;
    };
    template <typename Value>
    Value asked(std::optional<Value>& kept, const std::function<Value()>& query) const {
        if (frames <= 0) return query ? query() : Value{};
        if (!kept) kept = query ? query() : Value{};
        return *kept;
    }
    Versions currentVersions() const { return asked(frameVersions, queryVersions); }
    juce::String currentBackupFolder() const { return asked(frameBackupFolder, queryBackupFolder); }
    RecentProjects currentRecentProjects() const { return asked(frameRecent, queryRecentProjects); }
    Templates currentTemplates() const { return asked(frameTemplates, queryTemplates); }

    commands::Registry registry;
    mutable int frames{0};
    mutable std::optional<State> frameState;
    mutable std::optional<Versions> frameVersions;
    mutable std::optional<juce::String> frameBackupFolder;
    mutable std::optional<RecentProjects> frameRecent;
    mutable std::optional<Templates> frameTemplates;
    juce::MenuBarComponent menus;
    juce::TextButton audio, midi;
    ui::GlyphButton piano, detach;
};
}
