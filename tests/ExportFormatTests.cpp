// P0-04: a Song export's file format, bit depth and dither (WAV, FLAC or AIFF; 16, 24 or 32-bit float; TPDF dither).
#include "WavExport.h"
#include "AudioClipImport.h"
#include "ExportRange.h"
#include "RackSounds.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

static void check(bool ok, const char* message) { if (!ok) { std::cerr << message << '\n'; std::exit(1); } }

static void settingsTests() {
    using alien::ExportFileSettings; using alien::ExportFormat;
    const ExportFileSettings plain;
    check(plain.format == ExportFormat::wav && plain.bitDepth == 24 && !plain.dither && plain.valid(),
          "the default is the 24-bit WAV every export wrote before, without dither");
    for (const auto format : {ExportFormat::wav, ExportFormat::flac, ExportFormat::aiff})
        for (const int bits : {16, 24}) check(ExportFileSettings{format, bits, true}.valid(), "16 and 24 bits are offered in every format");
    check(ExportFileSettings{ExportFormat::wav, 32, false}.valid(), "a WAV can be 32-bit float");
    check(!ExportFileSettings{ExportFormat::flac, 32, false}.valid() && !ExportFileSettings{ExportFormat::aiff, 32, false}.valid(),
          "FLAC and AIFF are not offered as 32-bit float");
    check(!ExportFileSettings{ExportFormat::wav, 20, false}.valid() && !ExportFileSettings{ExportFormat::wav, 8, false}.valid(),
          "other bit depths are refused");
    check(!ExportFileSettings{static_cast<ExportFormat>(7), 24, false}.valid(), "an unknown format is refused");
    check(!ExportFileSettings{ExportFormat::wav, 32, true}.dithered() && ExportFileSettings{ExportFormat::wav, 16, true}.dithered(),
          "dither applies only when the export reduces to 16 or 24 bits");
    check(ExportFileSettings{ExportFormat::flac, 16, true}.describe() == "48 kHz, 16-bit FLAC, dithered"
          && ExportFileSettings{ExportFormat::wav, 32, true}.describe() == "48 kHz, 32-bit float WAV"
          && ExportFileSettings{ExportFormat::aiff, 24, false}.describe() == "48 kHz, 24-bit AIFF"
          && ExportFileSettings{ExportFormat::flac, 16, true, 44100}.describe() == "44.1 kHz, 16-bit FLAC, dithered"
          && ExportFileSettings{ExportFormat::wav, 24, false, 88200}.describe() == "88.2 kHz, 24-bit WAV",
          "settings describe themselves for the export dialog and status");
    for (const int rate : {44100, 48000, 88200, 96000})
        check(ExportFileSettings{ExportFormat::wav, 24, false, rate}.valid(), "44.1, 48, 88.2 and 96 kHz are offered");
    for (const int rate : {0, 22050, 32000, 192000, -48000})
        check(!ExportFileSettings{ExportFormat::wav, 24, false, rate}.valid(), "other sample rates are refused");
    check(plain.isDefault() && plain.sampleRate == 48000 && !ExportFileSettings{ExportFormat::wav, 24, false, 44100}.isDefault(),
          "the default is 48 kHz");
    for (const auto format : {ExportFormat::wav, ExportFormat::flac, ExportFormat::aiff})
        check(ExportFileSettings::formatFromId(ExportFileSettings{format}.formatId()) == format, "format names round-trip");
    check(!ExportFileSettings::formatFromId("mp3") && !ExportFileSettings::formatFromId("WAV"), "unknown format names are refused");
    {   // P0-04 part 3: normalize is off by default, a non-default choice, and said in the description.
        ExportFileSettings normalized{ExportFormat::wav, 24, false}; normalized.normalize = true;
        check(!plain.normalize && normalized.valid() && !normalized.isDefault() && normalized.describe() == "48 kHz, 24-bit WAV, normalized to -1 dBTP",
              "normalize is an option, off by default");
    }
    {   // T2-03 (format 142): a loudness target, under the -1 dBTP ceiling.
        ExportFileSettings loud{ExportFormat::wav, 24, false}; loud.normalize = true; loud.loudnessTarget = -16;
        check(plain.loudnessTarget == 0 && loud.valid() && loud.describe() == "48 kHz, 24-bit WAV, normalized to -16 LUFS",
              "a loudness target is valid and described");
        auto wrong = loud; wrong.loudnessTarget = -12;
        auto off = loud; off.normalize = false;
        check(!wrong.valid() && !off.valid(), "only the offered targets, and only with normalize on");
        const double ceiling = std::pow(10.0, -1.0 / 20.0);
        const auto about = [](double a, double b) { return std::abs(a - b) < 1.0e-9; };
        check(about(loud.normalizeGain(0.5, -10.0), std::pow(10.0, -6.0 / 20.0)), "a louder mix is turned down to the target");
        check(about(loud.normalizeGain(0.1, -30.0), std::pow(10.0, 14.0 / 20.0)), "a quieter mix with room is turned up to the target");
        check(about(loud.normalizeGain(0.8, -30.0), ceiling / 0.8), "the true peak ceiling caps the gain");
        check(about(loud.normalizeGain(0.0, std::nullopt), 1.0) && about(loud.normalizeGain(0.5, std::nullopt), 1.0)
              && about(loud.normalizeGain(1.0, std::nullopt), ceiling), "unmeasurable loudness leaves the level, under the ceiling");
        check(loud.loudnessNote(-16.02).isEmpty(), "a reached target needs no note");
        check(loud.loudnessNote(-19.4) == "The -16 LUFS target was not reached: the -1 dBTP peak limit held it at -19.4 LUFS.",
              "a capped export says what it reached");
        check(loud.loudnessNote(std::nullopt).contains("could not be measured"), "and so does an unmeasurable one");
        check(plain.loudnessNote(std::nullopt).isEmpty(), "nothing to say without a target");
    }
    check(juce::String(ExportFileSettings{ExportFormat::flac, 16, false}.extension()) == ".flac"
          && juce::String(ExportFileSettings{ExportFormat::aiff, 16, false}.extension()) == ".aiff"
          && juce::String(plain.extension()) == ".wav", "each format has its file extension");
}

