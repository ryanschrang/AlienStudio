#pragma once
#include "CommandRegistry.h"
#include "SongCommands.h"
#include "UiLocale.h"
#include "ViewRegistry.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

// UISCALE-05: the main window's commands, each written once: id, number, label, menu, default shortcut,
// when it is enabled, ticked and shown. The keymap, the command palette and the application menus read this
// list. To add a command: add it in registerAppCommands, place it in ApplicationToolbar::buildMenu, and give
// its number a case where the window handles ApplicationToolbar::onCommand. Message thread only.
namespace alien::commands {

// The number a command's menu item and palette row carry. Values are kept as they always were.
struct AppIds {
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
        exportForeignProject = 1072,             // File > Export project for another DAW..., REQ-30
        chordAssistant = 1073,                   // Tools > Chord assistant..., INTEL-01
        sessionPlayers = 1074,                   // Tools > Session players..., PLAYER-01
        chordPads = 1075,                        // Tools > Chord pads..., REQ-40
        askAssistant = 1076,                     // Tools > Ask the assistant..., AI-01
        djModule = 1090,                         // Tools > DJ module... (DJ-01), shown only when a DJ module file exists
        userManual = 1080, whatsNew,             // Help > User manual / What's New (PDFs beside the app)
        presetBrowser = 1100, sampleBrowser, pluginBrowser,
        exportMidi = 1050,
        exportDdp = 1051,                        // File > Export CD image (DDP)..., C5
        savePreview = 1110,                      // File > Save preview for the Open dialog, REQ-25
        undoHistory,                             // Edit > Undo history..., REQ-26
        fileNaming,                              // File > File naming..., REQ-24
        chooseBackupFolder = 1120, backUpNow, openBackupFolder, stopBackups,   // File > Backup folder, CLOUD-01
        openMenuBar = 1130,                        // F10: opens the menu bar; in no menu
        genreEdm = 1140, genrePop, genreRock, genrePunk,   // File > New from template, REQ-37
        openPluginsOff = 1060, loadOffPlugins,
        viewBase = 2000,                         // View > one item per view, in viewMenu order
        versionBase = 2100, versionCount = 20,   // File > Open previous version, newest first (CLOUD-01)
        recentBase = 2200, recentCount = 10,     // File > Open recent, most recent first
        templateBase = 2300, templateCount = 32  // File > New from template
    };
};

// Ids of the commands other code names. They are the ids Keymap.json has always stored, so they never change.
namespace id {
inline constexpr const char* newProject = "newProject";
inline constexpr const char* openProject = "openProject";
inline constexpr const char* save = "save";
inline constexpr const char* saveAs = "saveAs";
inline constexpr const char* undo = "undo";
inline constexpr const char* redo = "redo";
inline constexpr const char* audioSettings = "audioSettings";
inline constexpr const char* commandPalette = "commandPalette";
inline constexpr const char* openMenus = "openMenus";
} // namespace id

struct AppState {
    bool busy{}, recording{}, playing{}, deviceView{}, keyboardVisible{};
    bool metronome{}, songMode{}, hasSong{}, hasLoop{};
    bool viewDetached{}, hasDetachedViews{};
    views::Id view{views::pianoRoll};            // the view showing; empty for none
    juce::String undoLabel, redoLabel;
    bool pluginsOff{};
    bool djModuleFound{};
};
struct AppVersions { bool keep{}; juce::StringArray labels; };
struct AppRecentProjects { juce::StringArray labels; };
struct AppTemplates { bool hasDefault{}; juce::StringArray labels; };

// The View menu's view items, in the order shown. A command number is viewBase plus the place here.
struct ViewItem { views::Id view; locale::Id name; };
inline constexpr std::array<ViewItem, 8> viewMenu{{
    {views::pianoRoll, locale::Id::viewPianoRoll}, {views::session, locale::Id::viewSession},
    {views::mixer, locale::Id::viewMixer}, {views::drums, locale::Id::viewDrums}, {views::song, locale::Id::viewSong},
    {views::audioLab, locale::Id::viewAudioLab}, {views::plugins, locale::Id::viewPlugins}, {views::rack, locale::Id::viewChannelRack}
}};

// What the commands read and call. Anything left empty reads as "nothing" and does nothing.
struct AppContext {
    std::function<AppState()> state;
    std::function<AppVersions()> versions;             // reads the disk: only asked for the File menu
    std::function<juce::String()> backupFolder;        // empty when backups are off
    std::function<AppRecentProjects()> recentProjects;
    std::function<AppTemplates()> templates;
    std::function<void(int number)> perform;           // carries out the command with this number
};

