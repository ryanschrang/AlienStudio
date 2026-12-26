// UISCALE-05: the command registry, and the three things that read it: the keymap (default shortcuts, saved
// bindings), the command palette (its rows) and the application menus (label, shortcut, enabled, ticked).
// No window or audio device is needed.
#include "ApplicationToolbar.h"
#include "CommandPalette.h"
#include "CommandRegistry.h"
#include "Keymap.h"
#include <cstdlib>
#include <iostream>
#include <set>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;
using Menu = ApplicationToolbar;

static commands::Command command(const juce::String& id, int number, const juce::String& label) {
    commands::Command c;
    c.id = id; c.number = number;
    c.label = [label] { return label; };
    return c;
}

static void registryBasics() {
    commands::Registry registry;
    int ran = 0;
    bool allowed = true, ticked = false;

    auto first = command("first", 1, "First");
    first.category = [] { return juce::String("Group"); };
    first.isEnabled = [&] { return allowed; };
    first.isTicked = [&] { return ticked; };
    first.action = [&] { ++ran; };
    require(registry.add(first), "a command registers");
    require(registry.add(command("second", 2, "Second")), "a second command registers");
    require(registry.add(command("third", 0, "Third")) && registry.add(command("fourth", 0, "Fourth")),
            "commands without a number register, and may share having none");

    require(!registry.add(command("first", 9, "Again")), "an id already used is refused");
    require(!registry.add(command("other", 2, "Other")), "a number already used is refused");
    require(!registry.add(command({}, 10, "Nameless")), "an empty id is refused");
    require(registry.size() == 4, "a refused command changes nothing");

    juce::StringArray order;
    for (const auto& c : registry) order.add(c.id);
    require(order == juce::StringArray{"first", "second", "third", "fourth"} && registry.at(1).id == "second",
            "commands are listed in the order they were registered");

    const auto* found = registry.find("first");
    require(found != nullptr && found->text() == "First" && found->name() == "First" && found->group() == "Group",
            "a command is found by id, with its label and category; the shortcut-list name defaults to the label");
    require(registry.findNumber(2) != nullptr && registry.findNumber(2)->id == "second", "a command is found by number");
    require(registry.find("missing") == nullptr && registry.findNumber(77) == nullptr && registry.findNumber(0) == nullptr,
            "an unknown id or number finds nothing");
    for (int i = 0; i < 200; ++i) registry.add(command("extra" + juce::String(i), 100 + i, "Extra"));
    require(found == registry.find("first"), "a found command stays where it is when more are added");

    require(found->enabled() && !found->ticked() && found->visible(), "state is read through the command's tests");
    require(registry.run("first") && ran == 1, "an enabled command runs");
    require(registry.runNumber(1) && ran == 2, "and runs by number too");
    allowed = false; ticked = true;
    require(!found->enabled() && found->ticked(), "the tests are asked each time");
    require(!registry.run("first") && !registry.runNumber(1) && !registry.runFromKey("first") && ran == 2,
            "a disabled command does not run, from a menu or from a key");
    require(!registry.run("missing") && !registry.run("second"), "an unknown command, or one with no action, does not run");
    const auto* second = registry.find("second");
    require(second->enabled() && !second->ticked() && second->visible() && second->group().isEmpty(),
            "a command with no tests is enabled, unticked and shown");

    // A command may let its key through while its menu item is greyed out.
    commands::Registry keys;
    auto guarded = command("guarded", 1, "Guarded");
    guarded.isEnabled = [] { return false; };
    guarded.keyIgnoresEnabled = true;
    guarded.action = [&] { ++ran; };
    keys.add(guarded);
    require(!keys.run("guarded") && ran == 2 && keys.runFromKey("guarded") && ran == 3,
            "only the key path skips the enabled test, and only for a command that asks for it");

    // An action may register more commands while it runs.
    commands::Registry growing;
    auto grower = command("grower", 1, "Grower");
    grower.action = [&] { for (int i = 0; i < 100; ++i) growing.add(command("g" + juce::String(i), 0, "G")); };
    growing.add(grower);
    require(growing.run("grower") && growing.size() == 101, "an action can add commands");
    std::cout << "PASS: registry add, duplicates, order, lookup and run\n";
}

static juce::KeyPress chord(int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }

