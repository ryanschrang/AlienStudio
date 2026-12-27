#pragma once
#include "AppCommands.h"
#include "UiLocale.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

// Window-level shortcuts, and the Song timeline's. Editors keep their own keys. Message thread only; the file
// is user-local.
//
// UISCALE-14: every row has the scope of its command (commands::Scope). A chord may be held once in each scope:
// by one application command and by one Song command. The Song timeline asks for its own scope first while it
// has the keyboard, so its command wins there; anywhere else the key reaches the window, which asks for the
// application scope. The file stores no scope, because the command id decides it.
namespace alien::keys {

// The commands with a shortcut come from the command registry (AppCommands.h). A binding names its command
// by the registry id, which is also what Keymap.json stores, so files saved before the registry still load.
namespace Action = commands::id;

// The fixed name the shortcut list shows for a command.
inline juce::String actionLabel(const juce::String& action, const commands::Registry& registry = commands::catalog()) {
    if (const auto* command = registry.find(action)) return command->name();
    return action;
}

struct Binding {
    juce::String action;   // a command id
    int keyCode{0};
    bool command{false}, shift{false}, alt{false};

    bool active() const noexcept { return keyCode != 0; }
};

inline int normalizeKey(const juce::KeyPress& key) {
    int code = key.getKeyCode();
    if (code >= 'a' && code <= 'z') code = code - 'a' + 'A';
    return code;
}

inline bool sameChord(const Binding& a, const Binding& b) {
    return a.active() && b.active() && a.keyCode == b.keyCode && a.command == b.command && a.shift == b.shift && a.alt == b.alt;
}

inline bool matches(const Binding& binding, const juce::KeyPress& key) {
    if (!binding.active()) return false;
    const auto mods = key.getModifiers();
    if (mods.isCommandDown() != binding.command || mods.isShiftDown() != binding.shift || mods.isAltDown() != binding.alt)
        return false;
    return normalizeKey(key) == binding.keyCode;
}

inline juce::String keyLabel(int code) {
    if (code >= 'A' && code <= 'Z') return juce::String::charToString(static_cast<juce::juce_wchar>(code));
    if (code == ',') return ",";
    if (code >= juce::KeyPress::F1Key && code <= juce::KeyPress::F16Key)
        return "F" + juce::String(1 + code - juce::KeyPress::F1Key);
    return juce::KeyPress(code).getTextDescription();
}

inline juce::String shortcutText(const Binding& binding) {
    if (!binding.active()) return {};
    juce::String text;
    if (binding.command) text << "Ctrl+";
    if (binding.alt) text << "Alt+";
    if (binding.shift) text << "Shift+";
    text << keyLabel(binding.keyCode);
    return text;
}

inline bool acceptableShortcut(const juce::KeyPress& key) {
    const int code = key.getKeyCode();
    if (code == 0 || code == juce::KeyPress::escapeKey || code == juce::KeyPress::returnKey) return false;
    return keyLabel(normalizeKey(key)).isNotEmpty();
}

inline Binding bindingFrom(const juce::String& action, const juce::KeyPress& key) {
    Binding binding;
    binding.action = action;
    binding.keyCode = normalizeKey(key);
    binding.command = key.getModifiers().isCommandDown();
    binding.shift = key.getModifiers().isShiftDown();
    binding.alt = key.getModifiers().isAltDown();
    return binding;
}

// `displaced` is the command in the same scope a successful rebind took the chord from, or empty.
// `shared` is a command in another scope that holds the same chord and keeps it, or empty.
struct RebindResult { bool ok{false}; juce::String message; juce::String displaced; juce::String shared; };

// The scope a row has: its command's. A command the registry does not know counts as the application's.
inline commands::Scope scopeOf(const juce::String& action, const commands::Registry& registry = commands::catalog()) {
    const auto* command = registry.find(action);
    return command != nullptr ? command->scope : commands::Scope::application;
}

// A Song timeline command. Its keys only act while the timeline has the keyboard.
inline bool isSongCommand(const juce::String& action, const commands::Registry& registry = commands::catalog()) {
    const auto* command = registry.find(action);
    return command != nullptr && command->scope == commands::Scope::song;
}

class Keymap {
public:
    std::vector<Binding> bindings;

    // Every registered command's default shortcuts, in registration order.
    static Keymap stock(const commands::Registry& registry = commands::catalog()) {
        Keymap map;
        for (const auto& command : registry)
            for (const auto& chord : command.shortcuts)
                map.bindings.push_back({command.id, chord.keyCode, chord.command, chord.shift, chord.alt});
        return map;
    }

    // The command a key chord is bound to in one scope, or an empty id. The first row wins when a file
    // written by hand gives one chord to two commands of a scope.
    juce::String commandFor(const juce::KeyPress& key, commands::Scope scope = commands::Scope::application,
                            const commands::Registry& registry = commands::catalog()) const {
        for (const auto& binding : bindings)
            if (keys::matches(binding, key) && scopeOf(binding.action, registry) == scope) return binding.action;
        return {};
    }

    // The command of another scope that holds the same chord as this row, or an empty id.
    juce::String sharedWith(int index, const commands::Registry& registry = commands::catalog()) const {
        if (index < 0 || index >= static_cast<int>(bindings.size())) return {};
        const auto& mine = bindings[static_cast<std::size_t>(index)];
        const auto scope = scopeOf(mine.action, registry);
        for (const auto& other : bindings)
            if (sameChord(other, mine) && scopeOf(other.action, registry) != scope) return other.action;
        return {};
    }

