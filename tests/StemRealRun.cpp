// PARITY-35: separates one audio file with the downloaded model, without the app.
//   AlienStemRun <model folder> <audio file> <output folder>
//   AlienStemRun --report <audio file> <stems folder>
// It prints each stem's level and how close the four summed are to the source, resampled to 44.1 kHz.
#include "OnnxStemExport.h"
#include <iostream>

namespace {
struct ConsoleLogger final : juce::Logger {
    void logMessage(const juce::String& message) override { std::cout << message << std::endl; }
};

juce::AudioBuffer<float> readAll(const juce::File& file, double& rate) {
    juce::AudioFormatManager formats;
    alien::audio_import::registerFormats(formats);
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (!reader) return {};
    rate = reader->sampleRate;
    juce::AudioBuffer<float> audio(2, static_cast<int>(reader->lengthInSamples));
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
    if (reader->numChannels == 1) audio.copyFrom(1, 0, audio, 0, 0, audio.getNumSamples());
    return audio;
}

double energy(const juce::AudioBuffer<float>& audio) {
    double sum = 0.0;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int i = 0; i < audio.getNumSamples(); ++i) sum += juce::square(static_cast<double>(audio.getSample(c, i)));
    return sum;
}

void report(const juce::File& source, const juce::File& stems) {
    double rate = 0.0;
    auto mix = readAll(source, rate);
    juce::AudioBuffer<float> total;
    for (const auto* name : alien::stem_separation::stemFileNames) {
        double stemRate = 0.0;
        const auto stem = readAll(stems.getChildFile(name), stemRate);
        const auto values = 2.0 * std::max(1, stem.getNumSamples());
        std::cout << name << " " << juce::Decibels::gainToDecibels(std::sqrt(energy(stem) / values), -200.0) << " dBFS rms, peak "
                  << stem.getMagnitude(0, stem.getNumSamples()) << std::endl;
        if (total.getNumSamples() == 0) total.makeCopyOf(stem);
        else for (int c = 0; c < 2; ++c) total.addFrom(c, 0, stem, c, 0, std::min(total.getNumSamples(), stem.getNumSamples()));
    }
    if (mix.getNumSamples() == 0) return;
    if (rate != 44100.0) {
        const alien::stem_separation::Resampler resampler(static_cast<long long>(rate), 44100, 64, 0.95, 14.77);
        juce::AudioBuffer<float> resampled(2, static_cast<int>(resampler.outputLength(static_cast<std::size_t>(mix.getNumSamples()))));
        for (int c = 0; c < 2; ++c)
            resampler.render([&](std::size_t i) { return mix.getSample(c, static_cast<int>(i)); }, static_cast<std::size_t>(mix.getNumSamples()),
                             0, static_cast<std::size_t>(resampled.getNumSamples()), resampled.getWritePointer(c));
        std::cout << "source " << rate << " Hz" << std::endl;
        mix = std::move(resampled);
    }
    const double level = energy(mix);
    for (int c = 0; c < 2; ++c) total.addFrom(c, 0, mix, c, 0, std::min(total.getNumSamples(), mix.getNumSamples()), -1.0f);
    std::cout << "the four stems summed are " << 10.0 * std::log10(level / std::max(energy(total), 1.0e-30)) << " dB from the source" << std::endl;
}
}

int main(int argc, char** argv) {
    if (argc == 4 && juce::String(argv[1]) == "--report") {
        const auto here = juce::File::getCurrentWorkingDirectory();
        report(here.getChildFile(argv[2]), here.getChildFile(argv[3]));
        return 0;
    }
    if (argc != 4) {
        std::cerr << "usage: AlienStemRun <model folder> <audio file> <output folder>\n";
        return 2;
    }
    ConsoleLogger logger;
    juce::Logger::setCurrentLogger(&logger);
    const auto folder = juce::File::getCurrentWorkingDirectory();
    const std::atomic<bool> cancelled{false};
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto result = alien::stem_separation::separateWithModel(
        folder.getChildFile(argv[2]), folder.getChildFile(argv[1]), folder.getChildFile(argv[3]), cancelled, {},
        [](double done) { std::cout << "progress " << juce::roundToInt(done * 100.0) << "%" << std::endl; });
    juce::Logger::setCurrentLogger(nullptr);
    if (result.error.isNotEmpty() || result.cancelled) {
        std::cerr << result.error << "\n";
        return 1;
    }
    report(folder.getChildFile(argv[2]), result.directory);
    std::cout << result.directory.getFullPathName() << "\nseconds " << (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0 << "\n";
    return 0;
}