static void keymapReadsTheRegistry() {
    const auto& catalog = commands::catalog();
    const auto stock = keys::Keymap::stock();

    // Every command with a shortcut is in the keymap, with that shortcut, and nothing else is.
    std::size_t expected = 0;
    for (const auto& c : catalog)
        for (const auto& shortcut : c.shortcuts) {
            require(expected < stock.bindings.size(), "the keymap has a row for every default shortcut");
            const auto& binding = stock.bindings[expected++];
            require(binding.action == c.id && binding.keyCode == shortcut.keyCode && binding.command == shortcut.command
                    && binding.shift == shortcut.shift && binding.alt == shortcut.alt,
                    "each keymap row is a registered command's default shortcut, in registration order");
            require(stock.matches(c.id, juce::KeyPress(shortcut.keyCode,
                        juce::ModifierKeys((shortcut.command ? juce::ModifierKeys::commandModifier : 0)
                                           | (shortcut.shift ? juce::ModifierKeys::shiftModifier : 0)
                                           | (shortcut.alt ? juce::ModifierKeys::altModifier : 0)), 0)),
                    "the default chord matches its command");
        }
    require(expected == stock.bindings.size() && expected == 10, "the keymap holds exactly the registered shortcuts");
    for (const auto& c : catalog)
        require(c.shortcuts.empty() == stock.shortcutFor(c.id).isEmpty(), "a command without a shortcut has no keymap row");

    // The rows and chords a person had before the registry, in the same order.
    juce::StringArray rows;
    for (const auto& binding : stock.bindings) rows.add(binding.action + "=" + keys::shortcutText(binding));
    require(rows == juce::StringArray{"newProject=Ctrl+N", "openProject=Ctrl+O", "save=Ctrl+S", "saveAs=Ctrl+Shift+S", "undo=Ctrl+Z",
                                      "redo=Ctrl+Shift+Z", "redo=Ctrl+Y", "audioSettings=Ctrl+,", "commandPalette=Ctrl+K", "openMenus=F10"},
            "the stock keymap is unchanged");
    require(stock.commandFor(chord('S', juce::ModifierKeys::commandModifier)) == "save"
            && stock.commandFor(chord('s', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier)) == "saveAs"
            && stock.commandFor(chord(juce::KeyPress::F10Key)) == "openMenus"
            && stock.commandFor(chord('Q', juce::ModifierKeys::commandModifier)).isEmpty(),
            "a chord names its command, or none");
    require(keys::actionLabel(keys::Action::saveAs) == "Save as" && keys::actionLabel("undo") == "Undo"
            && keys::actionLabel(keys::Action::openMenus) == "Open menus",
            "the shortcut list names a command by its fixed name, not its menu text");

    // A keymap built from another registry follows that registry.
    commands::Registry small;
    auto play = command("play", 1, "Play");
    play.shortcuts = {{juce::KeyPress::spaceKey, false, false, false}};
    small.add(play);
    small.add(command("quiet", 2, "Quiet"));
    const auto map = keys::Keymap::stock(small);
    require(map.bindings.size() == 1 && map.bindings[0].action == "play" && map.commandFor(chord(juce::KeyPress::spaceKey)) == "play"
            && keys::actionLabel("play", small) == "Play",
            "the keymap takes its rows from whatever registry it is given");
    std::cout << "PASS: keymap rows and default shortcuts come from the registry\n";
}