// The integrated-loudness meter at another rate: a 997 Hz sine at -20 dBFS in both channels reads the same LUFS at
// 44.1, 88.2 and 96 kHz as at 48 kHz (BS.1770: a 0 dBFS sine reads -3.01 LUFS in one channel, so about -20 LUFS for this one in two).
static double sineLufs(double rate) {
    alien::IntegratedLoudness48k meter(rate);
    const double amplitude = std::pow(10.0, -20.0 / 20.0);
    for (int i = 0; i < static_cast<int>(rate * 5); ++i) {
        const double x = amplitude * std::sin(2.0 * 3.14159265358979323846 * 997.0 * i / rate);
        meter.push(x, x);
    }
    return meter.lufs().value_or(-1000.0);
}
static void meterRateTests() {
    const double at48 = sineLufs(48000);
    check(std::abs(at48 - -20.0) < 0.1, "a -20 dBFS stereo sine reads about -20 LUFS at 48 kHz");
    for (const double rate : {44100.0, 88200.0, 96000.0}) check(std::abs(sineLufs(rate) - at48) < 0.05, "the loudness meter reads the same at any rate");
    // The spectral balance's bands do not move with the rate.
    const auto balanceOf = [](double rate, double hz) {
        alien::SpectralBalance48k meter(rate);
        for (int i = 0; i < static_cast<int>(rate * 2); ++i) { const double x = std::sin(2.0 * 3.14159265358979323846 * hz * i / rate); meter.push(x, x); }
        return meter.levels();
    };
    for (const double rate : {44100.0, 96000.0}) {
        const auto a = balanceOf(48000, 1000), b = balanceOf(rate, 1000);
        check(a && b && std::abs((*a)[alien::SpectralBalance48k::high] - (*b)[alien::SpectralBalance48k::high]) < 1.0
              && std::abs((*a)[alien::SpectralBalance48k::low] - (*b)[alien::SpectralBalance48k::low]) < 1.0,
              "a 1 kHz tone reads the same balance at any rate");
    }
}

static void ditherTests() {
    alien::ExportDither a(16), b(16);
    const double step = 1.0 / 32768.0;
    check(std::abs(a.stepSize() - step) < 1e-12, "a 16-bit step is one part in 32768");
    double sum = 0, squares = 0; bool same = true, bounded = true;
    constexpr int count = 200000;
    for (int i = 0; i < count; ++i) {
        const float x = a.next();
        same = same && x == b.next();
        bounded = bounded && std::abs(x) <= step * 1.000001;
        sum += x; squares += static_cast<double>(x) * x;
    }
    check(same, "dither starts from the same seed, so exporting twice writes the same file");
    check(bounded, "triangular dither stays within one step either side");
    check(std::abs(sum / count) < step * 0.01, "dither adds no offset");
    // Two uniform values of half a step summed: variance step^2/6.
    const double variance = squares / count;
    check(std::abs(variance / (step * step / 6.0) - 1.0) < 0.02, "dither has the triangular distribution's power");
    alien::ExportDither deep(24);
    check(std::abs(deep.stepSize() - 1.0 / 8388608.0) < 1e-15, "a 24-bit step is one part in 8388608");
}

struct Song {
    std::unique_ptr<alien::SessionProjectData> project = std::make_unique<alien::SessionProjectData>();
    std::unique_ptr<alien::ArrangementPlayback> song = std::make_unique<alien::ArrangementPlayback>();
    alien::WavExportOptions options;
    Song() {
        using namespace alien::timeline;
        check(project->channelRack.setStepOn(0, 0, 0, true) && project->channelRack.setStepOn(0, 0, 8, true), "program a kick pattern");
        song->timeline.setLengthBars(3);
        Region region; region.row = rackRowBase; region.source = 0; region.start = ticksPerBar; region.length = ticksPerBar;
        check(song->timeline.place(region), "place the pattern on bar two");
        project->timeline = song->timeline;
        for (int c = 0; c < project->channelRack.channelCount; ++c) {
            const auto& info = project->channelRack.info[static_cast<std::size_t>(c)];
            if (info.isBuiltin()) options.rackClips[static_cast<std::size_t>(c)] = alien::rack::builtinClip(info.builtinId()).get();
        }
    }
};

struct Read {
    double rate{}; int channels{}; int bits{}; bool floating{}; std::int64_t frames{};
    juce::AudioBuffer<float> samples;
};
static Read readBack(const juce::File& file) {
    juce::AudioFormatManager formats; formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    check(reader != nullptr, "the exported file opens as audio");
    Read r{reader->sampleRate, static_cast<int>(reader->numChannels), static_cast<int>(reader->bitsPerSample),
           reader->usesFloatingPointData, reader->lengthInSamples, {}};
    r.samples.setSize(2, static_cast<int>(r.frames));
    reader->read(&r.samples, 0, static_cast<int>(r.frames), 0, true, true);
    return r;
}
static juce::File tempFile(const char* name, const char* extension) {
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile(name, extension);
}

