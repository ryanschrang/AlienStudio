# Plan from the two audits of 2027-01-01

This plan merges two read-only audits (one graded B+, made at commit `4d02fed0`; one graded B-, made at
`6dfff395`). Nothing in it has been started. Each item needs your approval first.

## Short version

- **Five real bugs can spoil a performance or a recording.** Two can leave a note sounding (live keys, and CLAP
  plug-ins). One cuts Song recordings short when you move the playhead. Two affect Record to Song from the Session.
- **All five are small or medium jobs.** The two CLAP fixes can start today. Three should wait until pull request
  1304 is merged, because it changes the same files.
- **The biggest improvement is using more than one processor core.** Today a project can hold 512 tracks, but only
  about 64 to 100 playing MIDI tracks fit in real time on the development PC.
- **Release readiness depends mostly on your decisions**: code signing, how the project is funded, and licensing.
- Listening and audio-hardware testing are left out, because you are doing them. Automated tests are included.

## How the claims were checked

The code was read on `origin/main` at `ec471e7b`. **Nothing was built or run, and no new tests were written.**
"Confirmed" means the code plainly does what the audit describes. It does not mean the fault was reproduced in the
running app. Each fix below starts by writing a test that fails, which is the reproduction.

Open pull requests checked: 1304 (Song recording), 1309 (DDP export), 1310 (device wiring), 1311 (stem
separation), 1258 (MIDI 2.0).

## Every claimed bug

| # | Claim | Verdict | Evidence |
|---|---|---|---|
| 1 | A live note-off is lost if monitoring is switched off while a key is held | **Confirmed** | `src/ToneEngine.cpp:2848` and `2861-2865`: note-offs and "all notes off" are delivered only while monitoring. `src/ProjectController.cpp` `setTrackMonitor` releases nothing |
| 2 | Moving the playhead back during a Song MIDI take is treated as a loop pass | **Confirmed** | `src/ToneEngine.cpp:2605`. `src/SongMidiTake.h` then cuts held notes at the loop end. Pull request 1304 does not change this |
| 3 | A burst of CLAP events can leave a note stuck | **Confirmed, rare** | `src/ClapHost.h:726` drops events when the list is full, but `765-773` marks the key released anyway. Needs more than 2,048 events in one block |
| 4 | CLAP plug-ins get no tempo or transport | **Confirmed** | `src/ClapHost.h:664-672` never sets `process.transport` |
| 5 | Events sent out by CLAP plug-ins are thrown away | **Confirmed** | `src/ClapHost.h:655`. This includes knob moves made in the plug-in's own window, so they cannot be recorded as automation |
| 6 | Record to Song can miss a clip launch | **Confirmed, narrower than described** | It looks 20 times a second (`src/MainComponent.h:508`). With the usual 1-beat or 1-bar launch setting little is missed. A **restart of the same clip is never recorded** (`src/PerformanceRecording.h`, `observe`), and very short or busy-screen cases can be lost |
| 7 | Record to Song can pick the wrong clip | **Confirmed for Channel Rack clips** | `src/ProjectController.cpp:1474` takes the first scene holding that rack clip |
| 8 | Record to Song uses the wrong launch timing | **Confirmed** | `src/ProjectController.cpp:1524` passes the project setting. The engine uses each clip's own setting (`src/ToneEngine.cpp:748`) |
| 9 | Audio edits do not silence live instruments | **Not a bug** | Leaving live synth notes sounding is deliberate (`src/ToneEngine.h`, comment on `letGoOfEditedAudio`) |
| 10 | Automation of a layer's own effects ignores delay ahead of it | **Confirmed, already listed** | `src/PluginRuntime.h:1143-1150`; also in `docs/REMAINING_WORK.md` |
| 11 | Plug-in, macro and MIDI-clip automation changes once per block | **True; a known limit** | `src/PluginRuntime.h:901`, `src/ToneEngine.cpp:1040`. Steps of up to about 11 ms at 512 samples, 48 kHz |
| 12 | Song MIDI delay correction ignores a tempo change inside the delay | **Confirmed, minor** | `src/ToneEngine.cpp:2380-2385` |
| 13 | A full controller queue drops button presses | **True, very unlikely** | `src/MidiControllerMappings.h:105-117`, 512 places |
| 14 | A full record queue loses notes while the take carries on | **Working as designed** | The app says "Some played notes could not be captured" (`src/MainComponent.h:2119`, `2142`) |
| 15 | A sandboxed plug-in spins on the audio thread while waiting | **True, but bounded** | `src/SandboxTransport.h:393-413`; a shared time limit per callback is in place. The sandbox is off by default |
| 16 | Turning a MIDI effect chain on or off while keys are held strands notes | **Not a bug** (by reading) | `src/ToneEngine.cpp` `liveTrackNote` remembers each note's path, and `src/MidiFx.h` `configure` ends sounding notes when the chain changes |
| 17 | The transport's `wasPlaying` flag is fragile | **Not a bug** | The audit itself calls it intentional |

