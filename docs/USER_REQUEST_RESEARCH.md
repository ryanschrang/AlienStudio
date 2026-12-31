# What users of popular DAWs ask for (research, 2026-12-16)

Status: research only. No source or build files were changed. The gaps found here are listed as
`REQ-nn` rows in [ROADMAP.md](ROADMAP.md) and [FEATURE_CHECKLIST.md](FEATURE_CHECKLIST.md). Items
already built or already planned keep their existing IDs (mostly from the
[parity audit](FL_ABLETON_PARITY_AUDIT.md), PR 709) and are not listed twice. The "Gap" markings are as researched; many have since been built. What is left: [REMAINING_WORK.md](REMAINING_WORK.md).

## How to read the evidence

Vote counts are a snapshot taken on 2026-12-16 and **cannot be compared between sites**: each site
has its own audience, voting rules and age. Requests stay listed for years, some counts include
requests the maker has since delivered, and vocal forum users are not all customers.

| Strength | Meaning |
| --- | --- |
| Strong | A counted vote in the hundreds, or a large share of a named poll |
| Medium | A counted vote of roughly 40 to 150 |
| Weak | A small count, a thread with no count, or an editorial or single-poster opinion |

Sources with counts:

- **Fender Studio Pro (Studio One) requests**, official board sorted by votes:
  <https://feedback-software.fender.com/?sort=top>
- **Cubase feature requests**, official Steinberg forum, vote-sorted feature-request tag:
  <https://forums.steinberg.net/tags/c/cubase/6/feature-request/17?order=votes>
- **Bitwish**, an unofficial community board for Bitwig users:
  <https://bitwish.top/latest?order=votes>
- **Logic Pro Help poll** (February 2026, 131 members, closed, 20 options):
  <https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/>
- **Studio One User Forum poll** (independent forum, 95 voters, choosing features for a third-party
  add-on): <https://studiooneforum.com/threads/which-features-should-go-into-my-next-studio-pro-add-on-feature-voting.2166/>

Sources without usable counts:

