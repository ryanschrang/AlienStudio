# Song and loop audio export

Choose **File > Export song** or **File > Export loop**. The dialog offers the selected bar range, a lossless format, bit depth, sample rate, dither, and normalization.

- **Deliverables** offers a lossless WAV, FLAC, or AIFF file with any combination of Ogg Vorbis, MP3, and M4A (AAC) copies. If you add a copy, choose a parent folder. Alien Studio publishes the completed files together in a new export folder.
- **Mono** under **Channels** writes one channel. Alien Studio averages left and right after Master processing.
- **Title** and **Artist** are optional. WAV uses RIFF INFO tags, Ogg uses Vorbis comments, MP3 uses ID3, and M4A uses its container tags. For FLAC or AIFF delivery, include a compressed copy to carry those tags.

MP3 encodes at 320 kbps. It uses 44.1 or 48 kHz, halving 88.2 or 96 kHz renders for the MP3 only. M4A uses AAC-LC at 256 kbps for stereo or 128 kbps for mono. MP3 and M4A need a separate FFmpeg executable with libmp3lame and AAC encoding. Alien Studio looks on PATH or prompts you to select the executable. [FFmpeg downloads](https://ffmpeg.org/download.html)

**Normalize** can aim for a true peak of -1 dBTP, or for an integrated loudness of -14, -16, -18 or -23 LUFS. A loudness target applies one gain to the whole render and never takes the true peak above -1 dBTP; nothing is limited. When the peak limit comes first, or the loudness cannot be measured (silence, or less than 400 ms), the export message says so. Command scripts set it with `SetExportSettings` (`normalize` true and `loudnessTarget`).

All copies use the same range and channel count from one Song render. When Normalize is enabled, the encoders apply the same gain to a temporary floating-point render. Dither applies to the lossless integer file. The export report measures the mix before format-specific dither or compression.

A cancelled or failed batch leaves existing folders untouched. Mixdown choices and tags apply to the current export.