Found while checking number 1: the **sustain pedal and other controllers** have the same weakness. If a track is
disarmed while the pedal is down, the pedal release never reaches it (`src/ToneEngine.cpp:645-668`). It is part of
fix 1.

### Claims that are out of date

| Claim | Today |
|---|---|
| No ASIO | **Stale.** Windows builds include ASIO (`CMakeLists.txt:119-121`). It has not been measured on a real interface |
| 32 tracks (64 compiled maximum) | **Stale.** 512 tracks by default. Pull-request checks and some manual pages still say 32 |
| LIVE-04 is still raising the track limit | **Done** (pull request 1299). Multi-core and memory work remain |
| No DDP export | True on `main`; **pull request 1309 adds it** |
| Song recording has no Notes/Audio switch, no controllers, no punch | True on `main`; **pull request 1304 adds all three** |
| Stem separation is compiled out | True on `main`; **pull request 1311 is reworking it** |
| MIDI 2.0 devices unavailable | True on `main`; **pull request 1258** (draft) adds them |
| Visual device builder missing | **Pull request 1310** (draft) adds device wiring |
| Older plan: no ASIO, stems fixed at 48 kHz, old sandbox wait | All three have since been dealt with |

Still true: unsigned installer, no update check, sandbox off by default, effects mono or stereo only, no score
view, Splice is a placeholder, and the mix is stereo when monitoring in surround.

## Part A: bug fixes, most serious first

Sizes: **S** is a few files and one small pull request; **M** is several files; **L** needs several pull requests.

| Order | Fix | Severity | How | Tests | Files | Size |
|---|---|---|---|---|---|---|
| 1 | Notes and pedal always released (claim 1) | High | Release what a track is sounding when it stops listening (monitor, arm, MIDI source or channel change). Keep note-offs flowing to a track that got the note-on | Hold a note, then change each setting; do the same with the pedal | `ToneEngine.cpp/.h`, `ToneEngineTests.cpp` | S |
| 2 | Moving the playhead ends or splits a Song MIDI take (claim 2) | High | Count a pass only on a real loop wrap. On any other jump, end the take, as audio recording already does | Jump back and forward during a take; loop normally | `ToneEngine.cpp/.h`, `SongMidiTake.h`, `MidiRecordingTests.cpp` | S |
| 3 | Record to Song records what really happened (claims 6, 7, 8) | High | The engine reports each real start, restart and stop, with its position and scene, through a fixed-size queue. This replaces looking 20 times a second, and fixes all three | Restart the same clip; per-clip launch timing; the same rack clip in two scenes; a full queue | `ToneEngine.cpp/.h`, `PerformanceRecording.h`, `ProjectController.cpp/.h`, `PerformanceRecordingTests.h` | M |
| 4 | CLAP never drops a note-off (claim 3) | Medium | Reserve room for note-offs; mark a key released only after its event is accepted | Overfill a block, then panic | `ClapHost.h`, `ClapHostTests.cpp`, the CLAP test plug-in | S |
| 5 | CLAP gets tempo and transport (claim 4) | Medium | Fill the CLAP transport from the host's playhead, which is already set on each slot | Test plug-in records tempo, position, playing and looping | Same as fix 4 | S |
| 6 | CLAP knob moves reach the app (claim 5) | Medium | Accept parameter and gesture events and pass them to the app without allocating on the audio thread. Note output is a later step | Test plug-in sends a change; check the value and automation recording | Same as fix 4 | M |
| 7 | Layer-effect automation waits for delay ahead (claim 10) | Low | Count layer effects in `inputLatency` | Delayed effect in a layer | `PluginRuntime.h` and its test | S |
| 8 | Song MIDI delay across a tempo change (claim 12) | Low | Work out the delay in seconds and convert with the tempo map | Note just after a tempo change | `ToneEngine.cpp`, `MidiRecordingTests.cpp` | S |
| 9 | Controller queue keeps button releases (claim 13) | Low | Reserve room for releases. Do only if touching this file anyway | Fill the queue | `MidiControllerMappings.h` | S |