static void batchDeliveryTests() {
    Song s;
    s.project->channelRack.channels[0].pan = -0.75f;
    const auto root = tempFile("alien-export-delivery", "");
    check(root.createDirectory().wasOk(), "create the export test directory");
    juce::String error;
    std::atomic<bool> cancel{false};
    alien::DrumSamplePointers noDrums{};
    auto options = s.options;
    options.fromTick = alien::timeline::ticksPerBar;
    options.toTick = 2 * alien::timeline::ticksPerBar;
    options.file.bitDepth = 32;
    options.file.sampleRate = 44100;
    auto render = [&](const juce::File& path, std::optional<alien::MasterExportLevels>* levels = nullptr) {
        const auto ok = alien::exportArrangementWav(path, *s.project, *s.song, noDrums, cancel, error, nullptr, options, levels);
        if (!ok) std::cerr << error << '\n';
        return ok;
    };
    const auto stereoFile = root.getChildFile("stereo.wav");
    check(render(stereoFile), "render a stereo reference");
    const auto stereo = readBack(stereoFile);

    options.delivery = {true, true, "Export title", "Export artist"};
    options.delivery.album = "Export album";
    options.delivery.copyright = "(c) 2026 Export";
    const auto folder = root.getChildFile("Song exports");
    std::optional<alien::MasterExportLevels> levels;
    check(render(folder, &levels), "render a two-format mono delivery");
    const auto wav = folder.getChildFile("Song exports.wav");
    const auto ogg = folder.getChildFile("Song exports.ogg");
    const auto pcm = readBack(wav), compressed = readBack(ogg);
    check(pcm.channels == 1 && compressed.channels == 1 && pcm.frames == stereo.frames
              && compressed.frames == stereo.frames && pcm.rate == 44100 && compressed.rate == 44100,
          "WAV and Ogg share the selected rate, channel layout and exact range length");
    const auto frames = static_cast<int>(pcm.frames);
    double sum = 0.0;
    float largestError = 0.0f, stereoDifference = 0.0f;
    double oggEnergy = 0, pcmEnergy = 0, product = 0;
    for (int i = 0; i < frames; ++i) {
        const auto l = stereo.samples.getSample(0, i), r = stereo.samples.getSample(1, i);
        const auto sample = pcm.samples.getSample(0, i), lossy = compressed.samples.getSample(0, i);
        stereoDifference = std::max(stereoDifference, std::abs(l - r));
        largestError = std::max(largestError, std::abs(sample - (l + r) * 0.5f));
        sum += static_cast<double>(sample) * sample;
        pcmEnergy += static_cast<double>(sample) * sample;
        oggEnergy += static_cast<double>(lossy) * lossy;
        product += static_cast<double>(sample) * lossy;
    }
    check(stereoDifference > 0.001f && largestError < 1.0e-6f, "mono averages both channels of a non-centred mix");
    check(oggEnergy > 0.01 && product / std::sqrt(oggEnergy * pcmEnergy) > 0.97,
          "decoded Ogg carries the same audio as the lossless file");
    check(levels && std::abs(levels->rms - std::sqrt(sum / frames)) < 1e-7,
          "the loudness report measures the single output channel");

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto tagsPresent = [&](const juce::File& file, const char* title, const char* artist) {
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        return reader && reader->metadataValues[title] == "Export title" && reader->metadataValues[artist] == "Export artist";
    };
    check(tagsPresent(wav, juce::WavAudioFormat::riffInfoTitle, juce::WavAudioFormat::riffInfoArtist)
          && tagsPresent(ogg, juce::OggVorbisAudioFormat::id3title, juce::OggVorbisAudioFormat::id3artist),
          "both formats store title and artist in their own metadata");
    const auto extraTags = [&](const juce::File& file, const char* album, const char* copyright) {
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        return reader && reader->metadataValues[album] == "Export album" && reader->metadataValues[copyright] == "(c) 2026 Export";
    };
    // JUCE's Ogg writer stores title, artist and album but has no copyright comment, so only the WAV carries copyright.
    check(extraTags(wav, juce::WavAudioFormat::riffInfoProductName, juce::WavAudioFormat::riffInfoCopyright),
          "WAV stores album and copyright in its INFO chunk");
    {
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(ogg));
        check(reader && reader->metadataValues[juce::OggVorbisAudioFormat::id3album] == "Export album",
              "Ogg stores the album");
    }

    options.file.normalize = true;
    const auto normalized = root.getChildFile("Normalized");
    check(render(normalized, &levels) && levels && std::abs(levels->truePeak - std::pow(10.0, -1.0 / 20.0)) < 1e-6,
          "normalized mono delivery measures its -1 dBTP target");
    const auto normalizedPcm = readBack(normalized.getChildFile("Normalized.wav"));
    const auto normalizedOgg = readBack(normalized.getChildFile("Normalized.ogg"));
    check(normalizedPcm.frames == pcm.frames && normalizedOgg.frames == pcm.frames
          && normalizedOgg.samples.getMagnitude(0, 0, frames) > pcm.samples.getMagnitude(0, 0, frames),
          "normalization scales the Ogg copy as well as the lossless file");
    check(normalized.findChildFiles(juce::File::findFiles, false).size() == 2,
          "normalization leaves only the two deliverables");

    const auto collision = folder.getChildFile("unchanged.txt");
    check(collision.replaceWithText("keep") && !render(folder) && collision.loadFileAsString() == "keep",
          "a collision leaves the existing folder alone");
    cancel.store(true);
    const auto cancelled = root.getChildFile("Cancelled");
    check(!render(cancelled) && !cancelled.exists(), "a cancelled export publishes no folder");
    check(root.findChildFiles(juce::File::findDirectories, false).size() == 2,
          "cancel and collision leave no staging folders");
    // PARITY-36: stems carry the Ogg copy in the same pass; mono and tags stay Song options.
    cancel.store(false);
    {
        auto stemOptions = s.options;
        stemOptions.stems = true;
        stemOptions.delivery.oggCopy = true;
        const auto stems = root.getChildFile("Stems with copies");
        check(alien::exportArrangementWav(stems, *s.project, *s.song, noDrums, cancel, error, nullptr, stemOptions), error.toRawUTF8());
        const auto wavs = stems.findChildFiles(juce::File::findFiles, false, "*.wav");
        const auto oggs = stems.findChildFiles(juce::File::findFiles, false, "*.ogg");
        check(!wavs.isEmpty() && wavs.size() == oggs.size(), "every stem has an Ogg copy beside it");
        for (const auto& wavFile : wavs) {
            const auto copy = readBack(wavFile.withFileExtension(".ogg")), original = readBack(wavFile);
            check(copy.frames == original.frames && copy.channels == 2 && copy.rate == original.rate,
                  "a stem's Ogg copy has the stem's length, channels and rate");
        }
        check(stems.getChildFile("README.txt").loadFileAsString().contains("compressed copies"), "the stem notes mention the copies");
        stemOptions.delivery.mono = true;
        check(!alien::exportArrangementWav(root.getChildFile("Mono stems"), *s.project, *s.song, noDrums, cancel, error, nullptr, stemOptions)
              && !root.getChildFile("Mono stems").exists(), "mono stems are still refused");
    }
    // PARITY-36: split mono writes the left and right channels as two files in a new folder, in place of the stereo file.
    cancel.store(false);
    {
        options.file.normalize = false;
        options.delivery = {};
        options.delivery.splitMono = true;
        const auto split = root.getChildFile("Split mono");
        check(render(split), "render a split mono delivery");
        const auto left = readBack(split.getChildFile("Split mono-L.wav")), right = readBack(split.getChildFile("Split mono-R.wav"));
        check(split.findChildFiles(juce::File::findFiles, false).size() == 2, "split mono leaves only the left and right files");
        check(left.channels == 1 && right.channels == 1 && left.frames == stereo.frames && right.frames == stereo.frames
                  && left.rate == 44100 && right.rate == 44100,
              "each split file is one channel with the stereo render's length and rate");
        float leftError = 0.0f, rightError = 0.0f;
        for (int i = 0; i < static_cast<int>(stereo.frames); ++i) {
            leftError = std::max(leftError, std::abs(left.samples.getSample(0, i) - stereo.samples.getSample(0, i)));
            rightError = std::max(rightError, std::abs(right.samples.getSample(0, i) - stereo.samples.getSample(1, i)));
        }
        check(leftError == 0.0f && rightError == 0.0f && left.samples.getMagnitude(0, 0, static_cast<int>(left.frames)) > 0.001f,
              "the left and right files are the stereo render's channels, sample for sample");
        const auto refuses = [&](const char* name, auto&& configure, const char* why) {
            auto refused = options;
            refused.delivery = {};
            refused.delivery.splitMono = true;
            configure(refused);
            const auto path = root.getChildFile(name);
            check(!alien::exportArrangementWav(path, *s.project, *s.song, noDrums, cancel, error, nullptr, refused) && !path.exists(), why);
        };
        refuses("Split and mono", [](auto& o) { o.delivery.mono = true; }, "split mono is refused with a mono mix");
        refuses("Split and Ogg", [](auto& o) { o.delivery.oggCopy = true; }, "split mono is refused with compressed copies");
        refuses("Split and tags", [](auto& o) { o.delivery.title = "t"; }, "split mono is refused with tags");
        refuses("Split stems", [](auto& o) { o.stems = true; }, "split mono is refused for stems");
    }
    check(root.deleteRecursively(), "clean up test exports");
}

