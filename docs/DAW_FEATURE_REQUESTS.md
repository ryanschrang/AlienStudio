# What users of other DAWs ask for most

Status: research snapshot, 2026-12-16. Checked against `main` at `d82eda3`. Companion to
[ROADMAP.md](ROADMAP.md), [FL_ABLETON_PARITY_AUDIT.md](FL_ABLETON_PARITY_AUDIT.md) and
[COMPETITIVE_AUDIT.md](COMPETITIVE_AUDIT.md). It asks one question: of the features that users
of popular DAWs keep requesting, which does Alien Studio already plan, which should move up,
and which is missing from the backlog?

## Short answer

Alien Studio's backlog already covers most of what other DAWs' users ask for. The research
mostly confirms the plan and points at a few priority changes. One backlog item was missing
and is added as `PARITY-44` (group and bus freeze). Priority changes are proposals for the
owner and are not applied in the tables.

## Method and limits

- Sources are public: vendor beta-vote write-ups, official user forums, trade press (Sound On
  Sound, Production Expert, AudioTechnology, Magnetic) and a Reddit thread. Pages are linked
  below. Wording is paraphrased.
- Forum votes and wish-list threads show what vocal users want. They are not market share and
  not a survey, and requests that are still open are the ones that stay visible.
- Several Image-Line threads show only part of their posts to logged-out readers, so the FL
  Studio evidence is a sample.
- Pro Tools data comes from the Ideascale site (2009 to 2018) and later write-ups. It is old and
  is weighted low.
- No recent, citable request lists were found for Bitwig, Logic or Reaper, so they are not used
  for ranking.
- "Alien Studio today" was checked by searching `src/` and the docs on `main` at `d82eda3`. A
  build or Windows listening test was not run, so nothing here says a feature works well.

## Ranked themes

Order is by how many DAW communities ask for it and how recent the requests are.

| # | Theme | Who asks | Alien Studio today | Action |
| --- | --- | --- | --- | --- |
| 1 | Freeze, bounce in place, group and bus freeze | Ableton (bounce in place was the top beta vote; freeze groups second); FL; Pro Tools (track freeze was top for years); Studio One (bus freeze) | Per-track freeze and unfreeze exist (`FINISH-01`, `src/FreezeCommands.h`). A change note exists for flattening a frozen track (`PARITY-07`). No group or bus freeze found in `src/`. | New `PARITY-44` |
| 2 | Plugin stability: sandboxing so a crash does not take down the session | Cubase (first item on the Cubase 15 master list) | Sandbox code and change notes exist (`B7`, `PLUG-01`, `src/SandboxPlugin.h`). `PARITY-38` still says Open. | Finish it; see proposals |
| 3 | ARA 2 (Melodyne-style clip editing in the host) | Ableton (third beta vote, shipped in Live 13); Pro Tools (more ARA integrations) | No ARA or CLAP host code found. Audit says VST3 only. | Keep in `PARITY-38`; see proposals |
| 4 | Remappable keyboard shortcuts | Ableton (June 2026 wish-list thread); FL | A `PARITY-40` note covers keymaps, themes and scaling. Not checked on screen. | Verify that remapping, import and export are in scope |
| 5 | Audio comping and a better warp engine | FL | Take lanes and warping are tracked (`REC-02`, `WARP-03`). | No change |
| 6 | Larger or unlimited mixer tracks, inserts and FX slots | FL (a user-compiled wish list); older Pro Tools forum posts | Change notes exist for `PARITY-14` and `PARITY-25`; `LIVE-04` is Planned. | No change |
| 7 | MPE and polyphonic aftertouch | FL (two posters in one thread) | 8-point MPE expression lanes exist. No aftertouch handling found in `src/`. `PARITY-41` is Tier 5, Low. | Propose raising `PARITY-41` |
| 8 | Nested groups, track folders, routing folders | FL; Pro Tools; Cubase | Track folders landed (`PARITY-32`). Bus and VCA routing exist. | Check nesting depth in a later pass |
| 9 | Solo logic that understands routing | Pro Tools (smart solo with automatic solo-safe) | Bus solo exists, and a solo also keeps the buses it feeds audible (`src/TrackMixer.h`, `src/BusRouting.h`). Returns are never silenced by track solo. | Already covered |
| 10 | Automatic beat gridding | FL | `TEMPO-02` (tempo detection) is Planned. Stem export exists (`src/OnnxStemModel.h`). | Propose raising `TEMPO-02` |
| 11 | Groove and swing | FL (swing grid) | Groove pool and clip groove have notes (`MIDI-05`, `PARITY-29`). | No change |
| 12 | Background autosave that does not freeze the UI | Studio One; FL | Autosave exists (`FILE-02`). Whether a save blocks the UI was not checked. | Add as an acceptance check to `FILE-02` |

Guardrail from the same forums: users also ask DAWs not to bloat the interface. New items
should ship as commands and small panels in the existing layout, not as new modes.

## Evidence by DAW

### Ableton Live

