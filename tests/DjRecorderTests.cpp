// DJ-07: what the recorder is fed is what the WAV holds; nothing is taken after stop; a rate change ends the take.
#include "DjRecorder.h"
#include <cmath>
#include <iostream>
#include <juce_audio_formats/juce_audio_formats.h>
#include <vector>

static int failures = 0;
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }

int main() {
    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AlienDjRecorderTests-" + juce::Uuid().toString());
    check(dir.createDirectory().wasOk(), "temp folder");
    const auto recovery = dir.getChildFile("recovery");
    std::vector<float> l(512, 0.25f), r(512, -0.5f);

    {
        alien::dj::DjRecorder rec;
        juce::String error;
        const auto file = dir.getChildFile("set.wav");
        rec.process(l.data(), r.data(), 512, 48000.0);   // nothing is recording: ignored
        check(!rec.recording() && rec.seconds() == 0.0, "idle");
        check(rec.start(file, 48000.0, error, recovery), "start");
        check(!rec.start(dir.getChildFile("other.wav"), 48000.0, error, recovery), "one take at a time");
        for (int i = 0; i < 10; ++i) rec.process(l.data(), r.data(), 512, 48000.0);
        check(std::abs(rec.seconds() - 5120.0 / 48000.0) < 1e-9, "elapsed time");
        const auto result = rec.stop();
        rec.process(l.data(), r.data(), 512, 48000.0);
        check(result.error.isEmpty() && result.file == file && result.writtenFrames == 5120, "take published");

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
        check(reader != nullptr && reader->lengthInSamples == 5120 && reader->numChannels == 2 && reader->sampleRate == 48000.0, "wav format");
        if (reader) {
            juce::AudioBuffer<float> read(2, 5120);
            reader->read(&read, 0, 5120, 0, true, true);
            check(std::abs(read.getSample(0, 100) - 0.25f) < 1e-4f && std::abs(read.getSample(1, 5000) + 0.5f) < 1e-4f, "samples");
        }
    }
    {
        alien::dj::DjRecorder rec;
        juce::String error;
        check(rec.start(dir.getChildFile("rate.wav"), 48000.0, error, recovery), "start again");
        rec.process(l.data(), r.data(), 512, 48000.0);
        rec.process(l.data(), r.data(), 512, 44100.0);
        rec.process(l.data(), r.data(), 512, 48000.0);
        check(rec.ended(), "a rate change ends the take");
        check(rec.stop().writtenFrames == 512, "only the audio before the change");
    }
    dir.deleteRecursively();
    if (failures == 0) std::cout << "DjRecorderTests passed\n";
    return failures == 0 ? 0 : 1;
}
