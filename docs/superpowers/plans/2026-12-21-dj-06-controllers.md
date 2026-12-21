# DJ-06 Controllers Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** MIDI learn, an MPK mini IV starter layout and keyboard shortcuts for the DJ window.

**Architecture:** Each DJ control registers an id with a `press` or `set` function; MIDI and keys call those, so they behave exactly like the mouse. The studio's single MIDI consumer (`ToneEngine.cpp`, `midi.processRoutedWithToken`) offers each event to a lock-free `DjMidiTap` first and skips it if taken. The DJ panel drains the tap on its timer.

**Tech Stack:** C++20, JUCE 8. No change to `AlienDJ.dll` or its ABI.

**Spec:** `docs/superpowers/specs/2026-12-21-dj-06-controllers-design.md`

## Global Constraints
- Audio thread: no allocation, lock or log.
- Mapped events are taken only while the DJ window is open.
- Mappings live in `<userApplicationDataDirectory>/Alien Studio/dj-controls.json`, never in a project.
- Draft PR `DJ-06: ...`, progress file `.shared-context/progress/DJ-06-claude.md`, user notes in `docs/DJ_MODULE.md`.
- Builds: one target at a time, `--parallel 1 -- -p:CL_MPCount=1`.

## Review Focus
- A mapped pad must not also sound a studio instrument, and its note-off must be taken too (Task 2).
- Closing the DJ window or unplugging the device with a pad held must release the hold (Tasks 2, 3).
- A key held when the window loses focus must release (Task 5).
- A missing, damaged or unknown-id mapping file must load what it can, not fail (Task 1).
- No MIDI device enabled: Learn says to enable one in Devices rather than waiting silently (Task 4).

---

### Task 1: Mapping model (`src/DjControlMap.h`, `tests/DjControlTests.cpp`)

**Produces** (namespace `alien::dj::controls`):
- `struct Source { bool note; int channel; int number; }` (channel -1 = any)
- `struct Binding { Source source; std::string id; int deck; }` (deck 0, 1, `focused` = 2, `none` = -1)
- `class Map { void bind(Source, std::string id, int deck); void unbind(const std::string& id, int deck); const Binding* find(bool note, int channel, int number) const; const std::vector<Binding>& all() const; juce::String toJson() const; static Map fromJson(const juce::String&); }`
- `Map mpkMiniIv()`
- `class Pickup { bool accept(double incoming01, double current01); void reset(); }`

One source controls one thing and one control has one source: `bind` removes both old ones.
`Pickup` accepts once `incoming` is within 2/127 of `current` or has crossed it, and stays accepting until `current` moves away from the last accepted value by more than 2/127 (mouse or deck switch).

Starter layout (factory user preset, any channel): notes 36-39 hot cues 1-4, 40 play, 41 cue, 42 sync, 43 deck switch (all focused deck); notes 44-51 sampler 1-8; CC 24 EQ low, 25 mid, 26 high, 27 filter, 28 gain, 29 volume, 30 tempo (focused), 31 crossfader.

- [ ] Write tests: `bind` replaces by source and by control; JSON round-trips; `fromJson("garbage")` is empty; an entry missing a field is skipped and the others load; `mpkMiniIv().find(true, 9, 36)->id == "hotcue1"`, `find(false, 0, 31)->id == "crossfader"`; `Pickup`: `accept(0.0, 0.5)` false, `accept(0.6, 0.5)` true (crossed), `accept(0.7, 0.6)` true, after `current` jumps to 0.1 `accept(0.72, 0.1)` false.
- [ ] Add the `DjControlTests` target beside `DjRecorderTests` in `CMakeLists.txt`; build; expect a compile failure.
- [ ] Implement; build and run `ctest -R DjControlTests`; expect PASS.
- [ ] Commit.

### Task 2: MIDI tap (`src/DjMidiTap.h`, `src/ToneEngine.h/.cpp`)

**Consumes:** `controls::Map`.
**Produces:** `alien::dj::MidiTap`
- message thread: `publish(const controls::Map&)`, `setOpen(bool)`, `beginLearn()`, `cancelLearn()`, `bool pop(Event&)` with `struct Event { bool note; int channel, number, value; bool learned, reset; }`
- audio thread, noexcept: `bool takeNote(int channel, int note, bool on)`, `bool takeControl(int channel, int cc, int value)`, `void reset()`
- `ToneEngine::djMidi`

Atomic flags per (kind, channel, number); SPSC ring of 256. A note-off is taken exactly when its note-on was (remember per channel/note, as `MidiControllerMappings::processNote` does). In `ToneEngine.cpp` call `djMidi` before the studio's own handling in both lambdas, and `djMidi.reset()` in the `channel < 0` branch. `setOpen(false)` stops taking new presses but still takes the note-off of a taken note.