- **Ableton:** the [Feature Wishlist forum](https://forum.ableton.com/viewforum.php?f=3) has no
  voting. [Live 13](https://ableton.com/en/blog/live-13-is-coming) (announced November 2026) adds
  ARA 2 and a step sequencer, which shows what the maker chose to build, not a vote.
- **FL Studio:** no vote-ranked list was found; only single-poster threads such as
  [this one](https://forum.image-line.com/viewtopic.php?t=340392).
- **REAPER:** the [feature request forum](https://forum.cockos.com/forumdisplay.php?f=23) blocks
  automated reading and no ranking was found, so REAPER is **not covered**.
- **Pro Tools:** the old voting site is gone. Production Expert (August 2026) names
  [three long-standing gaps](https://www.production-expert.com/production-expert-1/3-pro-tools-features-still-missing-in-2026):
  changing audio device without a restart, several sessions open at once, folders in the clip list.
- **Reddit:** no thread with a usable ranking was found, so none is cited.

## Ranked requests and where Alien Studio stands

Ordered by how strong the evidence is and how many sites raise it. The order is a judgment, not a
computed score. "Done" means code with automated tests exists on `main` at `f6bf53f6`; it does not
mean Windows listening or hardware checks have passed.

| # | Request | Evidence | Strength | Alien Studio |
| --- | --- | --- | --- | --- |
| 1 | ARA 2 (Melodyne-style editing inside the arrangement) | [Logic poll: 72 votes, its top option](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/); [Bitwish thread, since closed](https://bitwish.top/t/audio-random-access-ara2-support/105); added by Ableton in Live 13 | Strong | Planned, not started: PARITY-38 |
| 2 | Capture MIDI after playing | [Bitwish 267](https://bitwish.top/t/midi-capture/40) | Strong | Done: MIDI-04 |
| 3 | MIDI take lanes and comping | [Bitwish 240](https://bitwish.top/t/midi-comping/12) | Strong | **Gap: REQ-01** (take lanes are audio only) |
| 4 | Third-party MIDI effect plugins on the instrument track | [Studio Pro 287](https://feedback-software.fender.com/feedback/139430) | Strong | **Gap: REQ-02** (MIDI FX rack holds built-in devices only) |
| 5 | Split a stereo recording or clip to mono | [Studio Pro 289, accepted](https://feedback-software.fender.com/feedback/139381) | Strong | **Gap: REQ-03** |
| 6 | Dim solo (other tracks stay audible, quieter) | [Studio Pro 270, accepted](https://feedback-software.fender.com/feedback/139379) | Strong | **Gap: REQ-04** (Cue/PFL exists) |
| 7 | LFO and follower modulators | [Studio Pro 243](https://feedback-software.fender.com/feedback/139428) | Strong | Partly done: PARITY-34 (on rack macros) |
| 8 | Plugin crash protection and disabling a bad plugin | [Cubase 73](https://forums.steinberg.net/t/solution-to-crashes-by-plugins-sandboxing-crash-protection/786463); [Logic poll: 40](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/) | Medium, two sites | Partly done: PARITY-38 sandbox, blocklist. **Gap: REQ-05** (open a project with plugins off) |
| 9 | Several controller or automation lanes in the piano roll | [Logic poll: 70](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/) | Medium | **Gap: REQ-06** (one lane at a time) |
| 10 | Link plugin parameters across grouped tracks | [Studio Pro 209](https://feedback-software.fender.com/feedback/139396) | Strong | **Gap: REQ-07** |
| 11 | Import tracks and buses from another project | [Studio Pro 196](https://feedback-software.fender.com/feedback/139403); [Logic poll: 33](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/) | Strong, two sites | **Gap: REQ-08** |
| 12 | Themes, skins, colours | [Bitwish 171](https://bitwish.top/t/theme-skin-support/555); [Logic poll: 49](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/) | Strong | Done: PARITY-40 |
| 13 | Audio to MIDI | [Bitwish 145](https://bitwish.top/t/audio-to-midi-converter/32) | Medium | Done |
| 14 | Video support | [Bitwish 144](https://bitwish.top/t/video-support/80); [Logic poll: 30 (several videos)](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/) | Medium | Planned: PARITY-43 |
| 15 | Linux version | [Cubase 132](https://forums.steinberg.net/t/cubase-and-nuendo-support-for-linux/716449) and [42](https://forums.steinberg.net/t/cubase-for-linux-ii/791266) | Medium | Out of scope: Alien Studio is a Windows 11 DAW (AGENTS.md) |
| 16 | Audio that does not drop out while editing tracks and plugins | [Cubase 122](https://forums.steinberg.net/t/proper-audio-engine-gapless-audio/119037) | Medium | **Unverified: REQ-09** |
| 17 | Expression / articulation maps | [Cubase 118, delivered there](https://forums.steinberg.net/t/achieved-expression-map-helpful-additions/104663) | Medium | **Gap: REQ-10** |
| 18 | Time-stretch in the sampler | [Bitwish 107](https://bitwish.top/t/time-stretching-in-the-sampler/196) | Medium | **Gap: REQ-11** (sampler channels and pads change speed with pitch) |
| 19 | Per-track automatic colours and track notes | [Studio One forum poll: 53 and 40 of 95](https://studiooneforum.com/threads/which-features-should-go-into-my-next-studio-pro-add-on-feature-voting.2166/) | Medium (one small poll) | Manual colours exist. **Gaps: REQ-12, REQ-13** |
| 20 | Pitch editor quality | [Logic poll: 57](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/) | Medium | Note-level editor planned: PARITY-39 |
| 21 | Mouse wheel or stray drags must not move faders | [Cubase 75](https://forums.steinberg.net/t/disable-mouse-fader-movement-in-the-mix-console/117225) | Medium | **Gap: REQ-14** |
| 22 | Tabbed plugin windows | [Cubase 51](https://forums.steinberg.net/t/tabbed-windows-for-vsts-vstis/117075) | Medium | **Gap: REQ-15** |
| 23 | Rename a plugin instance | [Cubase 37](https://forums.steinberg.net/t/rename-plug-ins/117190) | Weak | **Gap: REQ-16** |
| 24 | CPU and latency shown per track | [Logic poll: 37](https://www.logicprohelp.com/forums/topic/163396-logic-feature-request-poll/) | Weak | **Gap: REQ-17** |
| 25 | Quantize audio to the grid | [Bitwish thread, no count](https://bitwish.top/t/audio-quantize/24) | Weak | **Gap: REQ-18** (warp markers exist) |
| 26 | Step recording of notes | [Bitwish thread, no count](https://bitwish.top/t/step-recording/3270) | Weak | **Gap: REQ-19** |
| 27 | Clip launcher / Session view | [Cubase 37](https://forums.steinberg.net/t/session-view-or-clip-launcher-in-cubase-like-bitwig-ableton/735618) | Weak | Done |
| 28 | Scripting API | [Cubase 27](https://forums.steinberg.net/t/full-scripting-api-for-cubase/1026258) | Weak | Partly done: EXT-01 |

Also checked and already present: macro automation lanes, more than ten effect slots,
track folders and versions, slide notes, scale highlighting, linked clips, freeze, stem separation
onto tracks, live loop overdub, changing audio device without restarting (not verified on hardware).

## Heard but not added

No count, or only one poster: several projects open at once, DAWproject interchange, a score
editor, a video lock to SMPTE, user-definable shortcuts (already done), folders in the clip list.

## Limits of this research

- REAPER is not covered, and Ableton and FL Studio have no counted data, so the ranking leans
  toward Studio One, Cubase, Bitwig and Logic users.
- "Gap" rests on searching `src/` and the change notes, not on running the app.