- Beta testers' request voting ranked Bounce in Place first, Freeze Groups second and ARA 2
  third. Bounce in Place shipped in Live 12. Freeze Groups and ARA 2 did not.
  [AudioTechnology review of Live 12](https://audiotechnology.com/?p=80759), February 2024.
- ARA 2 arrived with Live 13 in November 2026, on Arrangement audio clips only and one ARA
  plugin per project. Live 13 also adds Capture Automation, a Step Sequencer clip type, Drum
  Synth, up to 32 rack macros and device slots in the mixer.
  [Magnetic, What's new in Live 13](https://magneticmag.com/2026/11/whats-new-in-ableton-live-13/).
- A June 2026 wish-list thread asks for a built-in shortcut editor, with import and export of
  shortcut profiles. [Ableton forum](https://forum.ableton.com/viewtopic.php?p=1837301).

### FL Studio

Image-Line forum thread "Name 5 features you want the most" (August to September 2026, partly
visible when logged out):

- Robust track freeze, an audio warp engine overhaul, mappable shortcuts and simpler tracks
  ([post page](https://forum.image-line.com/viewtopic.php?p=2073073)).
- MPE with better polyphonic aftertouch, and nested groups in the playlist and channel rack
  ([post page](https://forum.image-line.com/viewtopic.php?p=2071198)).
- Audio comping and warping
  ([post page](https://forum.image-line.com/viewtopic.php?p=2071522)). In the same thread an
  Image-Line staff member lists MIDI 2.0, fixed routing offset and integrated editors as planned.
- AI beat gridding ([post page](https://forum.image-line.com/viewtopic.php?p=2071869)) and a
  swing grid for the playlist ([post page](https://forum.image-line.com/viewtopic.php?p=2072454)).
- A separate April 2025 thread asks for autosave to run without freezing the UI
  ([thread](https://forum.image-line.com/viewtopic.php?p=2000037)).

### Cubase

- The Cubase 15 wishlist master list puts plugin sandboxing first among new features
  ([thread](https://forums.steinberg.net/t/cubase-15-wishlist/948753)).
- A Cubase 16 wishlist post asks for a project-wide concert pitch setting stored with the
  project, default A4 = 440 Hz
  ([thread, page 10](https://forums.steinberg.net/t/cubase-pro-16-wishlist/1033455?page=10)).
- One forum member says requests with many votes are heard by Steinberg
  ([thread, page 2](https://forums.steinberg.net/t/cubase-pro-16-wishlist/1033455?page=2)).

### Pro Tools (dated)

- Ideascale ranking, as summarised by Sound On Sound: track freeze first, then folders in the
  clip list, saved plug-in chains, marker improvements, a polarity switch on every channel and
  bus soloing. Track freeze shipped in Pro Tools 12.4.
  [Sound On Sound](https://www.soundonsound.com/techniques/pro-tools-wish-lists).
- Production Expert's 2024 review of the older wish list says folders in the clip list and
  multiple sessions open were still undelivered.
  [Production Expert](https://production-expert.com/production-expert-1/things-professionals-want-to-see-in-pro-tools-in-2024).
- A 2019 vote by post-production users ranked a "smart solo" with automatic solo-safe.
  [Production Expert](https://www.production-expert.com/home-page/2019/4/4/the-results-are-in-from-the-aca-survey-and-vote-check-out-which-feature-requests-are-the-most-popular).

### Studio One

- Users say two of the most-voted requests, background autosave and bus freeze, have been open
  since 2016 and 2017. [Reddit thread](https://www.reddit.com/r/StudioOne/comments/1g0e1va/).

## Backlog changes made in this change

- Added `PARITY-44` (group and bus freeze) to the master table and Tier 4 of
  [FL_ABLETON_PARITY_AUDIT.md](FL_ABLETON_PARITY_AUDIT.md).
- Added a "Demand signals" section to [ROADMAP.md](ROADMAP.md) that links here.

## Proposals for the owner (not applied)

| Item | Now | Proposal | Why |
| --- | --- | --- | --- |
| `PARITY-38` sandbox half | Medium, Open | Finish and mark the sandbox part separately from CLAP and ARA 2 | Crash isolation tops Cubase users' list, and most of the code is already in |
| `PARITY-41` poly aftertouch | Tier 5, Low | Medium | Two FL posters; MPE lanes already exist, so aftertouch is the missing half |
| `TEMPO-02` tempo detection | Planned | Raise | FL users ask for automatic beat grids on imported audio |
| `PARITY-40` | Landed in part | Confirm remapping and profile import and export | Asked for by Ableton and FL users |
| `FILE-02` autosave | Implemented | Add a check that a save never blocks the UI | Asked for by Studio One and FL users |

## Watch list (not added to the backlog)

Each has thin or dated evidence, or overlaps an existing item.

- **Project reference pitch (A4 = 440 Hz).** One Cubase post. It pairs naturally with `MIDI-09`
  (tuning files) and could be added to that item's scope.
- **Master mono-sum check, dim-solo and pan law options.** Users of Pro Tools, Bitwig and Logic
  mention them, but the sources were not re-checked for this snapshot. Alien Studio's pan is a
  fixed balance law (`src/TrackMixer.h`), so the pan law option is a real gap if it comes back.
- **Opening several projects at once.** Asked for in Pro Tools for years, but the evidence is
  from 2009 to 2019.

## Already covered, no action

Bus solo and solo-through-routing, plugin bypass that skips processing (`src/PluginRuntime.h`),
the Song loudness report (`FINISH-02`), capture MIDI (`MIDI-04`) and stem export.
