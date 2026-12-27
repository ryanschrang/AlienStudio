#pragma once
#include "AppCommands.h"
#include "UiLocale.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

// Window-level shortcuts. Editors keep their own keys. Message thread only; the file is user-local.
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

// `displaced` is the command a successful rebind took the chord from, or empty.
struct RebindResult { bool ok{false}; juce::String message; juce::String displaced; };

// UISCALE-13: a Song timeline command. Its keys only act while the timeline has the keyboard, so an
// application command may take one of its chords; the Song command then has no key there until it is given
// one again or the shortcuts are reset.
inline bool isSongCommand(const juce::String& action, const commands::Registry& registry = commands::catalog()) {
    const auto* command = registry.find(action);
    return command != nullptr && commands::isSongNumber(command->number);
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

    // The command a key chord is bound to, or an empty id.
    juce::String commandFor(const juce::KeyPress& key) const {
        for (const auto& binding : bindings)
            if (keys::matches(binding, key)) return binding.action;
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

    // A chord another row holds is refused, with one exception (UISCALE-13): an application command takes a
    // chord from a Song timeline command, whose row is then empty. Nothing else changes when it is refused.
    RebindResult tryRebind(int index, const juce::KeyPress& key, const commands::Registry& registry = commands::catalog()) {
        if (index < 0 || index >= static_cast<int>(bindings.size())) return {false, "Select a shortcut first.", {}};
        if (!acceptableShortcut(key)) return {false, "Escape and Return stay with dialogs.", {}};
        auto next = bindingFrom(bindings[static_cast<std::size_t>(index)].action, key);
        const bool mayTake = !isSongCommand(next.action, registry);
        std::vector<int> taken;
        for (int i = 0; i < static_cast<int>(bindings.size()); ++i) {
            const auto& other = bindings[static_cast<std::size_t>(i)];
            if (i == index || !sameChord(other, next)) continue;
            if (!mayTake || !isSongCommand(other.action, registry))
                return {false, "Already used by " + actionLabel(other.action, registry) + ".", {}};
            taken.push_back(i);
        }
        RebindResult result{true, {}, {}};
        for (const int i : taken) {
            result.displaced = bindings[static_cast<std::size_t>(i)].action;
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
// a chord the file already gives to something else, which stays with that and leaves the new row empty.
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
    // UISCALE-13: a chord the file gives to both an application command and a Song command is the
    // application's, as it is when the shortcut list makes that change; the Song row loads empty.
    for (auto& binding : map.bindings) {
        if (!binding.active() || !isSongCommand(binding.action, registry)) continue;
        for (const auto& other : map.bindings)
            if (!isSongCommand(other.action, registry) && sameChord(other, binding)) { binding = Binding{binding.action}; break; }
    }
    const auto saved = map.bindings.size();
    for (const auto& command : registry) {
        bool known = false;
        for (std::size_t i = 0; i < saved; ++i) known = known || map.bindings[i].action == command.id;
        if (known) continue;
        for (const auto& chord : command.shortcuts) {
            Binding binding{command.id, chord.keyCode, chord.command, chord.shift, chord.alt};
            for (const auto& other : map.bindings)
                if (sameChord(other, binding)) { binding = Binding{command.id}; break; }
            map.bindings.push_back(binding);
        }
    }
    if (ok != nullptr) *ok = true;
    return map;
}

} // namespace alien::keys
