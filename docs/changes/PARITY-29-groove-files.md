roadmap-id: PARITY-29
roadmap: Groove files (PARITY-29 part 3): a groove in the Groove Pool can be saved to a small versioned JSON file (.agr) and loaded back from the Groove Pool menu (Save <groove> to file... / Load groove from file...). Loading validates the file (size, format, version, one-line name, exactly 16 cells, timing within half a step, velocity -1 to 1) and refuses with a reason. A loaded groove commits the same notes as the saved one. Not done: extracting a groove from audio, grooves on audio regions, hearing it.
checklist-id: PARITY-29
checklist: Groove files (.agr) save and load with strict validation (PianoRollGrooveFile.h, grooveFileChecks); file dialogs and menu NOT RUN by hand; groove from audio and audio-region grooves still open.