- [ ] Tests (in `DjControlTests`): closed takes nothing; open takes only mapped; note-on then `setOpen(false)` then note-off is still taken; an unmapped note-off is not; learn returns the first event once with `learned` and takes it; `reset()` yields an event with `reset`.
- [ ] Implement and wire into `ToneEngine`; build `DjControlTests` and `ToneEngineTests`; expect PASS.
- [ ] Commit.

### Task 3: Controls register and respond (`src/DjControlRegistry.h`, `DjDeckView.h`, `DjSamplerView.h`, `DjModulePanel.h`)

**Produces:** `struct Target { std::string id; int deck; juce::Component* component; std::function<void(bool)> press; std::function<void(double)> set; std::function<double()> get; }`, `class Registry { void add(Target); const Target* find(const std::string&, int deck) const; const std::vector<Target>& all() const; }`, `DjModulePanel::apply(const MidiTap::Event&)`, `DjModulePanel::focusedDeck()`.

Ids: `play cue sync keylock headphones slip match keydown keyup range hotcue1..8 loop1 loop2 loop4 loop8 loop16 loopin loopout reloop loophalf loopdouble jumpback8 jumpback4 jumpfwd4 jumpfwd8 roll1..5 benddown bendup brake reverse assign eqlow eqmid eqhigh killlow killmid killhigh filter gain volume tempo wet1..3 fx1..3` (per deck), `sampler1..8 samplerlevel crossfader master headphonelevel cuemix curve quantize record deckswitch` (deck -1).

`press(true)` does what mouse-down does and `press(false)` what release does (holds: bend, brake, reverse, roll, hot cue). `set` moves the slider with `juce::sendNotificationSync`, so the label and engine update as for a drag. A disabled control ignores both. A continuous binding goes through `Pickup`; a focused-deck switch resets pickups. A `reset` event and the panel's destructor release every held target.

- [ ] Extend `DjPanelLayoutTests`: every id above resolves for each deck it belongs to, and its component is a child of the panel tree; `apply` of a CC bound to `crossfader` moves the slider only after pickup; a note bound to `benddown` then a `reset` event leaves no bend (`state().deck[0]` position advances at normal speed after `render`).
- [ ] Run; expect FAIL. Implement; run; expect PASS. Commit.

### Task 4: Learn, saving and the starter layout (`src/DjLearnOverlay.h`, `DjModulePanel.h`, `MainComponent.h`)

**Consumes:** Tasks 1-3; `DjPanelServices` gains `MidiTap* midi` (`&engine.djMidi`), `juce::File controlsFile`, `std::function<bool()> midiInputEnabled`.

Buttons beside Record: **Learn** (toggle), **Controller: MPK mini IV** (loads `mpkMiniIv()` after a confirm), **Clear mappings** (confirm). While Learn is on, a transparent overlay covers the window: left-click picks the control under it (outlined), the next MIDI event binds it; right-click unbinds; mapped controls are tinted. Status line: "Click a control", "Now move a knob or hit a pad", or "Turn a MIDI device on in Devices first". A button under the pads shows the knob focus: "Controls: Deck A/B". Load the file on open, save on every change, `setOpen(true)` on open and `false` in the destructor. A continuous control takes only CCs and a button takes notes or CCs (CC >= 64 is down).

- [ ] Layout test: overlay invisible by default; with Learn on, picking `play` deck 0 then applying a `learned` event writes a binding that reloads from the file.
- [ ] Implement; run `DjPanelLayoutTests`; expect PASS. Commit.

### Task 5: Keyboard, docs, verification

**Produces:** `controls::Key { int keyCode; const char* id; int deck; }` table in `DjControlMap.h`.

| | play | cue | sync | hot cues 1-4 | loop 4 | reloop | bend - / + | slip | brake |
|---|---|---|---|---|---|---|---|---|---|
| Deck A | Q | W | E | 1 2 3 4 | A | S | Z X | D | F |
| Deck B | P | O | I | 7 8 9 0 | L | K | , . | J | H |

`DjModulePanel` handles `keyPressed`/`keyStateChanged` and releases held keys in `focusOfChildComponentChanged` when focus leaves; key repeat does not re-press. Keys with Ctrl or Alt are ignored.

- [ ] Tests: the table has no duplicate key; pressing Q on the panel toggles play on deck A only; releasing focus releases a held Z.
- [ ] Implement; run all `^Dj` tests; expect PASS.
- [ ] `docs/DJ_MODULE.md`: how to learn, the MPK layout, the key table. Progress file.
- [ ] Release build, test copy in `build-test/dj-06-controllers`, window screenshot, draft PR.
- [ ] User checks with the MPK: enable it in Devices, load the layout, pads and knobs respond, studio stays silent.
