#include "AudioGrooveExtract.h"
#include "PianoRollGroove.h"
#include <cstdlib>
#include <iostream>
#include <random>

static void require(bool ok, const std::string& message) {
    if (!ok) { std::cerr << "FAIL: " << message << "\n"; std::exit(1); }
}

namespace {
using Audio = std::vector<float>;
const double rate = 44100.0;
const double bpm = 120.0;

Audio silence(double seconds) { return Audio(static_cast<std::size_t>(seconds * rate), 0.f); }

void hit(Audio& audio, double second, float level, double frequency, double decay, std::mt19937& random) {
    std::uniform_real_distribution<float> noise(-1.f, 1.f);
    const auto start = static_cast<std::size_t>(second * rate);
    const auto length = static_cast<std::size_t>(decay * 5 * rate);
    for (std::size_t n = 0; n < length && start + n < audio.size(); ++n) {
        const double t = static_cast<double>(n) / rate;
        const auto envelope = static_cast<float>(std::exp(-t / decay));
        const auto tone = static_cast<float>(std::sin(2 * juce::MathConstants<double>::pi * frequency * t));
        audio[start + n] += level * envelope * (tone * .7f + noise(random) * .3f);
    }
}

// Straight and swung sixteenth hits over several bars (enough for tempo detect).
Audio grooveLoop(int lateTicks, float softLevel, std::mt19937& random) {
    auto audio = silence(16.0);
    const double sixteenth = 60.0 / bpm / 4.0;
    const double lateSeconds = lateTicks * (60.0 / (bpm * 960.0));
    for (int step = 0; step * sixteenth < 16.0; ++step) {
        const bool odd = step % 2 == 1;
        const double at = step * sixteenth + (odd ? lateSeconds : 0.0);
        hit(audio, at, odd ? softLevel : .85f, odd ? 7000.0 : 80.0, odd ? .012 : .05, random);
    }
    return audio;
}
} // namespace