No work planned for claims 9, 14, 16 and 17. Claim 11 is in Part B. Claim 15 is in Part B under reliability.

## Part B: improvements

### B1. Using more than one processor core (highest value, highest risk)

Measured offline at 256 samples (`docs/TRACK_CAPACITY_DESIGN.md`): 32 playing MIDI tracks use 23 % of a block,
128 use 153 %, 512 use 1011 %.

The engine has two kinds of work. Plug-in instruments and effects are processed a block at a time, track by track
(`PluginRuntime::instruments` and `effectsAndAlign`). Built-in synths and clip playback are driven sample by
sample inside `ToneEngine`. The first is much easier to share between cores.

| Phase | What | Done when |
|---|---|---|
| 0. Measure | Extend the existing capacity report to show where time goes: built-in synths, stock effects, plug-ins, buses, master | Numbers in the document, and a decision whether phase 2 or phase 3 pays more |
| 1. Safety net | Audio fingerprints of reference projects (extend what `QA-04` added). Record today's output exactly | The same project renders identically twice |
| 2. Track chains in parallel | A fixed set of worker threads started in advance; per-track instrument and effect chains shared between them; sidechains and buses form the order; a one-core switch stays | Identical output with 1 and N cores; no allocation in the callback; faster at 64 tracks or more, no worse at 4 |
| 3. Sources in parallel | Change the sample-by-sample loop so each track's synth and clip audio is produced a block at a time | Same tests pass; measured gain on the built-in-synth case |
| 4. Cheaper idle tracks and less memory | Skip silent tracks early; shrink per-track reservations (about 3.7 MiB each, 1.9 GiB at 512) | Measured before and after |

Risks: clicks from workers woken late at small buffers; plug-ins that do not expect to be called from other
threads; shared state that assumes one core (the current sample position, single-writer queues); output that
changes between runs. Phases 2 and 3 should be designed and reviewed on paper before any code.

### B2. Reliability

1. Fixes 1 to 6 above.
2. Three unexplained differences found by `QA-04` (frozen saturator track, a warped clip starting late, a second
   playback differing slightly). They are not in either audit and were not re-checked here. Find the causes. (M)
3. Tests that feed damaged project, MIDI and preset files to the loaders, and a build with memory checking in CI.
   Neither exists today. (M)
4. Before the sandbox is ever on by default: wait without spinning (claim 15). (M)
5. Finer-grained plug-in and macro automation (claim 11), only after B1 phase 0 shows it is affordable. (M)
6. Run the 512-track tests before release. Today pull-request checks build 32 tracks; the Release jobs run after
   merging, or when a pull request carries the `release` label.

### B3. Scale, beyond the multi-core work

Measure before changing: very large projects (the 128 MiB project-file limit is reached with dense clips), screen
drawing with hundreds of tracks, memory used by undo history, and streaming of many audio files. Each becomes a
task only if the measurement shows a problem. (S to measure)

### B4. Plug-in compatibility

