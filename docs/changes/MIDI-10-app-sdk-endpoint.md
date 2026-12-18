roadmap-id: T1-09
roadmap: MIDI-10 App SDK endpoint open — WindowsUmpInputBackend opens a real Windows MIDI Services input endpoint when the App SDK is linked (ALIEN_WINDOWS_MIDI_SERVICES) or a test SDK bridge is injected; StubWindowsMidiServicesSdk + Midi2UmpInputTests cover enumerate/open/feed without hardware; clean refuse when SDK absent; SysEx librarian, MIDI-CI, high-res plugin delivery and UMP output remain; Windows hardware listening NOT RUN
checklist-id: MIDI-10
checklist: MIDI-10 App SDK endpoint open: WindowsMidiServicesSdk bridge + optional WinRT App SDK path (ALIEN_HAVE_WINDOWS_MIDI_SERVICES); stub inject tests without hardware; refuse when SDK/runtime unavailable; SysEx/MIDI-CI/high-res/UMP output not in this slice; Windows hardware listening NOT RUN.