static void savedBindingsStillLoad() {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("AlienStudioCommandRegistryTests_" + juce::String(juce::Random::getSystemRandom().nextInt(1000000)));
    require(dir.createDirectory().wasOk(), "test folder");
    const auto path = dir.getChildFile("Keymap.json");

    // Exactly what the app wrote before the registry: Save as rebound to Ctrl+E, the second Redo row cleared.
    const juce::String before =
        R"({"format": "AlienStudioKeymap", "version": 1, "bindings": [)"
        R"({"action": "newProject", "key": 78, "command": true, "shift": false, "alt": false},)"
        R"({"action": "openProject", "key": 79, "command": true, "shift": false, "alt": false},)"
        R"({"action": "save", "key": 83, "command": true, "shift": false, "alt": false},)"
        R"({"action": "saveAs", "key": 69, "command": true, "shift": false, "alt": false},)"
        R"({"action": "undo", "key": 90, "command": true, "shift": false, "alt": false},)"
        R"({"action": "redo", "key": 90, "command": true, "shift": true, "alt": false},)"
        R"({"action": "redo", "key": 0, "command": false, "shift": false, "alt": false},)"
        R"({"action": "audioSettings", "key": 44, "command": true, "shift": false, "alt": false},)"
        R"({"action": "commandPalette", "key": 75, "command": true, "shift": false, "alt": false},)"
        R"({"action": "openMenus", "key": 65657, "command": false, "shift": false, "alt": false}]})";
    require(path.replaceWithText(before), "old keymap file written");
    bool ok = false;
    auto loaded = keys::loadKeymap(path, &ok);
    require(ok && loaded.bindings.size() == 10, "a keymap file from before the registry loads, row for row");
    require(loaded.shortcutFor(keys::Action::saveAs) == "Ctrl+E" && loaded.shortcutFor("redo") == "Ctrl+Shift+Z"
            && loaded.shortcutFor("save") == "Ctrl+S" && loaded.shortcutFor("commandPalette") == "Ctrl+K",
            "the person's own chords and the cleared row are kept");
    require(loaded.commandFor(chord('E', juce::ModifierKeys::commandModifier)) == "saveAs"
            && loaded.commandFor(chord('Y', juce::ModifierKeys::commandModifier)).isEmpty(),
            "the rebound chord runs Save as, and the cleared one runs nothing");
    require(loaded.bindings[9].action == "openMenus" && loaded.bindings[9].keyCode == 65657, "an unusual key code is kept as stored");

    // Saving and loading again gives the same rows, under the same ids.
    require(keys::saveKeymap(loaded, path), "keymap saved");
    const auto text = path.loadFileAsString();
    require(text.contains("\"saveAs\"") && text.contains("AlienStudioKeymap"), "the file still names commands by the old ids");
    const auto again = keys::loadKeymap(path, &ok);
    require(ok && again.bindings.size() == loaded.bindings.size(), "a saved keymap round-trips");
    for (std::size_t i = 0; i < again.bindings.size(); ++i)
        require(again.bindings[i].action == loaded.bindings[i].action && again.bindings[i].keyCode == loaded.bindings[i].keyCode
                && again.bindings[i].command == loaded.bindings[i].command && again.bindings[i].shift == loaded.bindings[i].shift,
                "every row round-trips");

    // An id the registry does not know makes the file unusable, as before: the stock map is used.
    require(path.replaceWithText(R"({"format": "AlienStudioKeymap", "version": 1, "bindings": [{"action": "nope", "key": 78, "command": true}]})"),
            "bad keymap file written");
    const auto bad = keys::loadKeymap(path, &ok);
    require(!ok && bad.shortcutFor("save") == "Ctrl+S", "an unknown command id falls back to the stock chords");

    // A command registered after the file was saved gets its default shortcut, unless the file uses that chord.
    commands::Registry grown;
    auto one = command("one", 1, "One");   one.shortcuts = {{'A', true, false, false}};
    auto two = command("two", 2, "Two");   two.shortcuts = {{'B', true, false, false}};
    auto three = command("three", 3, "Three"); three.shortcuts = {{'C', true, false, false}};
    grown.add(one); grown.add(two); grown.add(three);
    require(path.replaceWithText(R"({"format": "AlienStudioKeymap", "version": 1, "bindings": [{"action": "one", "key": 67, "command": true, "shift": false, "alt": false}]})"),
            "short keymap file written");
    const auto merged = keys::loadKeymap(path, &ok, grown);
    require(ok && merged.bindings.size() == 3 && merged.shortcutFor("one") == "Ctrl+C", "the saved row is kept");
    require(merged.shortcutFor("two") == "Ctrl+B", "a command the file does not mention gets its default shortcut");
    require(merged.shortcutFor("three").isEmpty() && merged.commandFor(chord('C', juce::ModifierKeys::commandModifier)) == "one",
            "but not a chord the person already gave to something else");

    dir.deleteRecursively();
    std::cout << "PASS: key bindings saved before the registry still load\n";
}

static const palette::Entry* find(const std::vector<palette::Entry>& entries, int id) {
    for (const auto& e : entries) if (e.id == id) return &e;
    return nullptr;
}

