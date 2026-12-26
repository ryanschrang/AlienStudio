id: UISCALE-05
title: Command registry for the keymap, the command palette and the application menus
agent: claude
branch: claude/uiscale-05-command-registry
status: in-review
pr: 
cloud-agent: 
files: src/CommandRegistry.h (new), src/AppCommands.h (new), src/Keymap.h, src/CommandPaletteSearch.h, src/CommandPalette.h, src/ApplicationToolbar.h, src/MainComponent.h (keyPressed, one menu case), tests/CommandRegistryTests.cpp (new), tests/CommandPaletteTests.cpp, CMakeLists.txt (one test target)
format-bump: none
depends-on: none
blocked-by: none
next: merge when the Debug build check is green
updated: 2026-12-26T00:50:00-05:00
notes: no roadmap row; phase 2 of the UI audit. The main window's commands are declared once in src/AppCommands.h (id, number, label, menu, default shortcut, enabled/ticked/shown tests). Keymap::stock, the palette rows and ApplicationToolbar::buildMenu read that list. keys::Action is now the command ids (strings), the same ids Keymap.json always stored. Context menus inside the editors are not converted. To add a main-window command: one entry in registerAppCommands, one line in ApplicationToolbar::buildMenu, one case in MainComponent's onCommand switch.
