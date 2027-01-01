# What users of popular DAWs ask for (research, 2026-12-16)

Status: research only. No source or build files were changed. The gaps found here are listed as
`REQ-nn` rows in [ROADMAP.md](ROADMAP.md) and [FEATURE_CHECKLIST.md](FEATURE_CHECKLIST.md). Items
already built or already planned keep their existing IDs (mostly from the
[parity audit](WORKFLOW_PARITY_AUDIT.md), PR 709) and are not listed twice. The "Gap" markings are as researched; many have since been built. What is left: [REMAINING_WORK.md](REMAINING_WORK.md).

## How to read the evidence

Vote counts are a snapshot taken on 2026-12-16 and **cannot be compared between sites**: each site
has its own audience, voting rules and age. Requests stay listed for years, some counts include
requests the maker has since delivered, and vocal forum users are not all customers.

| Strength | Meaning |
| --- | --- |
| Strong | A counted vote in the hundreds, or a large share of a named poll |
| Medium | A counted vote of roughly 40 to 150 |
| Weak | A small count, a thread with no count, or an editorial or single-poster opinion |

The evidence column uses these names for the sources, which are public pages for users of other
music software. The sources themselves are not named here.

| Name | What it is |
| --- | --- |
| Request board | A maker's official request board, sorted by votes |
| Forum vote | The vote-sorted feature requests on another maker's official forum |
| Community board | An unofficial voting board run by users |
| User poll | A closed forum poll from February 2026 (131 members, 20 options) |
| Second user poll | An independent forum poll (95 voters) |

Other makers' forums were checked too. They had no voting, blocked automated reading, or held only
single-poster threads, so they are not counted.

## Ranked requests and where Alien Studio stands

Ordered by how strong the evidence is and how many sites raise it. The order is a judgment, not a
computed score. "Done" means code with automated tests exists on `main` at `f6bf53f6`; it does not
mean Windows listening or hardware checks have passed.

| # | Request | Evidence | Strength | Alien Studio |
| --- | --- | --- | --- | --- |
| 1 | ARA 2 (Melodyne-style editing inside the arrangement) | User poll: 72 votes, its top option; Community board thread, since closed | Strong | Planned, not started: PARITY-38 |
| 2 | Capture MIDI after playing | Community board 267 | Strong | Done: MIDI-04 |
| 3 | MIDI take lanes and comping | Community board 240 | Strong | **Gap: REQ-01** (take lanes are audio only) |
| 4 | Third-party MIDI effect plugins on the instrument track | Request board 287 | Strong | **Gap: REQ-02** (MIDI FX rack holds built-in devices only) |
| 5 | Split a stereo recording or clip to mono | Request board 289, accepted | Strong | **Gap: REQ-03** |
| 6 | Dim solo (other tracks stay audible, quieter) | Request board 270, accepted | Strong | **Gap: REQ-04** (Cue/PFL exists) |
| 7 | LFO and follower modulators | Request board 243 | Strong | Partly done: PARITY-34 (on rack macros) |
| 8 | Plugin crash protection and disabling a bad plugin | Forum vote 73; User poll: 40 | Medium, two sites | Partly done: PARITY-38 sandbox, blocklist. **Gap: REQ-05** (open a project with plugins off) |
| 9 | Several controller or automation lanes in the piano roll | User poll: 70 | Medium | **Gap: REQ-06** (one lane at a time) |
| 10 | Link plugin parameters across grouped tracks | Request board 209 | Strong | **Gap: REQ-07** |
| 11 | Import tracks and buses from another project | Request board 196; User poll: 33 | Strong, two sites | **Gap: REQ-08** |
| 12 | Themes, skins, colours | Community board 171; User poll: 49 | Strong | Done: PARITY-40 |
| 13 | Audio to MIDI | Community board 145 | Medium | Done |
| 14 | Video support | Community board 144; User poll: 30 (several videos) | Medium | Planned: PARITY-43 |
| 15 | Linux version | Forum vote 132 and 42 | Medium | Out of scope: Alien Studio is a Windows 11 DAW (AGENTS.md) |
| 16 | Audio that does not drop out while editing tracks and plugins | Forum vote 122 | Medium | **Unverified: REQ-09** |
| 17 | Expression / articulation maps | Forum vote 118, delivered there | Medium | **Gap: REQ-10** |
| 18 | Time-stretch in the sampler | Community board 107 | Medium | **Gap: REQ-11** (sampler channels and pads change speed with pitch) |
| 19 | Per-track automatic colours and track notes | Second user poll: 53 and 40 of 95 | Medium (one small poll) | Manual colours exist. **Gaps: REQ-12, REQ-13** |
| 20 | Pitch editor quality | User poll: 57 | Medium | Note-level editor planned: PARITY-39 |
| 21 | Mouse wheel or stray drags must not move faders | Forum vote 75 | Medium | **Gap: REQ-14** |
| 22 | Tabbed plugin windows | Forum vote 51 | Medium | **Gap: REQ-15** |
| 23 | Rename a plugin instance | Forum vote 37 | Weak | **Gap: REQ-16** |
| 24 | CPU and latency shown per track | User poll: 37 | Weak | **Gap: REQ-17** |
| 25 | Quantize audio to the grid | Community board thread, no count | Weak | **Gap: REQ-18** (warp markers exist) |
| 26 | Step recording of notes | Community board thread, no count | Weak | **Gap: REQ-19** |
| 27 | Clip launcher / Session view | Forum vote 37 | Weak | Done |
| 28 | Scripting API | Forum vote 27 | Weak | Partly done: EXT-01 |

Also checked and already present: macro automation lanes, more than ten effect slots,
track folders and versions, slide notes, scale highlighting, linked clips, freeze, stem separation
onto tracks, live loop overdub, changing audio device without restarting (not verified on hardware).

## Heard but not added

No count, or only one poster: several projects open at once, DAWproject interchange, a score
editor, a video lock to SMPTE, user-definable shortcuts (already done), folders in the clip list.

## Limits of this research

- Several widely used DAWs have no counted data, so the ranking leans toward users of those that do.
- "Gap" rests on searching `src/` and the change notes, not on running the app.