static void paletteListsEveryCommand() {
    // A plain registry: every command with a number that is shown and listed, in order, with its own state.
    commands::Registry registry;
    bool shown = false;
    auto a = command("a", 1, "Alpha"); a.category = [] { return juce::String("One"); };
    auto b = command("b", 2, "Beta");  b.isEnabled = [] { return false; };
    auto hidden = command("hidden", 3, "Hidden"); hidden.isVisible = [&] { return shown; };
    auto keyOnly = command("keyOnly", 4, "Key only"); keyOnly.inPalette = false;
    registry.add(a); registry.add(b); registry.add(hidden); registry.add(keyOnly); registry.add(command("numberless", 0, "Numberless"));
    auto rows = palette::entriesFor(registry, [](const juce::String& id) { return id == "a" ? juce::String("Ctrl+A") : juce::String(); });
    require(rows.size() == 2 && rows[0].id == 1 && rows[0].label == "Alpha" && rows[0].group == "One" && rows[0].shortcut == "Ctrl+A"
            && rows[0].enabled && rows[1].id == 2 && !rows[1].enabled && rows[1].shortcut.isEmpty(),
            "palette rows carry the command's label, category, shortcut and enabled state");
    shown = true;
    require(palette::entriesFor(registry).size() == 3, "a command appears once it is shown");

    CommandPalette paletteView;
    paletteView.setSize(800, 600);
    paletteView.setCommands(registry, {}, {{900, "Extra row", "More", {}, true}});
    require(paletteView.results().size() == 4 && paletteView.rowText(0) == "Alpha" && paletteView.rowText(2) == "Hidden"
            && paletteView.rowText(3) == "Extra row",
            "the palette lists the registry's commands, then the extra rows");

    // The application's own commands, with everything shown.
    Menu toolbar;
    Menu::State state;
    state.pluginsOff = true; state.djModuleFound = true; state.hasSong = true; state.hasLoop = true;
    Menu::RecentProjects recent; recent.labels = {"Song (FolderA)"};
    Menu::Templates templates; templates.hasDefault = true; templates.labels = {"Ambient"};
    Menu::Versions versions; versions.keep = true; versions.labels = {"2026-12-06 14:03:22"};
    toolbar.queryState = [&] { return state; };
    toolbar.queryRecentProjects = [&] { return recent; };
    toolbar.queryTemplates = [&] { return templates; };
    toolbar.queryVersions = [&] { return versions; };
    toolbar.queryBackupFolder = [] { return juce::String("E:\\Backups"); };

    auto entries = toolbar.paletteEntries();
    int listed = 0;
    for (const auto& c : toolbar.commandRegistry()) {
        if (!c.inPalette) { require(find(entries, c.number) == nullptr, "a keyboard-only command is not in the palette"); continue; }
        const auto* row = find(entries, c.number);
        require(row != nullptr, "every registered command is in the palette");
        require(row->label == c.text() && row->group == c.group() && row->enabled == c.enabled()
                && row->shortcut == toolbar.keymap.shortcutFor(c.id),
                "a palette row shows the command's own label, category, enabled state and shortcut");
        require(&entries[static_cast<std::size_t>(listed)] == row, "palette rows follow registration order");
        ++listed;
    }
    require(listed == toolbar.commandRegistry().size() - 1 && find(entries, Menu::openMenuBar) == nullptr,
            "only Open menus (F10) is left out");
    require(static_cast<int>(entries.size()) == listed + 3 && find(entries, Menu::templateBase) && find(entries, Menu::recentBase)
            && find(entries, Menu::versionBase) && find(entries, Menu::versionBase)->group == "File > Open previous version",
            "the list rows (a template, a recent project, a kept version) follow the commands");
    std::set<int> ids;
    for (const auto& e : entries) require(ids.insert(e.id).second, "palette ids are unique");

    // Hidden commands leave the palette when their condition goes away.
    state.pluginsOff = false; state.djModuleFound = false;
    toolbar.queryBackupFolder = {};
    entries = toolbar.paletteEntries();
    require(!find(entries, Menu::loadOffPlugins) && !find(entries, Menu::djModule) && !find(entries, Menu::backUpNow)
            && find(entries, Menu::chooseBackupFolder),
            "a command that is not shown now is not in the palette");

    // A rebound key shows in the palette.
    auto map = toolbar.keymap;
    for (int i = 0; i < static_cast<int>(map.bindings.size()); ++i)
        if (map.bindings[static_cast<std::size_t>(i)].action == "save")
            require(map.tryRebind(i, chord('E', juce::ModifierKeys::commandModifier)).ok, "save rebinds");
    toolbar.setKeymap(map);
    require(find(toolbar.paletteEntries(), Menu::save)->shortcut == "Ctrl+E", "the palette shows the person's own shortcut");
    std::cout << "PASS: the palette lists every registered command\n";
}

