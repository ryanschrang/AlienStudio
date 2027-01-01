// UISCALE-05: the command registry, and the three things that read it: the keymap (default shortcuts, saved
// bindings), the command palette (its rows) and the application menus (label, shortcut, enabled, ticked).
// No window or audio device is needed.
#include "ApplicationToolbar.h"
#include "CommandPalette.h"
#include "CommandMenu.h"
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
    require(expected == stock.bindings.size() && expected == 23, "the keymap holds exactly the registered shortcuts");
    for (const auto& c : catalog)
        require(c.shortcuts.empty() == stock.shortcutFor(c.id).isEmpty(), "a command without a shortcut has no keymap row");

    // The rows and chords a person had before the registry, in the same order; then the Song timeline's own keys
    // (UISCALE-10), which were written into its key handler before and are the same chords.
    juce::StringArray rows;
    for (const auto& binding : stock.bindings) rows.add(binding.action + "=" + keys::shortcutText(binding));
    require(rows == juce::StringArray{"newProject=Ctrl+N", "openProject=Ctrl+O", "save=Ctrl+S", "saveAs=Ctrl+Shift+S", "undo=Ctrl+Z",
                                      "redo=Ctrl+Shift+Z", "redo=Ctrl+Y", "audioSettings=Ctrl+,", "commandPalette=Ctrl+K", "openMenus=F10",
                                      "song.paste=Ctrl+V", "song.selectAll=Ctrl+A", "song.addMarker=K", "song.toggleLoop=L",
                                      "song.loopSelection=Shift+L", "song.split=S", "song.split=Ctrl+E", "song.mute=M",
                                      "song.duplicate=Ctrl+D", "song.copy=Ctrl+C", "song.cut=Ctrl+X", "song.group=Ctrl+G",
                                      "song.ungroup=Ctrl+Shift+G"},
            "the stock keymap keeps the application's rows and adds the Song timeline's keys");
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
    require(ok && loaded.bindings.size() == 23, "a keymap file from before the registry loads, row for row, and gains the Song rows");
    require(loaded.shortcutFor("song.split") == "S / Ctrl+E" && loaded.shortcutFor("song.mute") == "M",
            "the Song rows get their defaults, also Ctrl+E, which Save as has in the application's scope (UISCALE-14)");
    require(loaded.shortcutFor(keys::Action::saveAs) == "Ctrl+E" && loaded.shortcutFor("redo") == "Ctrl+Shift+Z"
            && loaded.shortcutFor("save") == "Ctrl+S" && loaded.shortcutFor("commandPalette") == "Ctrl+K",
            "the person's own chords and the cleared row are kept");
    require(loaded.commandFor(chord('E', juce::ModifierKeys::commandModifier)) == "saveAs"
            && loaded.commandFor(chord('E', juce::ModifierKeys::commandModifier), commands::Scope::song) == "song.split"
            && loaded.commandFor(chord('Y', juce::ModifierKeys::commandModifier)).isEmpty(),
            "the rebound chord runs Save as from the window and Split on the timeline, and the cleared one runs nothing");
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