static void externalCodecTests() {
    using alien::external_export::metadataText;
    using alien::external_export::mp3SampleRate;
    check(mp3SampleRate(44100) == 44100 && mp3SampleRate(48000) == 48000
          && mp3SampleRate(88200) == 44100 && mp3SampleRate(96000) == 48000,
          "MP3 retains standard rates and halves the higher render rates");
    check(metadataText("a=b; #x", "a\\b").contains("title=a\\=b\\; \\#x\nartist=a\\\\b\n"),
          "FFmetadata values escape delimiters and backslashes");
    check(metadataText("t", "a", "Al=bum", "(c) x").endsWith("album=Al\\=bum\ncopyright=(c) x\n")
          && !metadataText("t", "a").contains("album=") && !metadataText("t", "a").contains("copyright="),
          "FFmetadata carries album and copyright only when they are set");
    // PARITY-36: a tempo tag by the key each format reads, a variable MP3 rate, and the command line that carries them.
    check(metadataText("t", "a", {}, {}, "TBPM", 127.6).endsWith("TBPM=128\n") && metadataText("t", "a", {}, {}, "tmpo", 90.0).endsWith("tmpo=90\n")
          && !metadataText("t", "a", {}, {}, "TBPM", 0.0).contains("TBPM") && !metadataText("t", "a").contains("TBPM"),
          "FFmetadata carries the tempo as a whole number, and only when one is set");
    {
        using alien::external_export::Codec;
        using alien::external_export::encodeArguments;
        const juce::File ffmpeg("C:/tools/ffmpeg.exe"), in("C:/x/in.wav"), tagFile("C:/x/t.ffmeta"), out("C:/x/out.mp3");
        const auto cbr = encodeArguments(ffmpeg, in, tagFile, out, Codec::mp3, 48000, 2, 1.0, 256);
        const auto vbr = encodeArguments(ffmpeg, in, tagFile, out, Codec::mp3, 48000, 2, 1.0, 256, 2);
        check(cbr.contains("-b:a") && cbr[cbr.indexOf("-b:a") + 1] == "256k" && !cbr.contains("-q:a"), "a constant MP3 rate is passed as -b:a");
        check(vbr.contains("-q:a") && vbr[vbr.indexOf("-q:a") + 1] == "2" && !vbr.contains("-b:a"), "a variable MP3 rate is passed as LAME quality, not a bit rate");
        check(encodeArguments(ffmpeg, in, {}, out, Codec::aac, 48000, 2, 1.0).contains("-movflags"), "the M4A command line is unchanged");
        using D = alien::SongExportDelivery;
        check(D::validMp3Vbr(-1) && D::validMp3Vbr(0) && D::validMp3Vbr(2) && D::validMp3Vbr(4) && !D::validMp3Vbr(1) && !D::validMp3Vbr(9)
              && D::validBpm(0.0) && D::validBpm(20.0) && D::validBpm(400.0) && !D::validBpm(19.0) && !D::validBpm(401.0) && !D::validBpm(std::nan("")),
              "the variable-rate quality and tempo tag have bounds");
    }
    alien::SongExportDelivery rates;
    check(rates.mp3Kbps == 320 && alien::SongExportDelivery::validMp3Kbps(128) && alien::SongExportDelivery::validMp3Kbps(256)
          && !alien::SongExportDelivery::validMp3Kbps(0) && !alien::SongExportDelivery::validMp3Kbps(100)
          && alien::SongExportDelivery::mp3RateChoices.front() == 320,
          "the MP3 bit rate defaults to 320 and is one of 128, 192, 256 or 320");
    rates.album = juce::String::repeatedString("x", alien::SongExportDelivery::maxTagLength + 1);
    check(!rates.tagsFit() && rates.hasTags(), "an album past the tag length does not fit");

    Song s;
    s.project->channelRack.channels[0].pan = -0.75f;
    const auto root = tempFile("alien-external-codec", "");
    check(root.createDirectory().wasOk(), "create codec test directory");
    juce::String error;
    std::atomic<bool> cancelled{false};
    alien::DrumSamplePointers noDrums{};
    auto options = s.options;
    options.fromTick = alien::timeline::ticksPerBar;
    options.toTick = 2 * alien::timeline::ticksPerBar;
    options.file.sampleRate = 96000;
    options.file.normalize = true;
    options.delivery = {true, true, "Title = A; #1", "Artist \"Name\""};
    options.delivery.mp3Copy = true;
    options.delivery.aacCopy = true;
    const auto output = root.getChildFile("Final copies");
    {   // a tempo outside 20 to 400 and an unknown VBR quality refuse before anything is written
        auto bad = options; bad.delivery.bpm = 5.0;
        check(!alien::exportArrangementWav(root.getChildFile("Bad tempo"), *s.project, *s.song, noDrums, cancelled, error, nullptr, bad)
              && error.contains("tempo") && !root.getChildFile("Bad tempo").exists(), "a tempo tag of 5 is refused");
        bad = options; bad.delivery.mp3Vbr = 7;
        check(!alien::exportArrangementWav(root.getChildFile("Bad vbr"), *s.project, *s.song, noDrums, cancelled, error, nullptr, bad)
              && error.contains("variable") && !root.getChildFile("Bad vbr").exists(), "an unknown VBR quality is refused");
    }
    const auto render = [&](std::optional<alien::MasterExportLevels>* levels = nullptr) {
        return alien::exportArrangementWav(output, *s.project, *s.song, noDrums, cancelled, error, nullptr, options, levels);
    };
    check(!render() && error.contains("FFmpeg") && !output.exists(),
          "missing encoder refuses a batch before publishing anything");

    const auto invalid = root.getChildFile("invalid ffmpeg.exe");
    check(invalid.replaceWithText("Not a program"), "create a file that cannot start as FFmpeg");
    options.delivery.ffmpeg = invalid;
    check(!render() && error.contains("FFmpeg") && !output.exists()
          && root.findChildFiles(juce::File::findDirectories, false).isEmpty(),
          "an encoder start failure cleans up even after producing lossless audio");

    const auto configured = juce::SystemStats::getEnvironmentVariable("ALIEN_TEST_FFMPEG", {});
    if (configured.isEmpty()) {
        check(root.deleteRecursively(), "remove codec test fixtures");
        std::cout << "Packed codec read-back skipped. Set ALIEN_TEST_FFMPEG to run it.\n";
        return;
    }
    const auto ffmpeg = juce::File(configured);
    check(ffmpeg.existsAsFile(), "configured FFmpeg test executable exists");
    options.delivery.ffmpeg = ffmpeg;
    std::optional<alien::MasterExportLevels> levels;
    const auto ok = render(&levels);
    if (!ok) std::cerr << error << '\n';
    check(ok && levels && std::abs(levels->truePeak - std::pow(10.0, -1.0 / 20.0)) < 1e-6,
          "native FFmpeg codecs share the normalized mix and its loudness report");
    check(output.findChildFiles(juce::File::findFiles, false).size() == 4,
          "WAV, Ogg, MP3 and M4A publish together without temporary files");

    const auto runFfmpeg = [&](juce::StringArray args) {
        args.insert(0, ffmpeg.getFullPathName());
        juce::ChildProcess process;
        if (!process.start(args, 0)) return false;
        if (!process.waitForProcessToFinish(30000)) {
            process.kill();
            return false;
        }
        return process.getExitCode() == 0;
    };
    const auto pcm = readBack(output.getChildFile("Final copies.wav"));
    for (const auto* extension : {".mp3", ".m4a"}) {
        const bool mp3 = juce::String(extension) == ".mp3";
        const auto copy = output.getChildFile(juce::String("Final copies") + extension);
        const auto decoded = root.getChildFile(juce::String("Decoded") + extension + ".wav");
        check(runFfmpeg({"-nostdin", "-loglevel", "error", "-i", copy.getFullPathName(), "-c:a", "pcm_f32le", decoded.getFullPathName()}),
              "the corresponding encoder output decodes as audio");
        const auto lossy = readBack(decoded);
        check(lossy.channels == 1 && lossy.rate == (mp3 ? 48000.0 : 96000.0)
              && std::abs(lossy.frames / lossy.rate - pcm.frames / pcm.rate) < 0.04
              && lossy.samples.getMagnitude(0, 0, static_cast<int>(lossy.frames)) > 0.2f,
              "codec read-back preserves mono, audible audio, and duration within codec padding");
        if (mp3) {
            juce::ChildProcess probe;
            const juce::StringArray args{ffmpeg.getFullPathName(), "-hide_banner", "-nostdin", "-i", copy.getFullPathName(),
                                         "-t", "0", "-f", "null", "-"};
            check(probe.start(args), "start the MP3 stream inspection");
            if (!probe.waitForProcessToFinish(30000)) {
                probe.kill();
                check(false, "MP3 stream inspection finishes within its timeout");
            }
            const auto description = juce::StringArray::fromLines(probe.readAllProcessOutput());
            const auto stream = std::find_if(description.begin(), description.end(), [](const auto& line) {
                return line.contains("Audio: mp3") && line.contains("320 kb/s");
            });
            check(probe.getExitCode() == 0 && stream != description.end(), "the MP3 audio stream is 320 kbps");
        }
        const auto metadata = root.getChildFile(juce::String("Tags") + extension + ".txt");
        check(runFfmpeg({"-nostdin", "-loglevel", "error", "-i", copy.getFullPathName(), "-map_metadata", "0", "-f",
                        "ffmetadata", metadata.getFullPathName()})
              && metadata.loadFileAsString().contains("title=Title \\= A\\; \\#1")
              && metadata.loadFileAsString().contains("artist=Artist \"Name\""),
              "ID3 and M4A tags retain title and artist punctuation");
    }
    options.file.normalize = false;
    options.file.sampleRate = 48000;
    options.delivery.oggCopy = false;
    options.delivery.aacCopy = false;
    const auto pair = root.getChildFile("WAV and MP3");
    check(alien::exportArrangementWav(pair, *s.project, *s.song, noDrums, cancelled, error, nullptr, options)
          && pair.getChildFile("WAV and MP3.wav").existsAsFile() && pair.getChildFile("WAV and MP3.mp3").existsAsFile()
          && pair.findChildFiles(juce::File::findFiles, false).size() == 2,
          "the default unnormalized WAV and MP3 pair publishes exactly two files");
    check(root.deleteRecursively(), "remove real codec test exports");
}

