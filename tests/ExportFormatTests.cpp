// P0-04: a Song export's file format, bit depth and dither (WAV, FLAC or AIFF; 16, 24 or 32-bit float; TPDF dither).
#include "WavExport.h"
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
          && ExportFileSettings{ExportFormat::aiff, 24, false}.describe() == "48 kHz, 24-bit AIFF",
          "settings describe themselves for the export dialog and status");
    check(juce::String(ExportFileSettings{ExportFormat::flac, 16, false}.extension()) == ".flac"
          && juce::String(ExportFileSettings{ExportFormat::aiff, 16, false}.extension()) == ".aiff"
          && juce::String(plain.extension()) == ".wav", "each format has its file extension");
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

    // A combination the format cannot hold is refused before anything is written.
    {
        auto options = s.options; options.file = ExportFileSettings{ExportFormat::flac, 32, false};
        const auto file = tempFile("alien-export-refused", ".flac");
        error.clear();
        check(!alien::exportArrangementWav(file, *s.project, *s.song, noDrums, never, error, nullptr, options) && error.isNotEmpty(),
              "32-bit float FLAC is refused with a message");
        check(!file.exists(), "a refused export writes no file");
    }
    referenceFile.deleteFile();
}

int main() {
    settingsTests();
    ditherTests();
    exportTests();
    std::cout << "ExportFormatTests passed\n";
    return 0;
}