    bool matches(const juce::String& action, const juce::KeyPress& key) const {
        for (const auto& binding : bindings)
            if (binding.action == action && keys::matches(binding, key)) return true;
        return false;
    }

    juce::String shortcutFor(const juce::String& action) const {
        juce::StringArray parts;
        for (const auto& binding : bindings)
            if (binding.action == action) {
                const auto text = shortcutText(binding);
                if (text.isNotEmpty()) parts.add(text);
            }
        return parts.joinIntoString(" / ");
    }

    // UISCALE-14: gives a row a chord. A row of the same scope that holds the chord loses it (its row stays,
    // empty) and is named in `displaced`. A row of another scope keeps it and is named in `shared`. Only a key
    // no shortcut may use (Escape, Return, a key with no name) is refused, and then nothing changes.
    RebindResult tryRebind(int index, const juce::KeyPress& key, const commands::Registry& registry = commands::catalog()) {
        if (index < 0 || index >= static_cast<int>(bindings.size()))
            return {false, locale::tr(locale::Id::appearanceStatusSelectShortcut), {}, {}};
        if (!acceptableShortcut(key)) return {false, locale::tr(locale::Id::appearanceStatusReservedKey), {}, {}};
        const auto next = bindingFrom(bindings[static_cast<std::size_t>(index)].action, key);
        const auto scope = scopeOf(next.action, registry);
        RebindResult result{true, {}, {}, {}};
        for (int i = 0; i < static_cast<int>(bindings.size()); ++i) {
            const auto other = bindings[static_cast<std::size_t>(i)];
            if (i == index || !sameChord(other, next)) continue;
            if (scopeOf(other.action, registry) != scope) {
                if (result.shared.isEmpty()) result.shared = other.action;
                continue;
            }
            // The command's own second row holding the chord is just emptied: the command lost nothing.
            if (other.action != next.action && result.displaced.isEmpty()) result.displaced = other.action;
            clear(i);
        }
        bindings[static_cast<std::size_t>(index)] = next;
        return result;
    }

    void clear(int index) {
        if (index < 0 || index >= static_cast<int>(bindings.size())) return;
        auto& binding = bindings[static_cast<std::size_t>(index)];
        binding.keyCode = 0;
        binding.command = binding.shift = binding.alt = false;
    }
};

inline juce::File keymapFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Keymap.json");
}

inline juce::var toVar(const Keymap& map) {
    auto* root = new juce::DynamicObject();
    root->setProperty("format", "AlienStudioKeymap");
    root->setProperty("version", 1);
    juce::Array<juce::var> rows;
    for (const auto& binding : map.bindings) {
        auto* row = new juce::DynamicObject();
        row->setProperty("action", binding.action);
        row->setProperty("key", binding.keyCode);
        row->setProperty("command", binding.command);
        row->setProperty("shift", binding.shift);
        row->setProperty("alt", binding.alt);
        rows.add(juce::var(row));
    }
    root->setProperty("bindings", rows);
    return juce::var(root);
}

inline bool saveKeymap(const Keymap& map, const juce::File& file) {
    file.getParentDirectory().createDirectory();
    return file.replaceWithText(juce::JSON::toString(toVar(map)));
}

// Missing file loads the stock map and reports ok. A corrupt file also loads stock and reports not ok.
// A command the file has no row for (one added after the file was saved) gets its default shortcuts, except
// a chord the file already gives to another command of the same scope, which stays with that and leaves the
// new row empty. Rows the file has are kept as they are: an empty row stays empty, and a chord may sit on an
// application row and a Song row at once (UISCALE-14).
inline Keymap loadKeymap(const juce::File& file, bool* ok = nullptr, const commands::Registry& registry = commands::catalog()) {
    const auto fail = [&] {
        if (ok != nullptr) *ok = false;
        return Keymap::stock(registry);
    };
    if (!file.existsAsFile()) {
        if (ok != nullptr) *ok = true;
        return Keymap::stock(registry);
    }
    if (file.getSize() > 1024 * 1024) return fail();
    const auto parsed = juce::JSON::parse(file);
    if (!parsed.isObject()) return fail();
    if (parsed["format"].toString() != "AlienStudioKeymap" || static_cast<int>(parsed["version"]) != 1) return fail();
    const auto* rows = parsed["bindings"].getArray();
    if (rows == nullptr) return fail();
    Keymap map;
    for (const auto& row : *rows) {
        const auto* command = registry.find(row["action"].toString());
        if (command == nullptr || !row["key"].isInt() && !row["key"].isInt64() && !row["key"].isDouble()) return fail();
        Binding binding;
        binding.action = command->id;
        binding.keyCode = static_cast<int>(row["key"]);
        binding.command = static_cast<bool>(row["command"]);
        binding.shift = static_cast<bool>(row["shift"]);
        binding.alt = static_cast<bool>(row["alt"]);
        if (binding.keyCode < 0) return fail();
        map.bindings.push_back(binding);
    }
    const auto saved = map.bindings.size();
    for (const auto& command : registry) {
        bool known = false;
        for (std::size_t i = 0; i < saved; ++i) known = known || map.bindings[i].action == command.id;
        if (known) continue;
        for (const auto& chord : command.shortcuts) {
            Binding binding{command.id, chord.keyCode, chord.command, chord.shift, chord.alt};
            for (const auto& other : map.bindings)
                if (sameChord(other, binding) && scopeOf(other.action, registry) == command.scope) { binding = Binding{command.id}; break; }
            map.bindings.push_back(binding);
        }
    }
    if (ok != nullptr) *ok = true;
    return map;
}

} // namespace alien::keys
