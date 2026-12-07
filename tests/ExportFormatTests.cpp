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
    referenceFile.deleteFile();
}

int main() {
    settingsTests();
    ditherTests();
    meterRateTests();
    exportTests();
    std::cout << "ExportFormatTests passed\n";
    return 0;
}