1. Fixes 4 to 6, then CLAP note output. (M) MIDI and extra outputs from sandboxed instruments **already exist**, unpushed, on local branch `claude/t1-09-sandbox-midi-outputs`: review and publish that work instead of writing it again. It has not been checked here.
2. Run plug-ins that hang while loading in a separate process automatically. This depends on sandbox reliability
   (B2.4). (L)
3. An automated check of open-source plug-ins in CI, so the list does not rest only on our own test plug-ins. (M)
4. Commercial plug-in results need a person with those plug-ins; the in-app check tool already records them.
5. Maker-locked and 32-bit plug-ins stay unsupported unless you decide otherwise.

### B5. Release readiness

| Step | What | Depends on |
|---|---|---|
| 1 | Bring the README, manual and specification pages up to date (track counts, factory sound counts) | Nothing. **S** |
| 2 | Choose a release point and stop adding features to it | Your decision 1 |
| 3 | Sign the Windows installer | Your decisions 2 and 3 |
| 4 | In-app update check | Signing, and a place to publish releases. **M** |
| 5 | First stable release, with known limits listed | Steps 1 to 3, and your audio testing |

### Splitting the large files

Both audits suggest it. The largest are `TimelineView.h` (6,084 lines), `MainComponent.h` (5,226),
`ProjectController.cpp` (4,693), `PianoRollEditor.h` (3,762) and `ToneEngine.cpp` (3,274). It makes parallel work
easier but changes nothing you can see. Do one file at a time, moving code without changing it, and only when no
open pull request touches that file. B1 phase 3 is the natural moment for `ToneEngine.cpp`.

## What can run at the same time

The rule is one writer per file.

**Wave 1 (can start now)**

| Session | Work | Files it owns |
|---|---|---|
| A | Fixes 4, 5, 6 (in that order) | `ClapHost.h`, CLAP tests and test plug-in |
| B | Fix 7 (an earlier, unpushed fix was found and reused, pull request 1312) | `PluginRuntime.h` and its test |
| C | B1 phase 0 (measure) and phase 1 (fingerprints) | Test and measurement files only |
| D | Documentation truth pass (B5 step 1). Open pull requests also edit manual chapters 9 and 13 | `README.md`, `docs/manual/` |

**Wave 2 (after pull request 1304 is merged)**

| Session | Work | Why one session |
|---|---|---|
| E | Fixes 1, 2, 3 and 8, as separate pull requests, one after another | All change `ToneEngine.cpp` |

Fix 1 does not overlap the lines 1304 changes, so it could start sooner, at the cost of a likely merge conflict.

**Wave 3 (after waves 1 and 2)**

B1 phase 2, then 3 and 4. It changes `ToneEngine.cpp` and `PluginRuntime.h`, so no other session should edit
those while it runs. Fuzz tests, memory checking and open-source plug-in checks can run beside it.

All builds go through the shared one-job queue, so more sessions do not build faster. Three at once is a
sensible most.

## Left out on purpose

Listening and audio-hardware tests (yours), and new features from the audits' lists: factory content, score view,
surround and spatial work, collaboration, AI helpers and interchange formats. Both audits advise against adding
features before reliability.

## Decisions only you can make

1. **Feature hold.** On 2026-12-29 you held new features until the earlier audit work landed. Should the hold now
   last until waves 1 and 2 here are merged? Recommendation: yes; finish what is already open.
2. **Funding and licensing.** Sponsorship or a low monthly licence, and open-source or closed. The project is
   GPL-3.0 today, and closing the source would change the terms needed for the libraries it uses. Get advice
   before deciding.
3. **Code signing.** Whether to pay for a signing certificate or service, or to apply to a signing programme for
   open-source projects. Prices and eligibility were not checked for this plan.
4. **Release scope.** What the first stable release includes, and whether open drafts (MIDI 2.0, device builder,
   stems) are in it.
5. **Sandbox by default.** Keep it off until B2.4 is done? Recommendation: yes.
6. **Multi-core.** Approve the design work now, or only after the bug fixes? Recommendation: measure now (wave 1),
   design during wave 2, build in wave 3.
7. **Plug-ins to test.** Which commercial plug-ins matter to you, since only someone who owns them can check them.