inline bool appAlways(const AppState&) { return true; }
inline bool appIdle(const AppState& s) { return !s.busy && !s.recording; }

inline void registerAppCommands(Registry& registry, AppContext context) {
    using L = locale::Id;
    using N = AppIds;
    using Text = std::function<juce::String()>;
    using Test = std::function<bool(const AppState&)>;
    const auto ctx = std::make_shared<const AppContext>(std::move(context));
    const auto state = [ctx] { return ctx->state ? ctx->state() : AppState{}; };
    const auto tr = [](L text) -> Text { return [text] { return locale::tr(text); }; };
    const auto plain = [](const char* text) -> Text { return [text] { return juce::String(text); }; };
    const auto under = [](L menu, L sub) -> Text { return [menu, sub] { return locale::tr(menu) + " > " + locale::tr(sub); }; };
    const auto ctrl = [](int key, bool shift = false) { return Chord{key, true, shift, false}; };
    const auto backupOn = [ctx] { return ctx->backupFolder && ctx->backupFolder().isNotEmpty(); };

    const auto make = [&](const juce::String& commandId, int number, Text label, Text category, Test enabled = appIdle) {
        Command c;
        c.id = commandId; c.number = number; c.label = std::move(label); c.category = std::move(category);
        c.isEnabled = [state, enabled] { return enabled(state()); };
        c.action = [ctx, number] { if (ctx->perform) ctx->perform(number); };
        return c;
    };
    const auto add = [&](const juce::String& commandId, int number, Text label, Text category, Test enabled = appIdle) {
        registry.add(make(commandId, number, std::move(label), std::move(category), std::move(enabled)));
    };
    // A command the keymap lists: its fixed name there and its default chords.
    const auto keyed = [&](Command c, L title, std::vector<Chord> chords, bool keyIgnoresEnabled) {
        c.title = tr(title); c.shortcuts = std::move(chords); c.keyIgnoresEnabled = keyIgnoresEnabled;
        registry.add(std::move(c));
    };
    const auto ticking = [&](Command c, Test test) {
        c.isTicked = [state, test] { return test(state()); };
        registry.add(std::move(c));
    };
    const auto shownWhen = [&](Command c, std::function<bool()> test) {
        c.isVisible = std::move(test);
        registry.add(std::move(c));
    };

    // File
    const auto file = tr(L::menuFile);
    const auto fromTemplate = under(L::menuFile, L::newFromTemplate);
    const auto backup = under(L::menuFile, L::backupFolder);
    keyed(make(id::newProject, N::newProject, tr(L::newProject), file), L::actionNewProject, {ctrl('N')}, true);
    add("newEmptyProject", N::newEmptyProject, tr(L::emptySession), fromTemplate);
    add("genreEdm", N::genreEdm, tr(L::genreEdm), fromTemplate);
    add("genrePop", N::genrePop, tr(L::genrePop), fromTemplate);
    add("genreRock", N::genreRock, tr(L::genreRock), fromTemplate);
    add("genrePunk", N::genrePunk, tr(L::genrePunk), fromTemplate);
    add("saveTemplate", N::saveTemplate, tr(L::saveAsTemplate), fromTemplate);
    add("saveDefaultTemplate", N::saveDefaultTemplate, tr(L::saveAsDefaultTemplate), fromTemplate);
    {
        auto c = make("clearDefaultTemplate", N::clearDefaultTemplate, tr(L::clearDefaultTemplate), fromTemplate);
        c.isEnabled = [ctx, state] { return appIdle(state()) && ctx->templates && ctx->templates().hasDefault; };
        registry.add(std::move(c));
    }
    keyed(make(id::openProject, N::openProject, tr(L::openProject), file), L::actionOpenProject, {ctrl('O')}, true);
    add("openPluginsOff", N::openPluginsOff, tr(L::openPluginsOff), file);
    add("importTracks", N::importTracks, tr(L::importTracks), file);
    add("importForeignProject", N::importForeignProject, tr(L::importForeignProject), file);
    shownWhen(make("loadOffPlugins", N::loadOffPlugins, tr(L::loadOffPlugins), file,
                   [](const AppState& s) { return appIdle(s) && s.pluginsOff; }),
              [state] { return state().pluginsOff; });
    shownWhen(make("clearRecentProjects", N::clearRecentProjects, tr(L::clearRecentProjects), under(L::menuFile, L::openRecent)),
              [ctx] { return ctx->recentProjects && ctx->recentProjects().labels.size() > 0; });
    keyed(make(id::save, N::save, tr(L::save), file), L::actionSave, {ctrl('S')}, true);
    keyed(make(id::saveAs, N::saveAs, tr(L::saveAs), file), L::actionSaveAs, {ctrl('S', true)}, true);
    add("savePortable", N::savePortable, tr(L::savePortable), file);
    add("publishSnapshot", N::publishSnapshot, tr(L::publishSharedSnapshot), file);
    add("openSharedSnapshot", N::openSharedSnapshot, tr(L::openSharedSnapshot), file);
    {
        auto c = make("keepVersionHistory", N::keepVersionHistory, tr(L::keepVersionHistory), file, appAlways);
        c.isTicked = [ctx] { return ctx->versions && ctx->versions().keep; };
        registry.add(std::move(c));
    }
    add("chooseBackupFolder", N::chooseBackupFolder, tr(L::chooseBackupFolder), backup, appAlways);
    shownWhen(make("backUpNow", N::backUpNow, tr(L::backUpNow), backup), backupOn);
    shownWhen(make("openBackupFolder", N::openBackupFolder, tr(L::openBackupFolder), backup, appAlways), backupOn);
    shownWhen(make("stopBackups", N::stopBackups, tr(L::stopBackups), backup, appAlways), backupOn);
    const Test withSong = [](const AppState& s) { return appIdle(s) && s.hasSong; };
    add("exportSong", N::exportSong, tr(L::exportSong), file, withSong);
    add("exportLoop", N::exportLoop, tr(L::exportLoop), file, [](const AppState& s) { return appIdle(s) && s.hasSong && s.hasLoop; });
    add("exportDdp", N::exportDdp, tr(L::exportDdp), file, withSong);
    add("exportMidi", N::exportMidi, tr(L::exportMidi), file, withSong);
    add("exportForeignProject", N::exportForeignProject, tr(L::exportForeignProject), file);
    add("savePreview", N::savePreview, plain("Save preview for the Open dialog"), file, withSong);
    add("fileNaming", N::fileNaming, plain("File naming..."), file);
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
    add("separateAudioStems", N::separateAudioStems, tr(L::separateAudioStems), file);
#endif
    add("addStemsFromFolder", N::addStemsFromFolder, tr(L::addStemsFromFolder), file);
    add("quit", N::quit, tr(L::exitApp), file, appAlways);

    // Edit
    const auto edit = tr(L::menuEdit);
    keyed(make(id::undo, N::undo,
               [state] { const auto s = state(); return s.undoLabel.isEmpty() ? locale::tr(L::undo) : locale::tr(L::undoNamed) + s.undoLabel; },
               edit, [](const AppState& s) { return appIdle(s) && s.undoLabel.isNotEmpty(); }),
          L::actionUndo, {ctrl('Z')}, true);
    keyed(make(id::redo, N::redo,
               [state] { const auto s = state(); return s.redoLabel.isEmpty() ? locale::tr(L::redo) : locale::tr(L::redoNamed) + s.redoLabel; },
               edit, [](const AppState& s) { return appIdle(s) && s.redoLabel.isNotEmpty(); }),
          L::actionRedo, {ctrl('Z', true), ctrl('Y')}, true);
    add("undoHistory", N::undoHistory, plain("Undo history..."), edit);

    // View
    const auto view = tr(L::menuView);
    for (std::size_t i = 0; i < viewMenu.size(); ++i) {
        const auto shown = viewMenu[i].view;
        ticking(make("view." + juce::String(shown.data(), shown.size()), N::viewBase + static_cast<int>(i), tr(viewMenu[i].name), view, appAlways),
                [shown](const AppState& s) { return !s.deviceView && s.view == shown; });
    }
    add("presetBrowser", N::presetBrowser, tr(L::factoryPresetBrowser), view, appAlways);
    add("sampleBrowser", N::sampleBrowser, tr(L::localSampleBrowser), view, appAlways);
    add("pluginBrowser", N::pluginBrowser, tr(L::pluginBrowser), view, appAlways);
    ticking(make("devices", N::devices, tr(L::devicesMidiInput), view, appAlways), [](const AppState& s) { return s.deviceView; });
    ticking(make("keyboard", N::keyboard, tr(L::showOnScreenKeyboard), view, appAlways), [](const AppState& s) { return s.keyboardVisible; });
    add("detachView", N::detachView,
        [state] { return locale::tr(state().viewDetached ? L::showDetachedView : L::detachCurrentView); },
        view, [](const AppState& s) { return !s.deviceView && !s.view.empty(); });
    add("dockView", N::dockView, tr(L::dockCurrentView), view, [](const AppState& s) { return !s.deviceView && s.viewDetached; });
    add("dockAllViews", N::dockAllViews, tr(L::dockAllViews), view, [](const AppState& s) { return s.hasDetachedViews; });
    add("saveWindowLayout", N::saveWindowLayout, tr(L::saveWindowLayout), view);
    add("resetWindowLayout", N::resetWindowLayout, tr(L::resetWindowLayout), view);

    // Transport
    const auto transport = tr(L::menuTransport);
    add("playStop", N::playStop, [state] { return locale::tr(state().playing ? L::stopPlayback : L::startPlayback); }, transport, appAlways);
    add("record", N::record, [state] { return locale::tr(state().recording ? L::stopRecording : L::record); },
        transport, [](const AppState& s) { return !s.busy || s.recording; });
    ticking(make("metronome", N::metronome, tr(L::metronome), transport, appAlways), [](const AppState& s) { return s.metronome; });
    ticking(make("songMode", N::songMode, tr(L::songMode), transport), [](const AppState& s) { return s.songMode; });
    add("recordingOptions", N::recordingOptions, tr(L::recordingOptions), transport);   // also in Options

    // Options
    const auto options = tr(L::menuOptions);
    keyed(make(id::audioSettings, N::audioSettings, tr(L::audioSettings), options), L::actionAudioSettings, {ctrl(',')}, false);
    add("midiSettings", N::midiSettings, tr(L::midiInputControllerSettings), options, appAlways);
    add("oscSettings", N::oscSettings, tr(L::oscRemoteSettings), options);
    add("plugins", N::plugins, tr(L::pluginInstrumentsFx), options, appAlways);
    add("recoverTakes", N::recoverTakes, tr(L::recoverRecordedTakes), options);
    add("shortcuts", N::shortcuts, tr(L::themeShortcutsScaling), options, appAlways);   // also in Help

    // Help
    const auto help = tr(L::menuHelp);
    add("userManual", N::userManual, tr(L::userManual), help, appAlways);
    add("whatsNew", N::whatsNew, tr(L::whatsNew), help, appAlways);
    keyed(make(id::commandPalette, N::commandPalette, tr(L::commandPalette), help, appAlways), L::actionCommandPalette, {ctrl('K')}, false);
    add("about", N::about, tr(L::aboutAlienStudio), help, appAlways);

    // Tools
    const auto tools = tr(L::menuTools);
    add("scriptConsole", N::scriptConsole, tr(L::scriptConsole), tools);
    add("chordAssistant", N::chordAssistant, plain("Chord assistant..."), tools);
    add("askAssistant", N::askAssistant, tr(L::askAssistant), tools);
    add("chordPads", N::chordPads, tr(L::menuChordPads), tools);
    add("sessionPlayers", N::sessionPlayers, plain("Session players..."), tools);
    shownWhen(make("djModule", N::djModule, tr(L::djModule), tools, appAlways), [state] { return state().djModuleFound; });

    // Keyboard only
    {
        auto c = make(id::openMenus, N::openMenuBar, tr(L::actionOpenMenus), {}, appAlways);
        c.inPalette = false;
        keyed(std::move(c), L::actionOpenMenus, {Chord{juce::KeyPress::F10Key, false, false, false}}, false);
    }
}

// The commands with nothing behind them: ids, names and default shortcuts only. The keymap reads this.
// The application's commands come first, then the Song timeline's (UISCALE-10).
inline const Registry& catalog() {
    static const Registry registry = [] {
        Registry r;
        registerAppCommands(r, {});
        registerSongCommands(r, {}, songNumberBase);
        return r;
    }();
    return registry;
}

// Whether a command's enabled test passes for a given state, with no window behind it.
inline bool appEnabled(int number, const AppState& state) {
    static AppState probe;
    static const Registry registry = [] {
        Registry r;
        AppContext context;
        context.state = [] { return probe; };
        context.templates = [] { AppTemplates t; t.hasDefault = true; return t; };
        registerAppCommands(r, std::move(context));
        return r;
    }();
    probe = state;
    const auto* command = registry.findNumber(number);
    return command != nullptr && command->enabled();
}

} // namespace alien::commands
