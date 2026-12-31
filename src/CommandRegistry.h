#pragma once
#include <juce_core/juce_core.h>
#include <deque>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

// UISCALE-05: one list of commands. The keymap, the command palette and the main window's menus all read it,
// so an action's id, label, default shortcut and enabled test are written once. Message thread only.
namespace alien::commands {

// A key with its modifiers, as a default shortcut. The keymap holds what the user changed it to.
struct Chord {
    int keyCode{0};
    bool command{false}, shift{false}, alt{false};
};

// UISCALE-14: where a command's key chord acts. An application command's chord acts anywhere in the main
// window. A view's command acts only while that view has the keyboard, and there it comes first, so one chord
// may belong to one application command and one command of each view at once. To give another view its own
// keys: add a value here, set it where that view's commands are registered, and have the view's keyPressed
// ask the keymap for its scope (keys::Keymap::commandFor) before it lets the key go on to the window.
enum class Scope { application, song };

struct Command {
    juce::String id;                          // stable; saved key bindings store it
    Scope scope{Scope::application};          // where its key chord acts
    int number{0};                            // what a JUCE menu item or a palette row carries; 0 for none
    std::function<juce::String()> label;      // the text menus and the palette show now (may follow state)
    std::function<juce::String()> title;      // a fixed name for the shortcut list; empty uses the label
    std::function<juce::String()> category;   // "File", or "File > Open recent"; may be empty
    std::vector<Chord> shortcuts;             // default shortcuts, in the order the keymap lists them
    std::function<bool()> isEnabled;          // empty means always
    std::function<bool()> isTicked;           // empty means never
    std::function<bool()> isVisible;          // empty means always; a hidden command is in no menu or palette
    std::function<void()> action;
    bool inPalette{true};                     // false for a command that only makes sense from the keyboard
    // The key chord runs the action even when the menu item is greyed out, because the action refuses by
    // itself where it has to. Kept for the shortcuts that worked this way before the registry.
    bool keyIgnoresEnabled{false};

    juce::String text() const { return label ? label() : id; }
    juce::String name() const { return title ? title() : text(); }
    juce::String group() const { return category ? category() : juce::String(); }
    bool enabled() const { return !isEnabled || isEnabled(); }
    bool ticked() const { return isTicked && isTicked(); }
    bool visible() const { return !isVisible || isVisible(); }
};

class Registry {
public:
    // Refuses an empty id, an id already used, and a number already used (0 may repeat). Order is kept.
    bool add(Command command) {
        if (command.id.isEmpty() || find(command.id) != nullptr) return false;
        if (command.number != 0 && findNumber(command.number) != nullptr) return false;
        list.push_back(std::move(command));
        return true;
    }

    // A found command stays where it is when more are added.
    const Command* find(const juce::String& id) const {
        for (const auto& command : list) if (command.id == id) return &command;
        return nullptr;
    }
    const Command* findNumber(int number) const {
        if (number == 0) return nullptr;
        for (const auto& command : list) if (command.number == number) return &command;
        return nullptr;
    }

    int size() const noexcept { return static_cast<int>(list.size()); }
    const Command& at(int index) const { return list[static_cast<std::size_t>(index)]; }
    auto begin() const noexcept { return list.begin(); }   // registration order
    auto end() const noexcept { return list.end(); }

    // Runs a command if it exists, has an action and is enabled now. Returns whether it ran.
    bool run(const juce::String& id) const { return invoke(find(id), false); }
    bool runNumber(int number) const { return invoke(findNumber(number), false); }
    // The same for a key chord, which a command may let through while its menu item is greyed out.
    bool runFromKey(const juce::String& id) const { return invoke(find(id), true); }

private:
    static bool invoke(const Command* command, bool fromKey) {
        if (command == nullptr || !command->action) return false;
        if (!(fromKey && command->keyIgnoresEnabled) && !command->enabled()) return false;
        const auto action = command->action;   // a copy: the action may change the registry
        action();
        return true;
    }

    std::deque<Command> list;
};

// UISCALE-10: what a command acts on. A right-click menu pins the thing under the pointer while it builds its
// items, and again while the chosen item runs, so the item's label, its enabled test and its action all see
// that thing. A command asked with nothing pinned (from the palette or a key) gets `fallback`, which the owner
// sets to "what is selected now". Pins nest; the last one ended puts back the one before it.
template <typename Value>
class Target {
public:
    std::function<Value()> fallback;

    Value get() const { return pinned ? *pinned : fallback ? fallback() : Value{}; }
    bool isPinned() const noexcept { return pinned.has_value(); }

    class Pin {
    public:
        Pin(Target& owner, Value value) : target(owner), before(std::move(owner.pinned)) { owner.pinned = std::move(value); }
        ~Pin() { target.pinned = std::move(before); }
        Pin(const Pin&) = delete;
        Pin& operator=(const Pin&) = delete;
    private:
        Target& target;
        std::optional<Value> before;
    };
    [[nodiscard]] Pin pin(Value value) { return Pin(*this, std::move(value)); }

private:
    std::optional<Value> pinned;
};

} // namespace alien::commands
