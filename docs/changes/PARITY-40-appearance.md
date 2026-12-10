# PARITY-40: custom keymap, themes and UI scale. No project-format change.
roadmap-id: T1-11
roadmap: custom keymap, light / high-contrast / JSON skins and a 75%–200% UI scale (PARITY-40) saved on this computer; AppearanceTests cover chords, conflicts, corrupt files and palette fallback; not checked on screen or on Windows DPI
checklist-id: UI-01
checklist: Theme, shortcuts and scaling (PARITY-40): Options and Help open one panel. Window shortcuts (new, open, save, save as, undo, redo, audio settings, command palette, F10) come from a user-local Keymap.json with conflict refusal and clear/reset. Graphite, Light, High contrast and an AlienStudioTheme JSON skin republish ui::colours and the look-and-feel. Display scaling snaps to 75/100/125/150/175/200% through the desktop scale factor. Appearance.json stores the theme and scale. Editors keep their own keys. AppearanceTests cover this. Not verified on screen, and a running mixer was not remeasured after a scale change.
