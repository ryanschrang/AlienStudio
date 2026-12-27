#pragma once
#include "CommandRegistry.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

// UISCALE-10: a popup menu item made from a registered command, so a context menu says what the palette and
// the shortcut list say. The menu's order and its submenus are written where the menu is built; what an item
// says, and whether it is enabled, ticked or there at all, comes from the registry. Message thread only.
namespace alien::commands {

// The shortcut text for a command id (the keymap's, so a rebound key shows). Empty for none.
using ShortcutText = std::function<juce::String(const juce::String& id)>;

// Adds the command with this number as it is now. Adds nothing, and returns false, for a number that is not
// registered or a command that is not shown now. The item's id is the command's number.
inline bool addToMenu(juce::PopupMenu& menu, const Registry& registry, int number, const ShortcutText& shortcutFor = {}) {
    const auto* command = registry.findNumber(number);
    if (command == nullptr || !command->visible()) return false;
    juce::PopupMenu::Item item(command->text());
    item.itemID = number;
    item.isEnabled = command->enabled();
    item.isTicked = command->ticked();
    if (shortcutFor) item.shortcutKeyDescription = shortcutFor(command->id);
    menu.addItem(std::move(item));
    return true;
}

// Carries out a menu choice. The item was enabled when the menu showed it, and a command checks for itself
// what changed while the menu was open (and says so), so the enabled test is not asked again here.
// Returns false for a number that is not a command, which the caller then handles as one of its own rows.
inline bool runMenuChoice(const Registry& registry, int number) {
    const auto* command = registry.findNumber(number);
    if (command == nullptr) return false;
    if (const auto action = command->action) action();   // a copy: the action may change the registry
    return true;
}

} // namespace alien::commands