static void exportTests() {
    Song s;
    juce::String error; std::atomic<bool> never{false}; alien::DrumSamplePointers noDrums{};
    using alien::ExportFileSettings; using alien::ExportFormat;

    // The reference: the default export, a 24-bit WAV.
    const auto referenceFile = tempFile("alien-export-reference", ".wav");
    std::optional<alien::MasterExportLevels> referenceLevels;
    check(alien::exportArrangementWav(referenceFile, *s.project, *s.song, noDrums, never, error, nullptr, s.options, &referenceLevels),
          "export the default WAV");
    const auto reference = readBack(referenceFile);
    check(reference.rate == 48000 && reference.channels == 2 && reference.bits == 24 && !reference.floating,
          "the default export is unchanged: 48 kHz, stereo, 24-bit WAV");
    const int bar = 96000;
    check(reference.frames == 3 * bar, "three bars at 120 bpm are three times 96000 frames");
    check(reference.samples.getMagnitude(0, bar, bar) > 0.1f, "the pattern sounds in bar two");

    struct Case { ExportFormat format; int bits; bool dither; const char* name; };
    const Case cases[] {
        {ExportFormat::wav, 16, false, "wav-16"}, {ExportFormat::wav, 16, true, "wav-16-dither"}, {ExportFormat::wav, 32, false, "wav-32f"},
        {ExportFormat::flac, 16, true, "flac-16"}, {ExportFormat::flac, 24, false, "flac-24"},
        {ExportFormat::aiff, 16, true, "aiff-16"}, {ExportFormat::aiff, 24, false, "aiff-24"},
    };
    for (const auto& c : cases) {
        auto options = s.options; options.file = ExportFileSettings{c.format, c.bits, c.dither};
        const auto file = tempFile((juce::String("alien-export-") + c.name).toRawUTF8(), options.file.extension());
        std::optional<alien::MasterExportLevels> levels;
        error.clear();
        const bool exported = alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options, &levels);
        if (!exported) std::cerr << error << '\n';
        check(exported, c.name);
        const auto got = readBack(file);
        std::cerr << c.name << ": " << got.bits << " bits, " << got.frames << " frames\n";
        check(got.rate == 48000 && got.channels == 2, "every format is 48 kHz stereo");
        check(got.bits == c.bits && got.floating == (c.bits == 32), "the file has the chosen bit depth");
        check(got.frames == reference.frames, "every format is as long as the default export");
        // The same mix, to within the coarser format's step and its dither.
        const double tolerance = c.bits == 16 ? 3.0 / 32768.0 : 3.0 / 8388608.0;
        float worst = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < static_cast<int>(got.frames); ++i)
                worst = std::max(worst, std::abs(got.samples.getSample(ch, i) - reference.samples.getSample(ch, i)));
        check(worst <= tolerance, "the exported audio is the default export's, to within the bit depth");
        // Bar one is silent: without dither it stays digital silence, with dither it carries low noise.
        const float silence = got.samples.getMagnitude(0, 0, bar / 2);
        const double step = c.bits == 16 ? 1.0 / 32768.0 : 1.0 / 8388608.0;
        if (options.file.dithered()) check(silence > 0 && silence <= 2.0 * step, "dither adds noise of no more than a step or so to silence");
        else check(silence == 0, "without dither silence stays silent");
        // The levels the export reports are the mix's, not the dither's.
        check(levels && referenceLevels && levels->peak == referenceLevels->peak && levels->rms == referenceLevels->rms,
              "the reported levels do not depend on the file format or dither");
        file.deleteFile();
    }

    // P0-04 part 2: the Song rendered at another rate. The file is that rate and that many frames; the same song
    // measures the same loudness, and the kick sounds in bar two only.
    struct RateCase { int rate; ExportFormat format; int bits; const char* name; };
    const RateCase rates[] {{44100, ExportFormat::flac, 16, "flac-44k"}, {88200, ExportFormat::aiff, 24, "aiff-88k"},
                            {96000, ExportFormat::wav, 32, "wav-96k"}};
    for (const auto& c : rates) {
        auto options = s.options; options.file = ExportFileSettings{c.format, c.bits, c.bits == 16, c.rate};
        const auto file = tempFile((juce::String("alien-export-") + c.name).toRawUTF8(), options.file.extension());
        std::optional<alien::MasterExportLevels> levels;
        error.clear();
        const bool exported = alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options, &levels);
        if (!exported) std::cerr << error << '\n';
        check(exported, c.name);
        const auto got = readBack(file);
        const int rateBar = 2 * c.rate;
        std::cerr << c.name << ": " << got.rate << " Hz, " << got.frames << " frames";
        if (levels && levels->integratedLufs && referenceLevels->integratedLufs)
            std::cerr << ", " << *levels->integratedLufs << " LUFS (48 kHz: " << *referenceLevels->integratedLufs << "), true peak "
                      << levels->truePeak << " (" << referenceLevels->truePeak << ")";
        std::cerr << '\n';
        check(got.rate == c.rate && got.channels == 2 && got.bits == c.bits, "the file has the chosen sample rate and bit depth");
        check(got.frames == 3 * rateBar, "three bars at 120 bpm are six seconds at any rate");
        check(got.samples.getMagnitude(0, 0, rateBar / 2) <= 2.0f / 32768.0f, "bar one is silent (dither aside)");
        check(got.samples.getMagnitude(0, rateBar, rateBar) > 0.1f, "the pattern sounds in bar two");
        check(levels && levels->integratedLufs && referenceLevels->integratedLufs
              && std::abs(*levels->integratedLufs - *referenceLevels->integratedLufs) < 0.5,
              "the same song measures the same integrated loudness at any rate");
        check(std::abs(20 * std::log10(levels->truePeak / referenceLevels->truePeak)) < 1.0, "and about the same true peak");
        const auto reimported = alien::decodeSessionAudioClip(file, true);
        check(reimported.clip && reimported.error.isEmpty() && reimported.clip->sampleRate == c.rate
              && reimported.clip->channels == 2 && reimported.clip->frames == static_cast<std::size_t>(3 * rateBar),
              "exported WAV/FLAC/AIFF file can be re-imported cleanly");
        file.deleteFile();
    }

    // Dither is the same each time: two dithered exports of one song are the same file.
    {
        auto options = s.options; options.file = ExportFileSettings{ExportFormat::wav, 16, true};
        const auto first = tempFile("alien-export-dither-a", ".wav"), second = tempFile("alien-export-dither-b", ".wav");
        check(alien::exportArrangementWav(first, *s.project, *s.song, noDrums, never, error, nullptr, options)
              && alien::exportArrangementWav(second, *s.project, *s.song, noDrums, never, error, nullptr, options), "export twice with dither");
        juce::MemoryBlock a, b; first.loadFileAsData(a); second.loadFileAsData(b);
        check(a == b, "a dithered export is reproducible");
        first.deleteFile(); second.deleteFile();
    }

    // A combination the format cannot hold, or a rate not offered, is refused before anything is written.
    {
        auto options = s.options; options.file = ExportFileSettings{ExportFormat::wav, 24, false, 22050};
        const auto file = tempFile("alien-export-rate-refused", ".wav");
        error.clear();
        check(!alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options) && error.isNotEmpty()
              && !file.exists(), "a 22.05 kHz export is refused with a message and no file");
    }
    {
        auto options = s.options; options.file = ExportFileSettings{ExportFormat::flac, 32, false};
        const auto file = tempFile("alien-export-refused", ".flac");
        error.clear();
        check(!alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options) && error.isNotEmpty(),
              "32-bit float FLAC is refused with a message");
        check(!file.exists(), "a refused export writes no file");
    }
    // T2-03: a loudness target scales the whole render to it, or to the true peak ceiling when that comes first.
    for (const int wanted : {-23, -14}) {
        const double ceiling = std::pow(10.0, -1.0 / 20.0);
        const double byLoudness = std::pow(10.0, (wanted - *referenceLevels->integratedLufs) / 20.0);
        const double gain = std::min(byLoudness, ceiling / referenceLevels->truePeak);
        std::cerr << "loudness " << wanted << ": mix " << *referenceLevels->integratedLufs << " LUFS, gain " << gain
                  << (gain < byLoudness ? " (capped)" : "") << std::endl;
        auto options = s.options; options.file = ExportFileSettings{ExportFormat::wav, 32, false};
        options.file.normalize = true; options.file.loudnessTarget = wanted;
        const auto file = tempFile("alien-export-loudness", ".wav");
        std::optional<alien::MasterExportLevels> levels;
        error.clear();
        check(alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options, &levels), "a loudness export");
        check(levels && levels->integratedLufs
              && std::abs(*levels->integratedLufs - (*referenceLevels->integratedLufs + 20.0 * std::log10(gain))) < 1.0e-6
              && std::abs(levels->truePeak - gain * referenceLevels->truePeak) < 1.0e-6 && levels->truePeak <= ceiling + 1.0e-9,
              "the file has the target loudness, or the ceiling's");
        file.deleteFile();
    }

    // P0-04 part 3: Normalize scales the whole render so its true peak is -1 dBTP, in any format, and reports what it wrote.
    {
        const double target = std::pow(10.0, -1.0 / 20.0);
        const double gain = target / referenceLevels->truePeak;
        std::cerr << "normalize: reference true peak " << referenceLevels->truePeak << ", gain " << gain << std::endl;
        auto options = s.options; options.file = ExportFileSettings{ExportFormat::wav, 32, false}; options.file.normalize = true;
        const auto file = tempFile("alien-export-normalized", ".wav");
        std::optional<alien::MasterExportLevels> levels;
        error.clear();
        check(alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options, &levels), "a normalized export");
        const auto got = readBack(file);
        check(got.rate == 48000 && got.bits == 32 && got.floating && got.frames == reference.frames, "the normalized file has the chosen format and length");
        float worst = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < static_cast<int>(got.frames); ++i)
                worst = std::max(worst, std::abs(got.samples.getSample(ch, i) - static_cast<float>(gain) * reference.samples.getSample(ch, i)));
        check(worst <= 4.0 * gain / 8388608.0 + 1e-6, "it is the default export scaled by one gain");
        check(levels && std::abs(levels->truePeak - target) < 1e-6 && std::abs(levels->peak - gain * referenceLevels->peak) < 1e-6
              && levels->integratedLufs && std::abs(*levels->integratedLufs - (*referenceLevels->integratedLufs + 20.0 * std::log10(gain))) < 1e-6,
              "the reported levels are the normalized file's: true peak -1 dBTP");
        check(got.samples.getMagnitude(0, 0, static_cast<int>(got.frames)) <= target + 1e-6
              && got.samples.getMagnitude(1, 0, static_cast<int>(got.frames)) <= target + 1e-6, "no sample is above the target");
        file.deleteFile();

        auto flac = s.options; flac.file = ExportFileSettings{ExportFormat::flac, 16, true, 44100}; flac.file.normalize = true;
        const auto flacFile = tempFile("alien-export-normalized", ".flac");
        error.clear();
        check(alien::exportArrangementWav(flacFile, *s.project, *s.song, noDrums, never, error, nullptr, flac, &levels), "a normalized, dithered 16-bit FLAC");
        const auto small = readBack(flacFile);
        const float loudest = std::max(small.samples.getMagnitude(0, 0, static_cast<int>(small.frames)), small.samples.getMagnitude(1, 0, static_cast<int>(small.frames)));
        check(small.rate == 44100 && small.bits == 16 && small.frames == 3 * 88200, "it keeps its rate, depth and length");
        check(loudest > target - 0.05 && loudest <= target + 3.0 / 32768.0, "and peaks at the target, dither aside");
        check(small.samples.getMagnitude(0, 0, 88200 / 2) > 0 && small.samples.getMagnitude(0, 0, 88200 / 2) <= 2.0f / 32768.0f,
              "its silent bar carries only the dither");
        const auto reimportedFlac = alien::decodeSessionAudioClip(flacFile, true);
        check(reimportedFlac.clip && reimportedFlac.error.isEmpty() && reimportedFlac.clip->sampleRate == 44100.0
              && reimportedFlac.clip->frames == 3 * 88200, "normalized exported FLAC re-imports cleanly");
        flacFile.deleteFile();

        std::atomic<bool> cancel{true};
        const auto cancelledFile = tempFile("alien-export-normalize-cancelled", ".wav");
        error.clear();
        check(!alien::exportArrangementWav(cancelledFile, *s.project, *s.song, noDrums, cancel, error, nullptr, options) && !cancelledFile.exists(),
              "a cancelled normalized export writes nothing");
    }
    referenceFile.deleteFile();
}

