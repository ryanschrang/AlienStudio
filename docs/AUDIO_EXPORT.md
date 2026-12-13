# Song and loop audio export

Choose **File > Export song** or **File > Export loop**. The dialog offers the selected bar range, a lossless format, bit depth, sample rate, dither, and normalization.

- Set **Deliverables** to **Lossless and Ogg Vorbis** for a shareable copy alongside WAV, FLAC, or AIFF. Choose a parent folder. Alien Studio makes a new export folder and publishes both files together.
- Select **Mono** under **Channels** to write one channel. Alien Studio averages left and right after Master processing.
- **Title** and **Artist** are optional. They go into WAV RIFF INFO tags and Ogg Vorbis comments. For FLAC or AIFF delivery, include the Ogg copy to carry those tags.

Both files use the same range, sample rate, and channel count. Alien Studio renders the Song once. When Normalize is enabled, the encoder reads a temporary floating-point render and applies the same gain to both files. Dither applies to the lossless integer file. The export report measures the delivered mix before format-specific dither or compression.

A cancelled or failed two-format export leaves existing folders untouched. Mixdown choices and tags apply to the current export.