int main() {
    std::mt19937 random(9);

    {
        const auto audio = grooveLoop(60, .35f, random);
        const auto extracted = alien::groove::extractFromAudio(audio.data(), audio.size(), rate, bpm);
        require(extracted.value.has_value() && extracted.error.isEmpty(), "a swung loop extracts a groove");
        require(std::abs(extracted.value->bpm - bpm) < 0.6, "the extract keeps the hinted tempo");
        require(extracted.value->groove.grid[1].timingTicks > 20 && extracted.value->groove.grid[1].timingTicks < 100,
                "odd sixteenths are late");
        require(extracted.value->groove.grid[0].timingTicks > -20 && extracted.value->groove.grid[0].timingTicks < 20,
                "downbeats stay near the grid");
        require(extracted.value->groove.grid[1].velocityDelta < 0.0, "softer odd hits become a negative velocity accent");
        alien::PianoRollPattern pattern; pattern.loopSteps = 16;
        pattern.add(60, 0.0, 1.0, 0.8f); pattern.add(62, 1.0, 1.0, 0.8f);
        const auto committed = alien::groove::apply(pattern, extracted.value->groove, {100, 100, 0, 100, 1});
        require(committed && committed->notes[1].startStep > 1.0, "Commit from an audio groove delays the odd sixteenth");
        const auto live = alien::groove::toClipGroove(extracted.value->groove, {100, 100, 0, 100, 1});
        require(std::abs(live.shape(pattern.notes[1], 16).startStep - committed->notes[1].startStep) < 1e-9,
                "live play matches Commit for an audio-extracted groove");
        std::cout << "swung loop: BPM " << extracted.value->bpm
                  << ", cell1 timing " << extracted.value->groove.grid[1].timingTicks
                  << ", velocity " << extracted.value->groove.grid[1].velocityDelta << "\n";
    }

    {
        const auto audio = grooveLoop(45, .4f, random);
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getChildFile("alien-audio-groove-" + juce::String(juce::Time::currentTimeMillis()));
        require(folder.createDirectory().wasOk(), "audio groove fixture folder");
        const auto file = folder.getChildFile("swing.wav");
        juce::AudioBuffer<float> buf(1, static_cast<int>(audio.size()));
        std::copy(audio.begin(), audio.end(), buf.getWritePointer(0));
        {
            juce::WavAudioFormat fmt;
            std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
            require(stream != nullptr, "wav output stream");
            auto opts = juce::AudioFormatWriterOptions().withSampleRate(rate).withNumChannels(1).withBitsPerSample(16);
            auto writer = fmt.createWriterFor(stream, opts);
            require(writer && writer->writeFromAudioSampleBuffer(buf, 0, buf.getNumSamples()), "write swing.wav");
        }
        const auto fromFile = alien::groove::extractFromFile(file, bpm);
        require(fromFile.value && fromFile.value->groove.grid[1].timingTicks > 10, "extractFromFile reads the fixture WAV");
        auto clip = std::make_shared<alien::SessionAudioClip>();
        clip->sampleRate = rate; clip->channels = 1; clip->frames = audio.size();
        clip->left = audio; clip->buildWaveform();
        alien::clip_tempo::analyse(*clip);
        const auto fromClip = alien::groove::extractFromClip(*clip);
        require(fromClip.value && fromClip.value->groove.grid[1].timingTicks > 10, "extractFromClip on a SessionAudioClip");
        // The same audio streamed from disk (WARP-04 clips), mono and stereo.
        struct Disk final : alien::DiskAudioFile {
            Disk(const Audio& a, int channelCount, bool works) : DiskAudioFile(rate, channelCount, static_cast<std::int64_t>(a.size())), data(a), good(works) {}
            struct Reader final : alien::DiskAudioReader {
                explicit Reader(const Disk& d) : disk(d) {}
                bool read(std::int64_t start, float* left, float* right, int count) override {
                    if (!disk.good || start < 0 || start + count > disk.frames || (right != nullptr) != (disk.channels == 2)) return false;
                    std::copy_n(disk.data.begin() + start, count, left);
                    if (right != nullptr) std::copy_n(disk.data.begin() + start, count, right);
                    return true;
                }
                const Disk& disk;
            };
            std::unique_ptr<alien::DiskAudioReader> open() const override { return std::make_unique<Reader>(*this); }
            const Audio& data; const bool good;
        };
        const auto fromDisk = [&](int channels, bool good) {
            alien::SessionAudioClip streamed;
            streamed.sampleRate = rate; streamed.channels = channels; streamed.frames = audio.size();
            streamed.streamSource = std::make_shared<Disk>(audio, channels, good);
            return alien::groove::extractFromClip(streamed, bpm);
        };
        const auto inMemory = [&] { alien::SessionAudioClip c; c.sampleRate = rate; c.channels = 1; c.frames = audio.size(); c.left = audio; c.buildWaveform(); return alien::groove::extractFromClip(c, bpm); }();
        require(inMemory.value.has_value(), "the clip in memory gives a groove: " + inMemory.error.toStdString());
        for (const int channels : {1, 2}) {
            const auto streamed = fromDisk(channels, true);
            require(streamed.value.has_value(), "a streamed clip gives a groove: " + streamed.error.toStdString());
            for (std::size_t i = 0; i < 16; ++i)
                require(streamed.value->groove.grid[i].timingTicks == inMemory.value->groove.grid[i].timingTicks, "the same groove as the clip in memory");
        }
        const auto unreadable = fromDisk(2, false);
        require(!unreadable.value && unreadable.error.contains("could not be read"), "a file that cannot be read says so");
        folder.deleteRecursively();
        std::cout << "fixture WAV and Session clip extract OK\n";
    }

    const auto refuse = [&](const Audio& audio, const char* label) {
        const auto result = alien::groove::extractFromAudio(audio.data(), audio.size(), rate);
        require(!result.value && result.error.isNotEmpty(), std::string(label) + " should refuse");
        std::cout << label << ": " << result.error << "\n";
    };
    refuse(silence(10.0), "silence");
    {
        auto tone = silence(10.0);
        for (std::size_t n = 0; n < tone.size(); ++n)
            tone[n] = .4f * static_cast<float>(std::sin(2 * juce::MathConstants<double>::pi * 110.0 * static_cast<double>(n) / rate));
        refuse(tone, "a steady tone");
    }
    {
        auto one = silence(10.0);
        hit(one, 0.2, .9f, 80.0, .5, random);
        refuse(one, "one long hit");
    }
    {
        std::uniform_real_distribution<float> noise(-1.f, 1.f);
        auto noiseAudio = silence(10.0);
        for (auto& s : noiseAudio) s = noise(random) * .4f;
        refuse(noiseAudio, "white noise");
    }
    {
        auto shortLoop = silence(2.0);
        const double sixteenth = 60.0 / bpm / 4.0;
        for (int step = 0; step * sixteenth < 2.0; ++step) hit(shortLoop, step * sixteenth, .8f, 100.0, .03, random);
        refuse(shortLoop, "audio under three seconds");
    }
    require(!alien::groove::extractFromAudio(nullptr, 0, rate).value, "no samples finds nothing");
    {
        std::atomic<bool> stopped{true};
        const auto audio = grooveLoop(0, .8f, random);
        require(!alien::groove::extractFromAudio(audio.data(), audio.size(), rate, bpm, &stopped).value,
                "a cancelled extract finds nothing");
    }

    std::cout << "AudioGrooveExtractTests passed\n";
    return 0;
}