// P0-04 part 3: the export dialog's From bar / To bar follow meter changes and stay inside the song.
// P0-04: a freeze renders at the chosen sample rate too, so an export at that rate does not convert the frozen audio.
static void freezeRateTests() {
    using namespace alien::timeline;
    juce::String error;
    std::atomic<bool> never{false};
    alien::DrumSamplePointers noDrums{};
    double seconds48k = 0.0;
    for (const int rate : {48000, 44100, 88200, 96000}) {
        Song s;
        Region region; region.row = 0; region.source = 0; region.start = 0; region.length = ticksPerBar;
        check(s.song->timeline.place(region), "place a clip on track one");
        alien::PianoRollPattern notes; notes.loopSteps = 16; notes.add(60, 0, 16, 1);
        s.song->clips[0][0].pattern = notes;
        s.project->timeline = s.song->timeline;
        auto options = s.options;
        options.freezeTrack = 0;
        options.toTick = ticksPerBar;
        options.file.sampleRate = rate;
        const auto file = tempFile("alien-freeze-rate", ".wav");
        check(alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options), error.toRawUTF8());
        const auto frozen = readBack(file);
        file.deleteFile();
        check(frozen.rate == rate && frozen.bits == 32 && frozen.floating, "a freeze is a 32-bit float WAV at the chosen rate");
        const double seconds = static_cast<double>(frozen.frames) / rate;
        if (rate == 48000) seconds48k = seconds;
        check(std::abs(seconds - seconds48k) < 0.01, "a freeze lasts as long at every rate");
        check(frozen.samples.getMagnitude(0, 0, rate) > 0.01f, "the frozen notes are audible");
    }
}

