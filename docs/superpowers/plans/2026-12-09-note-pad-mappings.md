# Note-Pad Controller Mappings Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Let a pad or key that sends a MIDI **note** (the usual default for pad controllers) trigger any press-type controller target (clip, scene, Stop all, Play, Stop, mute, solo), the way a CC button does today.

**Architecture:** A controller mapping gains a `source` (`cc` or `note`). The audio thread already routes mapped CCs to the message thread through `MidiControllerMappings` and `MidiControllerEventQueue`; notes get the same path. `MidiInputPipe::process` offers each note to a tap before the note state sees it; a mapped note is swallowed (it never sounds or records) and arrives at `ControllerDispatcher` as a press (127) or release (0). Learn accepts either the next CC or the next note-on. Notes and CCs share one code space (CCs keep codes 0 to 2047, notes are 2048 to 4095), so the dispatcher, queue and tests change little.

**Tech Stack:** C++20, JUCE 8, CMake. Tests are plain executables using `require(...)`.

**Spec:** none written. Origin: the #716 follow-up ("pads that send notes cannot reach any target; the table maps CCs only"). Builds on branch `controller-clip-launch` (PR #716, format 72); if #716 has merged, rebase onto main first.

## Global Constraints

- Real-time safety on the audio thread: no allocation, locks, blocking, or logging in `MidiInputPipe::process`, `MidiControllerMappings::processNote`, or `ToneEngine::process`.
- Project format **73** (72 is #716's clip target). A project with only CC mappings must still write the same JSON as before (no `source` key) and load from formats 67 to 72.
- A note mapping must never leave a stuck or silent note: every note-on that was swallowed has its note-off swallowed, and every note-on that sounded gets its note-off through to the synth even if the mapping changed in between.
- Do not edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md`; add one note file in `docs/changes/` (format in `docs/changes/README.md`).
- Low-load builds: `cmake --build build --config Release --target <T> --parallel 1 -- -p:CL_MPCount=1`, one target at a time.
- Pull request text separates verified behavior from untested assumptions; no real controller is available here, so say so.

## Review Focus

1. A mapping added or removed **between a pad's note-on and note-off** must not hang a note or swallow a release that was never swallowed on (Task 2 test).
2. A **soft pad hit** (velocity under 64) must still press; note-on velocity is ignored and sent as 127 (Task 1 and 2 tests).
3. **Learn** while a note-on arrives: the pad is learned, does not sound, and its note-off does not leak to the synth (Task 2 test).
4. A **device reset or panic** while a mapped pad is held counts it as released, and the next press fires (Task 3 test).
5. The **same number as a CC and as a note** (CC 36 and note 36 on one channel) are two separate controls (Task 1 test).
6. A note source on a **continuous target** (volume, pan, send, macro, plugin parameter) is refused everywhere: command, loader, validator (Tasks 1, 4 tests).

---

### Task 1: Mapping model: `source`, shared code space, validation

**Files:**
- Modify: `src/ControllerMapping.h`
- Test: `tests/MidiControllerMappingsTests.cpp`

**Interfaces:**
- Produces: `enum class controller_map::Source : int { cc = 0, note = 1 }`; `Mapping::source` (default `cc`); `Mapping::code()` returns `channel * 128 + controller` for `cc` and `noteCodeBase + channel * 128 + controller` for `note`; `inline constexpr int noteCodeBase = 2048;` `codeCount` becomes 4096; `inline const char* sourceName(Source)` (`"cc"`, `"note"`); `template <class Text> std::optional<Source> sourceNamed(const Text&)`; `validTarget` unchanged; `validTable` additionally rejects a `note` mapping whose target `continuous(kind)`; `mappingFor(table, code)` unchanged; `bind` unchanged (replaces by `code()` and by target).
- Consumes: nothing from other tasks.

- [ ] **Step 1: Write the failing tests** in `MidiControllerMappingsTests.cpp`: `Mapping{...}` with `source = note` and `code() == 2048 + 9 * 128 + 36`; a CC 36 and a note 36 on channel 9 coexist in `validTable`; `validTable` is false for `{note, Kind::trackVolume}` and true for `{note, Kind::clip}`; `bind` of a note on a code a CC held keeps both; `sourceNamed("note")`.
- [ ] **Step 2: Run to verify they fail** (does not compile or fails on `source`): `ctest -R MidiControllerMappingsTests`. Expected: build error naming `source`.
- [ ] **Step 3: Implement** the fields and functions above in `src/ControllerMapping.h`. `Mapping` stays an aggregate with `operator==` defaulted so tests brace-initialize `{channel, controller, target}` and set `source` after. Keep `controller_map::codeCount` the name; set it to `2 * noteCodeBase`.
- [ ] **Step 4: Run to verify they pass**, plus the old assertions in that file (the learned code 152 is a CC code and must not change).
- [ ] **Step 5: Commit** (`git add src/ControllerMapping.h tests/MidiControllerMappingsTests.cpp`).

### Task 2: Audio-thread note tap and learn

**Files:**
- Modify: `src/MidiControllerMappings.h`, `src/MidiInputEngine.h`, `src/ToneEngine.cpp`
- Test: `tests/MidiControllerMappingsTests.cpp`, `tests/MidiInputTests.cpp`

**Interfaces:**
- Consumes: `controller_map::noteCodeBase`, `Mapping::code()` (Task 1).
- Produces: `bool MidiControllerMappings::processNote(int channel, int note, bool on) noexcept`. Returns true when the note is **consumed** (not to be played). Rules: note-on while learning learns code `noteCodeBase + channel * 128 + note`, marks it consumed-held, returns true; note-on on a mapped note marks it consumed-held and returns true; note-off returns true (and clears the mark) only if that note's on was consumed-held, else false. `void MidiControllerMappings::releaseHeldNotes() noexcept` clears the marks (used on reset). The published `mapped` array covers all 4096 codes. `MidiInputPipe::process(Send&&, Control&&, NoteTap&&)` overload: before `state.handle` for a note-on/off (`status & 0xf0` is `0x90` or `0x80`), call `noteTap(channel, note, on)`; when it returns true skip `state.handle`. The existing two overloads keep their behavior (tap = never consumes).

- [ ] **Step 1: Write the failing tests.** In `MidiControllerMappingsTests.cpp`: a mapped note is consumed on and off; an unmapped note is not; **mapping removed between on and off** still consumes the off (Review Focus 1); **mapping added between on and off** does not consume the off (the note sounded, so its release must reach the synth); learning takes the next note-on as code `2048 + ...`, consumes it, and consumes its off (Review Focus 3); `releaseHeldNotes` forgets the marks. In `MidiInputTests.cpp`: push `0x99, 36, 10` (a soft hit) through a pipe with a tap that consumes note 36 on channel 9: `send` is never called and `isNoteOn(36)` is false; push `0x99, 37, 90` unmapped: `send` is called once.
- [ ] **Step 2: Run to verify they fail** (missing `processNote` and the overload).
- [ ] **Step 3: Implement** `processNote`/`releaseHeldNotes` in `MidiControllerMappings` (held marks are a plain audio-thread-owned `std::array<bool, 2048>`; `mapped` and `publish` grow to `codeCount`; `processCC` unchanged). Add the pipe overload. In `ToneEngine.cpp` line 347 call the three-argument `process`, with the tap calling `controllerMappings.processNote(channel, note, on)` and, when it returns true and the note was mapped (not just swallowed by learn), `controllerEvents.push({code, on ? 127 : 0})`. Add `releaseHeldNotes()` and a `controllerEvents.push({})` reset in the existing `channel < 0` branch.
- [ ] **Step 4: Run to verify they pass**, then `MidiInputTests` and `MidiControllerMappingsTests` in full.
- [ ] **Step 5: Commit.**

### Task 3: Dispatcher and commands

**Files:**
- Modify: `src/CommandEngine.h`, `src/CommandEngine.cpp`, `src/CommandScript.cpp`, `src/ControllerDispatcher.h` (comment only if needed)
- Test: `tests/ControlSurfaceTests.h`

**Interfaces:**
- Consumes: `Source`, `Mapping::source`, `codeCount` (Task 1); the event path (Task 2).
- Produces: `MapController` gains a trailing `controller_map::Source source{controller_map::Source::cc}` (after `parameterId`); `ClearControllerMapping` becomes `{int channel{}, controller{}; controller_map::Source source{controller_map::Source::cc};}`; JSON for both writes `"source": "note"` only when `note` and reads an optional `"source"` ("cc" or "note", anything else refused with a message naming both); `controllerRefusal` refuses a note source on a continuous target with a message containing `a note can only press`; `describe` says `note 36` instead of `CC 36` (`controlName(channel, controller, source)` -> `"channel 10 note 36"`); `mappingsAfter` and `ClearControllerMapping` match on `code()` including the source.
- The dispatcher needs no logic change: a note arrives as value 127 then 0 on code `2048+`, which `pressed` and the held tracking already treat as a press and release. Its `down` array grows with `codeCount`.

- [ ] **Step 1: Write the failing tests** in `ControlSurfaceTests.h`: `MapController{Kind::clip, 2, 1, 9, 36, 0, "", Source::note}` binds, Undoes, names `note 36`; mapping CC 36 and note 36 on channel 9 gives two mappings; `ClearControllerMapping{9, 36, Source::note}` removes only the note; note on `trackVolume` is refused (`says`, "a note can only press"); a pad press (push `{2048 + 9*128 + 36, 127}`) launches the clip once, a repeat without release does nothing, a soft hit (the tap always sends 127) is covered in Task 2; the held pad released by a device reset (`queue.push({})`) fires again on the next press (Review Focus 4); JSON round trip of a note `MapController` and `ClearControllerMapping`; an old script with no `"source"` parses as `cc`; `"source": "knob"` is refused.
- [ ] **Step 2: Run to verify they fail** (`ctest -R CommandEngineTests`).
- [ ] **Step 3: Implement** as listed under Produces. `controllerTarget` copies nothing new (source is part of `Mapping`, not `Target`); `mappingsAfter` builds `Mapping{channel, controller, target, source}`. `validControl` still checks channel 0 to 15 and number 0 to 127 for both sources.
- [ ] **Step 4: Run to verify they pass**, then `CommandScriptTests` and `CommandEngineTests` in full.
- [ ] **Step 5: Commit.**

### Task 4: Save format 73

**Files:**
- Modify: `src/SessionProject.h`, `src/SessionProject.cpp`
- Test: `tests/SessionProjectTests.cpp`

**Interfaces:**
- Consumes: `Source`, `sourceName`, `sourceNamed` (Task 1).
- Produces: `sessionProjectFormatVersion = 73` (comment `73: MIDI controls mapped from notes`); a mapping object gains `"source": "note"` only when `note`; the loader reads an optional `"source"` string, refuses an unknown name, and refuses `"note"` in a file older than format 73 with a message containing `format 73`; the existing `validTable` check refuses a note on a continuous target.

- [ ] **Step 1: Write the failing tests** in `controllerMappingFormatTests`: a `note` clip mapping round-trips and a CC-only table's JSON still contains no `"source"`; a note mapping in a format 72 file is refused (`format 73`); `"source": "knob"` is refused; a note on `trackVolume` is `!valid()` and never written.
- [ ] **Step 2: Run to verify they fail** (`ctest -R SessionProjectTests`).
- [ ] **Step 3: Implement** the writer and loader changes; update the format comment line and nothing else in it.
- [ ] **Step 4: Run to verify they pass**, plus `MixerRoutingTests` and `RackProjectTests` (they assert the current format constant).
- [ ] **Step 5: Commit.**

### Task 5: Session chooser Learn and labels

**Files:**
- Modify: `src/SessionView.h`
- Test: `tests/SessionViewTests.cpp`

**Interfaces:**
- Consumes: the learned code (Task 2), `MapController::source` (Task 3).
- Produces: the Learn button reads `Learn`/`Cancel learn`; while learning the label says `Move a MIDI control or hit a pad…` (update the old test that checks `startsWith("Move a MIDI CC")`); a learned code `>= noteCodeBase` binds with `source = note`, channel `(code - noteCodeBase) / 128`, number `% 128`; the mapped label reads `CC 36  |  Ch 10` or `Note 36  |  Ch 10`; choosing a continuous target and learning a note is refused by the command (the pad is learned but nothing binds; the label stays `Unmapped`) with the refusal shown on the label instead of silence.

- [ ] **Step 1: Write the failing tests** in `controllerMappingChecks`: Learn on a clip target, `processNote(9, 36, true)` then `tick()`: the table holds a note mapping on code `2048 + 9*128 + 36` and the label is `Note 36  |  Ch 10`; Learn on a volume target, a note arrives: nothing binds and the label says a note can only press; the old CC tests still pass with the new button and label text.
- [ ] **Step 2: Run to verify they fail** (`ctest -R SessionViewTests`).
- [ ] **Step 3: Implement** the decode in `tick()`, the labels in `updateControllerMappingLabel()`, and the button text in both places it is set (lines near 176 and 1263). `selectedMapping()` must look up by target, which is unchanged.
- [ ] **Step 4: Run to verify they pass.**
- [ ] **Step 5: Build `AlienStudio` Release, copy the exe to `build-test/note-pads`, add `docs/changes/P0-03-note-pad-mappings.md` (checklist-id MIDI-01; say what is not verified: a real pad controller, notes on channel 10 versus keys on channel 1, pad lights), run `python tools/fold_change_notes.py --check`, commit, push, open the PR against main (or against `controller-clip-launch` if #716 is still open) with test instructions.**

## Out of scope

Velocity as a value (a pad's velocity could drive a send or volume), pad lights and other output to the controller, mapping aftertouch, a global "pads live on channel 10" rule, remapping drum pads away from the drum sampler's notes 36 to 43 (a pad mapped to launch a clip stops playing the drum on that pad; that is the intended trade).