static void menusReadTheRegistry() {
    Menu toolbar;
    Menu::State state;
    std::vector<int> performed;
    state.hasSong = true; state.undoLabel = "Move clip"; state.metronome = true; state.view = views::song;
    toolbar.queryState = [&] { return state; };
    toolbar.onCommand = [&](int id) { performed.push_back(id); };

    // Every menu item that is a command shows what the registry says, and every shown command is in a menu.
    std::set<int> inMenus;
    std::function<void(const juce::PopupMenu&)> check = [&](const juce::PopupMenu& menu) {
        for (juce::PopupMenu::MenuItemIterator it(menu, false); it.next();) {
            const auto& item = it.getItem();
            if (item.isSeparator || item.isSectionHeader) continue;
            if (auto* sub = item.subMenu.get()) { check(*sub); continue; }
            if (Menu::isListRow(item.itemID)) continue;
            const auto* c = toolbar.commandRegistry().findNumber(item.itemID);
            require(c != nullptr, "every menu item is a registered command");
            require(item.text == c->text() && item.isEnabled == c->enabled() && item.isTicked == c->ticked()
                    && item.shortcutKeyDescription == toolbar.keymap.shortcutFor(c->id),
                    "a menu item's label, shortcut, enabled and ticked state come from the registry");
            inMenus.insert(item.itemID);
        }
    };
    for (int index = 0; index < toolbar.getMenuBarNames().size(); ++index) check(toolbar.getMenuForIndex(index, {}));
    for (const auto& c : toolbar.commandRegistry())
        if (c.visible() && c.inPalette) require(inMenus.count(c.number) == 1, "every shown command is in a menu");

    // The File menu's top level, in the order it has always had.
    std::vector<int> fileOrder;
    {
        auto menu = toolbar.getMenuForIndex(0, {});
        for (juce::PopupMenu::MenuItemIterator it(menu, false); it.next();)
            if (it.getItem().itemID != 0) fileOrder.push_back(it.getItem().itemID);
    }
    require((fileOrder == std::vector<int>{Menu::newProject, Menu::openProject, Menu::openPluginsOff, Menu::importTracks,
                Menu::importForeignProject, Menu::save, Menu::saveAs, Menu::savePortable, Menu::publishSnapshot, Menu::openSharedSnapshot,
                Menu::keepVersionHistory, Menu::exportSong, Menu::exportLoop, Menu::exportMidi, Menu::exportForeignProject,
                Menu::savePreview, Menu::fileNaming,
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
                Menu::separateAudioStems,
#endif
                Menu::addStemsFromFolder, Menu::quit}),
            "the File menu keeps its order");

    // One place decides enabled: the menu item, a menu choice, the palette row and a key all agree.
    const auto& registry = toolbar.commandRegistry();
    require(registry.find("exportLoop") != nullptr && !registry.find("exportLoop")->enabled(), "no loop: Export loop is off");
    toolbar.menuItemSelected(Menu::exportLoop, 0);
    require(performed.empty() && !registry.run("exportLoop") && !find(toolbar.paletteEntries(), Menu::exportLoop)->enabled,
            "a disabled command runs from nowhere");
    state.hasLoop = true;
    toolbar.menuItemSelected(Menu::exportLoop, 0);
    require(performed == std::vector<int>{Menu::exportLoop} && registry.run("exportLoop") && performed.size() == 2,
            "an enabled command reaches the window with its number, from a menu or by id");

    // Shortcuts that worked while their menu item was greyed out before the registry still do; the rest do not.
    performed.clear();
    state.recording = true;
    require(!registry.find("save")->enabled() && !registry.run("save") && registry.runFromKey("save")
            && performed == std::vector<int>{Menu::save},
            "Ctrl+S still reaches Save while recording, as it always has");
    require(!registry.runFromKey("audioSettings") && performed.size() == 1, "Ctrl+, stays off while recording, as before");
    state.recording = false;

    // A rebound key changes the menu's shortcut text; the default is no longer shown.
    auto map = toolbar.keymap;
    for (int i = 0; i < static_cast<int>(map.bindings.size()); ++i)
        if (map.bindings[static_cast<std::size_t>(i)].action == "newProject")
            require(map.tryRebind(i, chord('E', juce::ModifierKeys::commandModifier)).ok, "new project rebinds");
    toolbar.setKeymap(map);
    {
        auto menu = toolbar.getMenuForIndex(0, {});
        juce::PopupMenu::MenuItemIterator it(menu, false);
        require(it.next() && it.getItem().itemID == Menu::newProject && it.getItem().shortcutKeyDescription == "Ctrl+E",
                "the menu shows the person's own shortcut");
    }

    // Spanish: the registry's labels follow the language, for the menu, the palette and the shortcut list.
    locale::setLanguage(locale::Language::spanish);
    require(registry.find("save")->text() == "Guardar" && keys::actionLabel("undo") == "Deshacer"
            && find(toolbar.paletteEntries(), Menu::save)->label == "Guardar",
            "labels are Spanish when the language is");
    locale::setLanguage(locale::Language::english);
    require(registry.find("save")->text() == "Save", "and English again");
    std::cout << "PASS: the application menus are built from the registry\n";
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    registryBasics();
    keymapReadsTheRegistry();
    savedBindingsStillLoad();
    paletteListsEveryCommand();
    menusReadTheRegistry();
    std::cout << "CommandRegistryTests: all passed\n";
    return 0;
}
