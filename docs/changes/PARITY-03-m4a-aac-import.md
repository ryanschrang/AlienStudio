# PARITY-03 part 2: M4A and AAC audio files can be imported (Windows).
roadmap-id: T1-10
roadmap: import, the sample browser, previews and the sample library accept .m4a and .aac files, decoded through Windows Media Foundation (PARITY-03 part 2; REX still not covered; no format change); AudioClipImportTests cover the extensions, registration and corrupt files; no real M4A file was decoded
checklist-id: FINISH-02
checklist: M4A / AAC import (PARITY-03 part 2): .m4a and .aac join WAV, MP3, FLAC, AIFF and OGG wherever audio is imported or browsed. Windows only, through the system AAC codec (N editions need the Media Feature Pack); a damaged file gives a message naming the codec. Tests cover extensions, registration and corrupt files; decoding a real M4A file is unverified.
