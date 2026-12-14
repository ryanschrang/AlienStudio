#pragma once
#include "UiLocale.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

// Window-level shortcuts. Editors keep their own keys. Message thread only; the file is user-local.
namespace alien::keys {

enum class Action {
    newProject, openProject, save, saveAs, undo, redo, audioSettings, commandPalette, openMenus
};

inline juce::String actionId(Action action) {
    switch (action) {
        case Action::newProject: return "newProject";
        case Action::openProject: return "openProject";
        case Action::save: return "save";
        case Action::saveAs: return "saveAs";
        case Action::undo: return "undo";
        case Action::redo: return "redo";
        case Action::audioSettings: return "audioSettings";
        case Action::commandPalette: return "commandPalette";
        case Action::openMenus: return "openMenus";
    }
    return {};
}

inline locale::Id actionLocaleId(Action action) {
    switch (action) {
        case Action::newProject: return locale::Id::actionNewProject;
        case Action::openProject: return locale::Id::actionOpenProject;
        case Action::save: return locale::Id::actionSave;
        case Action::saveAs: return locale::Id::actionSaveAs;
        case Action::undo: return locale::Id::actionUndo;
        case Action::redo: return locale::Id::actionRedo;
        case Action::audioSettings: return locale::Id::actionAudioSettings;
        case Action::commandPalette: return locale::Id::actionCommandPalette;
        case Action::openMenus: return locale::Id::actionOpenMenus;
    }
    return locale::Id::actionSave;
}

inline juce::String actionLabel(Action action) {
    return locale::tr(actionLocaleId(action));
}

inline std::optional<Action> actionFromId(const juce::String& id) {
    for (int i = 0; i <= static_cast<int>(Action::openMenus); ++i) {
        const auto action = static_cast<Action>(i);
        if (actionId(action) == id) return action;
    }
    return std::nullopt;
}

struct Binding {
    Action action{Action::save};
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

inline Binding bindingFrom(Action action, const juce::KeyPress& key) {
    Binding binding;
    binding.action = action;
    binding.keyCode = normalizeKey(key);
    binding.command = key.getModifiers().isCommandDown();
    binding.shift = key.getModifiers().isShiftDown();
    binding.alt = key.getModifiers().isAltDown();
    return binding;
}

struct RebindResult { bool ok{false}; juce::String message; };

class Keymap {
public:
    std::vector<Binding> bindings;

    static Keymap stock() {
        Keymap map;
        auto add = [&](Action action, int code, bool command, bool shift = false, bool alt = false) {
            map.bindings.push_back({action, code, command, shift, alt});
        };
        add(Action::newProject, 'N', true);
        add(Action::openProject, 'O', true);
        add(Action::save, 'S', true);
        add(Action::saveAs, 'S', true, true);
        add(Action::undo, 'Z', true);
        add(Action::redo, 'Z', true, true);
        add(Action::redo, 'Y', true);
        add(Action::audioSettings, ',', true);
        add(Action::commandPalette, 'K', true);
        add(Action::openMenus, juce::KeyPress::F10Key, false);
        return map;
    }

    bool matches(Action action, const juce::KeyPress& key) const {
        for (const auto& binding : bindings)
            if (binding.action == action && keys::matches(binding, key)) return true;
        return false;
    }

    juce::String shortcutFor(Action action) const {
        juce::StringArray parts;
        for (const auto& binding : bindings)
            if (binding.action == action) {
                const auto text = shortcutText(binding);
                if (text.isNotEmpty()) parts.add(text);
            }
        return parts.joinIntoString(" / ");
    }

    RebindResult tryRebind(int index, const juce::KeyPress& key) {
        if (index < 0 || index >= static_cast<int>(bindings.size())) return {false, "Select a shortcut first."};
        if (!acceptableShortcut(key)) return {false, "Escape and Return stay with dialogs."};
        auto next = bindingFrom(bindings[static_cast<std::size_t>(index)].action, key);
        for (int i = 0; i < static_cast<int>(bindings.size()); ++i)
            if (i != index && sameChord(bindings[static_cast<std::size_t>(i)], next))
                return {false, "Already used by " + actionLabel(bindings[static_cast<std::size_t>(i)].action) + "."};
        bindings[static_cast<std::size_t>(index)] = next;
        return {true, {}};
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
        row->setProperty("action", actionId(binding.action));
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
inline Keymap loadKeymap(const juce::File& file, bool* ok = nullptr) {
    const auto fail = [&] {
        if (ok != nullptr) *ok = false;
        return Keymap::stock();
    };
    if (!file.existsAsFile()) {
        if (ok != nullptr) *ok = true;
        return Keymap::stock();
    }
    if (file.getSize() > 1024 * 1024) return fail();
    const auto parsed = juce::JSON::parse(file);
    if (!parsed.isObject()) return fail();
    if (parsed["format"].toString() != "AlienStudioKeymap" || static_cast<int>(parsed["version"]) != 1) return fail();
    const auto* rows = parsed["bindings"].getArray();
    if (rows == nullptr) return fail();
    Keymap map;
    for (const auto& row : *rows) {
        const auto action = actionFromId(row["action"].toString());
        if (!action || !row["key"].isInt() && !row["key"].isInt64() && !row["key"].isDouble()) return fail();
        Binding binding;
        binding.action = *action;
        binding.keyCode = static_cast<int>(row["key"]);
        binding.command = static_cast<bool>(row["command"]);
        binding.shift = static_cast<bool>(row["shift"]);
        binding.alt = static_cast<bool>(row["alt"]);
        if (binding.keyCode < 0) return fail();
        map.bindings.push_back(binding);
    }
    if (ok != nullptr) *ok = true;
    return map;
}

} // namespace alien::keys