// P0-04: stems are rendered at the chosen sample rate, as a Song export is, and so are their compressed copies.
static void stemRateTests() {
    Song s;
    const auto root = tempFile("alien-export-stem-rate", "");
    check(root.createDirectory().wasOk(), "create the stem rate test directory");
    juce::String error;
    std::atomic<bool> never{false};
    alien::DrumSamplePointers noDrums{};
    const auto ffmpeg = juce::SystemStats::getEnvironmentVariable("ALIEN_TEST_FFMPEG", {});
    if (ffmpeg.isEmpty()) std::cout << "MP3 and M4A stem rates skipped. Set ALIEN_TEST_FFMPEG to check them.\n";
    for (const int rate : {44100, 88200, 96000, 48000}) {
        auto options = s.options;
        options.stems = true;
        options.file.sampleRate = rate;
        options.delivery.oggCopy = true;
        if (ffmpeg.isNotEmpty()) {
            options.delivery.mp3Copy = options.delivery.aacCopy = true;
            options.delivery.ffmpeg = juce::File(ffmpeg);
        }
        const auto stems = root.getChildFile("Stems " + juce::String(rate));
        check(alien::exportArrangementWav(stems, *s.project, *s.song, noDrums, never, error, nullptr, options), error.toRawUTF8());
        const auto wavs = stems.findChildFiles(juce::File::findFiles, false, "*.wav");
        check(!wavs.isEmpty(), "stems were written");
        float loudest = 0.0f;
        for (const auto& file : wavs) {
            const auto stem = readBack(file), ogg = readBack(file.withFileExtension(".ogg"));
            check(stem.rate == rate && stem.bits == 24, "each stem is a 24-bit WAV at the chosen rate");
            check(stem.frames == 6 * rate, "three bars at 120 bpm are six seconds of the chosen rate");
            check(ogg.rate == rate && ogg.frames == stem.frames, "the Ogg copy has the stem's rate and length");
            loudest = std::max(loudest, stem.samples.getMagnitude(0, 0, static_cast<int>(stem.frames)));
            if (ffmpeg.isEmpty()) continue;
            for (const auto* extension : {".mp3", ".m4a"}) {
                const auto decoded = root.getChildFile("decoded.wav");
                decoded.deleteFile();
                juce::ChildProcess process;
                check(process.start(juce::StringArray{ffmpeg, "-nostdin", "-loglevel", "error", "-i",
                          file.withFileExtension(extension).getFullPathName(), decoded.getFullPathName()}, 0)
                      && process.waitForProcessToFinish(30000) && process.getExitCode() == 0, "the stem copy decodes");
                // MP3 halves 88.2 and 96 kHz; M4A keeps the stem's rate.
                const bool halved = juce::String(extension) == ".mp3" && rate > 48000;
                check(readBack(decoded).rate == (halved ? rate / 2 : rate), "the MP3 and M4A copies follow the stem's rate");
            }
        }
        check(loudest > 0.1f, "the pattern is in the stems");
        check(stems.getChildFile("README.txt").loadFileAsString().contains(alien::ExportFileSettings::rateName(rate) + ", 24-bit"),
              "the stem notes name the rate");
    }
    check(root.deleteRecursively(), "clean up stem rate exports");
}