// UISCALE-14: a chord may belong to an application command and a Song command at once, and inside one scope
// it moves to the command it is given to. (UISCALE-13 emptied the Song row and refused everything else.)
static void chordScopesAndTakeover() {
    using commands::Scope;
    locale::setLanguage(locale::Language::english);
    const auto ctrlC = chord('C', juce::ModifierKeys::commandModifier);
    const auto ctrlX = chord('X', juce::ModifierKeys::commandModifier);
    const auto rowOf = [](const keys::Keymap& map, const char* action) {
        for (int i = 0; i < static_cast<int>(map.bindings.size()); ++i)
            if (map.bindings[static_cast<std::size_t>(i)].action == action) return i;
        return -1;
    };
    const auto sameRows = [](const keys::Keymap& a, const keys::Keymap& b) {
        if (a.bindings.size() != b.bindings.size()) return false;
        for (std::size_t i = 0; i < a.bindings.size(); ++i)
            if (a.bindings[i].action != b.bindings[i].action || a.bindings[i].keyCode != b.bindings[i].keyCode
                || a.bindings[i].command != b.bindings[i].command || a.bindings[i].shift != b.bindings[i].shift
                || a.bindings[i].alt != b.bindings[i].alt) return false;
        return true;
    };
    require(keys::isSongCommand("song.copy") && !keys::isSongCommand("openProject") && !keys::isSongCommand("nope")
            && keys::scopeOf("song.copy") == Scope::song && keys::scopeOf("openProject") == Scope::application
            && keys::scopeOf("nope") == Scope::application,
            "a row has its command's scope, and an unknown command counts as the application's");
    for (const auto& command : commands::catalog())
        require((command.scope == Scope::song) == command.id.startsWith("song."), "the song.* commands, and only those, have the Song scope");

    // One chord, two scopes: both rows keep it.
    auto map = keys::Keymap::stock();
    require(map.commandFor(ctrlC, Scope::song) == "song.copy" && map.commandFor(ctrlC).isEmpty(),
            "by default Ctrl+C is the timeline's Copy and no application command's");
    const auto took = map.tryRebind(rowOf(map, "openProject"), ctrlC);
    require(took.ok && took.displaced.isEmpty() && took.shared == "song.copy" && took.message.isEmpty(),
            "Open project takes Ctrl+C, nothing loses it, and the Song command that shares it is named");
    require(map.shortcutFor("openProject") == "Ctrl+C" && map.shortcutFor("song.copy") == "Ctrl+C"
            && map.commandFor(ctrlC) == "openProject" && map.commandFor(ctrlC, Scope::song) == "song.copy"
            && map.bindings.size() == keys::Keymap::stock().bindings.size(),
            "the chord is Open project's for the window and still Copy's for the timeline");
    require(map.sharedWith(rowOf(map, "openProject")) == "song.copy" && map.sharedWith(rowOf(map, "song.copy")) == "openProject"
            && map.sharedWith(rowOf(map, "save")).isEmpty() && map.sharedWith(-1).isEmpty(),
            "each of the two rows knows the other, and a row with a chord of its own knows none");
    require(map.shortcutFor("song.cut") == "Ctrl+X" && map.shortcutFor("song.paste") == "Ctrl+V" && map.shortcutFor("save") == "Ctrl+S",
            "no other row changes");

    // What the two key handlers do with it: the timeline asks for its scope first while it has the keyboard,
    // and a key it did not take reaches the window, which asks for the application scope.
    {
        commands::Registry two;
        int ranApp = 0, ranSong = 0;
        auto app = command("app.thing", 1, "Thing");   app.shortcuts = {{'C', true, false, false}}; app.action = [&] { ++ranApp; };
        auto song = command("song.thing", 2, "Song thing"); song.shortcuts = {{'C', true, false, false}}; song.action = [&] { ++ranSong; };
        song.scope = Scope::song;
        two.add(app); two.add(song);
        const auto keymap = keys::Keymap::stock(two);
        const auto press = [&](bool timelineHasTheKeyboard) {
            if (timelineHasTheKeyboard)
                if (const auto id = keymap.commandFor(ctrlC, Scope::song, two); id.isNotEmpty()) { two.runFromKey(id); return; }
            two.runFromKey(keymap.commandFor(ctrlC, Scope::application, two));
        };
        require(keymap.bindings.size() == 2 && keymap.shortcutFor("app.thing") == "Ctrl+C" && keymap.shortcutFor("song.thing") == "Ctrl+C",
                "two commands of different scopes may have the same default chord");
        press(true);
        require(ranSong == 1 && ranApp == 0, "with the keyboard on the timeline the Song command runs");
        press(false);
        require(ranSong == 1 && ranApp == 1, "and anywhere else the application command runs");
    }

    // Inside one scope the chord moves, and the command that lost it is named.
    auto same = map;
    const auto appTake = same.tryRebind(rowOf(same, "save"), ctrlC);
    require(appTake.ok && appTake.displaced == "openProject" && appTake.shared == "song.copy",
            "Save takes Ctrl+C from Open project, which is named; the Song command still shares it");
    require(same.shortcutFor("save") == "Ctrl+C" && same.shortcutFor("openProject").isEmpty() && rowOf(same, "openProject") >= 0
            && same.shortcutFor("song.copy") == "Ctrl+C" && same.commandFor(ctrlC) == "save"
            && same.commandFor(chord('S', juce::ModifierKeys::commandModifier)).isEmpty() && same.bindings.size() == map.bindings.size(),
            "Open project keeps its row, empty; Save's old chord is free; no row is added or removed");
    const auto songTake = same.tryRebind(rowOf(same, "song.copy"), ctrlX);
    require(songTake.ok && songTake.displaced == "song.cut" && songTake.shared.isEmpty(),
            "the timeline's Copy takes Ctrl+X from Cut, which is named");
    require(same.shortcutFor("song.copy") == "Ctrl+X" && same.shortcutFor("song.cut").isEmpty()
            && same.commandFor(ctrlX, Scope::song) == "song.copy" && same.commandFor(ctrlX).isEmpty() && same.commandFor(ctrlC) == "save"
            && same.commandFor(ctrlC, Scope::song).isEmpty(),
            "Cut keeps its row, empty, and the application's rows are untouched");
    const auto songShares = same.tryRebind(rowOf(same, "song.cut"), chord('N', juce::ModifierKeys::commandModifier));
    require(songShares.ok && songShares.displaced.isEmpty() && songShares.shared == "newProject"
            && same.shortcutFor("song.cut") == "Ctrl+N" && same.shortcutFor("newProject") == "Ctrl+N",
            "a Song command given a chord an application command holds shares it too");

    // A command with two rows given the same chord twice keeps it once and has lost nothing.
    auto own = keys::Keymap::stock();
    const int splitCtrlE = rowOf(own, "song.split") + 1;
    require(own.bindings[static_cast<std::size_t>(splitCtrlE)].action == "song.split", "Split has a second row");
    const auto twice = own.tryRebind(splitCtrlE, chord('S'));
    require(twice.ok && twice.displaced.isEmpty() && twice.shared.isEmpty() && own.shortcutFor("song.split") == "S"
            && own.bindings.size() == keys::Keymap::stock().bindings.size(),
            "the command's other row is emptied and nothing is reported as lost");

    // What is still refused: the keys dialogs keep, and no row. Nothing changes, and the reason is translated.
    const auto escape = own.tryRebind(rowOf(own, "save"), chord(juce::KeyPress::escapeKey));
    const auto enter = own.tryRebind(rowOf(own, "song.mute"), chord(juce::KeyPress::returnKey));
    const auto noRow = own.tryRebind(-1, ctrlC);
    require(!escape.ok && escape.message == "Escape and Return stay with dialogs." && !enter.ok && enter.message == escape.message
            && !noRow.ok && noRow.message == "Select a shortcut first."
            && own.shortcutFor("save") == "Ctrl+S" && own.shortcutFor("song.mute") == "M",
            "Escape, Return and a missing row are refused with a reason, and the rows stay as they were");
    locale::setLanguage(locale::Language::spanish);
    const auto escapeEs = own.tryRebind(rowOf(own, "save"), chord(juce::KeyPress::escapeKey));
    const auto noRowEs = own.tryRebind(999, ctrlC);
    locale::setLanguage(locale::Language::english);
    require(!escapeEs.ok && escapeEs.message.isNotEmpty() && escapeEs.message != escape.message
            && !noRowEs.ok && noRowEs.message.isNotEmpty() && noRowEs.message != noRow.message,
            "both reasons have Spanish text of their own");

    // Save and load: the shared chord comes back on both rows, and the emptied rows stay empty.
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("AlienStudioCommandRegistryTests_scope_" + juce::String(juce::Random::getSystemRandom().nextInt(1000000)));
    require(dir.createDirectory().wasOk(), "test folder");
    const auto path = dir.getChildFile("Keymap.json");
    bool ok = false;
    require(keys::saveKeymap(map, path), "keymap saved");
    const auto loaded = keys::loadKeymap(path, &ok);
    require(ok && sameRows(loaded, map), "a keymap with a shared chord loads row for row");
    require(loaded.commandFor(ctrlC) == "openProject" && loaded.commandFor(ctrlC, Scope::song) == "song.copy",
            "after loading, Ctrl+C is still Open project's for the window and Copy's for the timeline");
    require(!path.loadFileAsString().contains("scope") && path.loadFileAsString().contains("\"version\": 1"),
            "the file is the same format as before: no scope is stored");
    require(keys::saveKeymap(same, path), "keymap saved");
    const auto loadedSame = keys::loadKeymap(path, &ok);
    require(ok && sameRows(loadedSame, same) && loadedSame.shortcutFor("openProject").isEmpty(), "rows emptied by a takeover load empty");

    // A file the UISCALE-13 build wrote after Open project took Ctrl+C: the Song row is there, empty. It
    // stays empty; the default is not put back behind the person's back.
    auto era13 = keys::Keymap::stock();
    era13.bindings[static_cast<std::size_t>(rowOf(era13, "openProject"))] = keys::bindingFrom("openProject", ctrlC);
    era13.clear(rowOf(era13, "song.copy"));
    require(keys::saveKeymap(era13, path), "a UISCALE-13 file is written");
    auto from13 = keys::loadKeymap(path, &ok);
    require(ok && sameRows(from13, era13) && from13.shortcutFor("song.copy").isEmpty() && from13.commandFor(ctrlC, Scope::song).isEmpty()
            && from13.commandFor(ctrlC) == "openProject",
            "an emptied Song row from the UISCALE-13 build stays empty");
    const auto giveBack = from13.tryRebind(rowOf(from13, "song.copy"), ctrlC);
    require(giveBack.ok && giveBack.displaced.isEmpty() && giveBack.shared == "openProject" && from13.commandFor(ctrlC, Scope::song) == "song.copy"
            && from13.commandFor(ctrlC) == "openProject",
            "and the person can now give Copy its key back without taking it from Open project");

    // A file written by hand with one chord on two rows of one scope loads as written; the first row runs.
    auto twoRows = keys::Keymap::stock();
    twoRows.bindings[static_cast<std::size_t>(rowOf(twoRows, "openProject"))] = keys::bindingFrom("openProject", ctrlC);
    twoRows.bindings[static_cast<std::size_t>(rowOf(twoRows, "save"))] = keys::bindingFrom("save", ctrlC);
    twoRows.bindings[static_cast<std::size_t>(rowOf(twoRows, "song.cut"))] = keys::bindingFrom("song.cut", ctrlC);
    require(keys::saveKeymap(twoRows, path), "a file with a chord twice in a scope is written");
    const auto tied = keys::loadKeymap(path, &ok);
    require(ok && sameRows(tied, twoRows) && tied.commandFor(ctrlC) == "openProject" && tied.commandFor(ctrlC, Scope::song) == "song.copy",
            "the rows load as written, and in each scope the first row with the chord runs");

    // A file from before the Song commands, where Open project already had Ctrl+C: Copy still gets its default.
    require(path.replaceWithText(R"({"format": "AlienStudioKeymap", "version": 1, "bindings": [{"action": "openProject", "key": 67, "command": true, "shift": false, "alt": false}]})"),
            "an old short file is written");
    const auto grownUp = keys::loadKeymap(path, &ok);
    require(ok && grownUp.shortcutFor("openProject") == "Ctrl+C" && grownUp.shortcutFor("song.copy") == "Ctrl+C"
            && grownUp.shortcutFor("save") == "Ctrl+S" && grownUp.bindings.size() == keys::Keymap::stock().bindings.size(),
            "a command the file does not mention gets its default chord even when a command of another scope has it");

    // Reset to defaults is the stock map: every chord back where it started.
    const auto stock = keys::Keymap::stock();
    require(stock.commandFor(ctrlC, Scope::song) == "song.copy" && stock.commandFor(ctrlC).isEmpty() && stock.shortcutFor("openProject") == "Ctrl+O"
            && stock.shortcutFor("song.cut") == "Ctrl+X" && stock.shortcutFor("save") == "Ctrl+S",
            "the stock keymap gives every chord back");
    dir.deleteRecursively();
    std::cout << "PASS: a chord is shared across scopes and taken over inside one, through save and load\n";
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
                Menu::keepVersionHistory, Menu::exportSong, Menu::exportLoop, Menu::exportDdp, Menu::exportMidi, Menu::exportForeignProject,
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

// UISCALE-10: a command's target. A context menu pins what was clicked; with nothing pinned a command gets the
// owner's fallback (what is selected).
static void targetsPinAndFallBack() {
    commands::Target<juce::String> target;
    require(target.get().isEmpty() && !target.isPinned(), "with no fallback and nothing pinned the target is empty");
    juce::String selection = "selected clip";
    target.fallback = [&] { return selection; };
    require(target.get() == "selected clip", "nothing pinned: the target is the fallback");
    selection = "another clip";
    require(target.get() == "another clip", "the fallback is asked each time");
    {
        const auto pin = target.pin("clicked clip");
        require(target.isPinned() && target.get() == "clicked clip", "a pinned target hides the fallback");
        selection = "a third clip";
        require(target.get() == "clicked clip", "and stays what was clicked when the selection moves");
        {
            const auto inner = target.pin("clicked track");
            require(target.get() == "clicked track", "pins nest");
        }
        require(target.get() == "clicked clip", "ending a pin puts back the one before it");
    }
    require(!target.isPinned() && target.get() == "a third clip", "after the last pin the fallback is back");

    // Commands that read the target: one registry serves a menu (pinned) and the palette (not pinned).
    commands::Registry registry;
    juce::StringArray ran;
    auto rename = command("rename", 1, "Rename");
    rename.label = [&] { return "Rename " + target.get(); };
    rename.isEnabled = [&] { return target.get() != "locked clip"; };
    rename.isTicked = [&] { return target.get() == "clicked clip"; };
    rename.action = [&] { ran.add(target.get()); };
    auto hidden = command("clickOnly", 2, "Only from a click");
    hidden.isVisible = [&] { return target.isPinned(); };
    registry.add(rename); registry.add(hidden);

    const auto shortcut = [](const juce::String& id) { return id == "rename" ? juce::String("F2") : juce::String(); };
    juce::PopupMenu menu;
    {
        const auto pin = target.pin("clicked clip");
        require(commands::addToMenu(menu, registry, 1, shortcut) && commands::addToMenu(menu, registry, 2, shortcut),
                "a shown command is added to a menu");
        require(!commands::addToMenu(menu, registry, 99, shortcut), "an unknown number adds nothing");
    }
    juce::PopupMenu::MenuItemIterator it(menu, false);
    require(it.next() && it.getItem().itemID == 1 && it.getItem().text == "Rename clicked clip" && it.getItem().isEnabled
            && it.getItem().isTicked && it.getItem().shortcutKeyDescription == "F2",
            "a menu item carries the command's number, and its label, enabled, ticked and shortcut for the pinned target");
    require(it.next() && it.getItem().itemID == 2 && it.getItem().shortcutKeyDescription.isEmpty() && !it.next(), "the menu has both items and no more");
    juce::PopupMenu unpinned;
    require(commands::addToMenu(unpinned, registry, 1) && !commands::addToMenu(unpinned, registry, 2),
            "a command that is not shown for the target is left out of the menu");
    const auto rows = palette::entriesFor(registry, shortcut);
    require(rows.size() == 1 && rows[0].label == "Rename a third clip" && rows[0].shortcut == "F2",
            "the palette lists the same command for the fallback target, and not the click-only one");

    // A menu choice runs for the target pinned when it is answered, and does not ask the enabled test again.
    {
        const auto pin = target.pin("clicked clip");
        require(commands::runMenuChoice(registry, 1) && ran == juce::StringArray{"clicked clip"}, "a menu choice acts on what was clicked");
    }
    require(registry.run("rename") && ran.size() == 2 && ran[1] == "a third clip", "the same command from the palette acts on the selection");
    {
        const auto pin = target.pin("locked clip");
        require(!registry.run("rename") && commands::runMenuChoice(registry, 1) && ran.size() == 3 && ran[2] == "locked clip",
                "a choice the menu already offered is carried out; the command checks for itself what changed");
    }
    require(!commands::runMenuChoice(registry, 99), "a number that is not a command is reported, so the menu can handle its own row");
    std::cout << "PASS: a command target pins what was clicked and falls back to the selection\n";
}

// UISCALE-10: the Song timeline's commands, with no timeline behind them.
static void songCommandsAreRegistered() {
    commands::Registry app, song;
    commands::registerAppCommands(app, {});
    commands::registerSongCommands(song);
    require(song.size() > 150, "the Song commands register");
    const auto& catalog = commands::catalog();
    require(catalog.size() == app.size() + song.size(), "the catalog holds every application and Song command: no id or number is refused");

    std::set<juce::String> ids;
    std::set<int> numbers;
    int keyed = 0;
    for (const auto& c : song) {
        require(ids.insert(c.id).second && numbers.insert(c.number).second, "every Song command has its own id and number");
        require(c.id.startsWith("song.") && c.number > 0 && c.number < commands::songNumberBase, "Song ids start with song. and carry a menu number");
        require(app.find(c.id) == nullptr, "no Song id is an application id");
        const auto* listed = catalog.find(c.id);
        require(listed != nullptr && listed->number == c.number + commands::songNumberBase && commands::isSongNumber(listed->number)
                && catalog.findNumber(listed->number) == listed,
                "every Song command resolves in the catalog by id and by number");
        require(c.text().isNotEmpty() && c.name() == c.text() && c.group().startsWith("Song"),
                "with no timeline behind it a Song command keeps its own label, under Song");
        require(c.enabled() && !c.ticked() && c.visible() && c.action != nullptr, "and is enabled, unticked and shown");
        require(song.run(c.id), "running it with no timeline behind it does nothing, safely");
        require(c.shortcuts.empty() || c.keyIgnoresEnabled, "a Song key reaches the timeline, which refuses by itself");
        keyed += static_cast<int>(c.shortcuts.size());
    }
    for (const auto& c : app) require(!commands::isSongNumber(c.number), "no application number is in the Song range");
    require(keyed == 13, "thirteen Song chords are in the keymap");
    require(song.find("song.split") != nullptr && song.find("song.split")->number == commands::SongIds::cmdSplit
            && song.find("song.track.arm")->number == commands::SongIds::cmdArm
            && song.find("song.fadeShape.out.slow")->number == commands::songFadeShapeNumber(1, 2)
            && song.find("song.envelope.cc.74")->text() == "CC74 Brightness"
            && song.find("song.warp.beats")->group() == "Song > Clip > Warp mode",
            "ids, numbers, labels and menus are the ones the timeline's menus use");
    require(keys::actionLabel("song.split") == "Split at play position" && keys::Keymap::stock().shortcutFor("song.split") == "S / Ctrl+E",
            "the shortcut list names a Song command and shows both its keys");

    // A host answers for the label, the tests and the action.
    std::vector<int> performed;
    commands::Registry hosted;
    commands::registerSongCommands(hosted, {[](int number) {
        commands::SongItem item;
        if (number == commands::SongIds::cmdMute) { item.label = "Unmute"; item.ticked = true; }
        if (number == commands::SongIds::cmdCut) item.enabled = false;
        if (number == commands::SongIds::cmdAddWarp) item.shown = false;
        return item;
    }, [&](int number) { performed.push_back(number); }});
    require(hosted.find("song.mute")->text() == "Unmute" && hosted.find("song.mute")->name() == "Mute" && hosted.find("song.mute")->ticked(),
            "the timeline's label and tick show; the shortcut list keeps the fixed name");
    require(hosted.find("song.copy")->text() == "Copy" && !hosted.find("song.cut")->enabled() && !hosted.find("song.warp.addMarker")->visible(),
            "an empty label keeps the command's own; enabled and shown are the timeline's");
    require(hosted.run("song.mute") && !hosted.run("song.cut") && hosted.runFromKey("song.cut")
            && performed == std::vector<int>{commands::SongIds::cmdMute, commands::SongIds::cmdCut},
            "the action reaches the timeline with the command's number; a Song key gets through a greyed item");
    locale::setLanguage(locale::Language::spanish);
    require(song.find("song.split")->group() == juce::String::fromUTF8("Canci\xc3\xb3n > Clip"), "the Song menu name follows the language");
    locale::setLanguage(locale::Language::english);
    std::cout << "PASS: the Song timeline's commands have unique ids that resolve\n";
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    registryBasics();
    targetsPinAndFallBack();
    songCommandsAreRegistered();
    keymapReadsTheRegistry();
    savedBindingsStillLoad();
    chordScopesAndTakeover();
    paletteListsEveryCommand();
    menusReadTheRegistry();
    std::cout << "CommandRegistryTests: all passed\n";
    return 0;
}
