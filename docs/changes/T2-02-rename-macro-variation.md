roadmap-id: T2-02
roadmap: Rename saved rack macro variations in place with Undo and Redo; Release CI compiles one project at a time to avoid overlapping compiler memory use
checklist-id: RACK-01
checklist: Variations... offers Rename variation for each stored snapshot. RenameMacroVariation changes only its trimmed name, preserving values and order even at eight slots, with Preview, Undo, Redo and script support. Blank and overlong names and missing slots are refused. Deferred rename choices are checked against the project, rack owner and saved variations before applying. No project format change. CommandEngineTests cover commands, refusals, history, saving and scripts; Windows manual UI checks are pending.