static void rangeTests() {
    namespace er = alien::export_range;
    alien::timeline::Timeline t;
    t.lengthBars = 6;
    t.meterChanges = {{2, 3, 4}};   // bars 1-2 in 4/4 (3840 ticks), bars 3-6 in 3/4 (2880)
    check(t.length() == 19200 && er::songBars(t) == 6, "a six-bar song with a meter change");
    juce::String why;
    check(er::ticksOf(t, 1, 6, why) == std::make_pair<std::int64_t, std::int64_t>(0, 19200), "bars 1 to 6 are the whole song");
    check(er::ticksOf(t, 3, 4, why) == std::make_pair<std::int64_t, std::int64_t>(7680, 13440), "bars 3 to 4 are counted in 3/4");
    check(er::ticksOf(t, 2, 2, why) == std::make_pair<std::int64_t, std::int64_t>(3840, 7680), "a single bar");
    for (const auto& bad : {std::make_pair(0, 2), std::make_pair(4, 3), std::make_pair(1, 7)}) {
        why.clear();
        check(!er::ticksOf(t, bad.first, bad.second, why) && why.contains("1 to 6"), "bars outside the song, or out of order, are refused");
    }
    check(er::barsOf(t, 0, -1) == er::Bars{1, 6} && er::barsOf(t, 7680, 13440) == er::Bars{3, 4}
          && er::barsOf(t, 7780, 13340) == er::Bars{3, 4} && er::barsOf(t, 0, 999999) == er::Bars{1, 6},
          "a tick range is offered as the bars it covers");
}

int main() {
    settingsTests();
    rangeTests();
    ditherTests();
    meterRateTests();
    exportTests();
    stemRateTests();
    freezeRateTests();
    batchDeliveryTests();
    externalCodecTests();
    std::cout << "ExportFormatTests passed\n";
    return 0;
}
