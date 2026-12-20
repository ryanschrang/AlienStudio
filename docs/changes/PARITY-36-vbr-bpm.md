# PARITY-36: MP3 variable bit rate and a tempo tag

The Export song dialog gains two choices.

- MP3 bit rate: besides 320, 256, 192 and 128 kbps it offers Variable V0 (best), V2 and V4 (LAME quality, passed to FFmpeg as `-q:a`). `SongExportDelivery::mp3Vbr` (-1 keeps the constant rate).
- Tempo tag: "Write the project tempo" puts the tempo, rounded to a whole number, in the MP3 (ID3 TBPM) and M4A (tmpo) copies. `SongExportDelivery::bpm` (0 = none; 20 to 400 otherwise, else the export is refused before anything is written). WAV, FLAC, AIFF and Ogg carry no tempo tag.

The FFmpeg command line is now built by `external_export::encodeArguments`, which tests read without FFmpeg. Encoding itself still needs FFmpeg and runs in tests only with `ALIEN_TEST_FFMPEG`.

Not done: stems in the same render pass as the compressed copies.
