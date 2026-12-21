#pragma once
// DJ-02: reads an audio file off the message thread, resamples it to the device rate and hands it to the module.
// The module's functions belong to one non-audio thread (the message thread, see DjModuleAbi.h), so the final
// hand-over happens there, never on the decoding thread.
#include "AudioImportFormats.h"
#include "DjAnalysis.h"
#include "DjModuleLoader.h"
#include <atomic>
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <memory>
#include <vector>

namespace alien::dj {

class DjTrackDecoder {
public:
    // Longest track the engine keeps in memory (it holds the whole track as floats).
    static constexpr double maxSeconds = 15.0 * 60.0;

    ~DjTrackDecoder() {
        *alive = false;
        cancel->store(true);
        pool.removeAllJobs(true, 10000);
    }

    // Message thread. `done(ok, message)` is called on the message thread unless the decoder is gone.
    void load(const ModuleLoader& module, int deck, const juce::File& file, double deviceRate,
              std::function<void(bool, juce::String)> done) {
        if (!module.loaded() || !(deviceRate > 0.0)) { done(false, "The DJ module is not running or the audio device is not ready."); return; }
        const auto api = module.api();
        void* instance = module.instance();
        auto token = alive;
        auto stop = cancel;
        pool.addJob([=] {
            auto result = std::make_shared<Decoded>();
            result->message = decode(file, deviceRate, *result);
            if (result->message.isEmpty())
                result->analysis = analyseTrack(result->left.data(), result->right.data(), result->left.size(), deviceRate, *stop);
            juce::MessageManager::callAsync([=] {
                if (!*token) return;
                if (result->message.isNotEmpty()) { done(false, result->message); return; }
                const auto title = file.getFileNameWithoutExtension().toStdString();
                const bool ok = api.loadTrack(instance, deck, result->left.data(), result->right.data(),
                                              static_cast<std::int64_t>(result->left.size()), deviceRate, title.c_str()) == 1;
                if (ok) {
                    // The module plays to the grid and key it is given; a track without them just has no sync.
                    const auto& a = result->analysis;
                    const auto send = [&](int type, double value) { const AlienDjCommand c{type, deck, value}; api.command(instance, &c); };
                    if (a.hasGrid) { send(ALIEN_DJ_CMD_GRID_BPM, a.bpm); send(ALIEN_DJ_CMD_GRID_FIRST_BEAT, a.firstBeatFrames); }
                    if (a.key >= 0) send(ALIEN_DJ_CMD_KEY, a.key);
                }
                done(ok, ok ? juce::String() : juce::String("The DJ module could not load this track."));
            });
        });
    }

    static constexpr const char* sampleTooLong = "Sampler pads take sounds up to a minute. This one is longer.";

    // Message thread. The same, into a sampler pad (no analysis; up to a minute).
    void loadSample(const ModuleLoader& module, int pad, const juce::File& file, double deviceRate,
                    std::function<void(bool, juce::String)> done) {
        if (!module.loaded() || !(deviceRate > 0.0)) { done(false, "The DJ module is not running or the audio device is not ready."); return; }
        const auto api = module.api();
        void* instance = module.instance();
        auto token = alive;
        pool.addJob([=] {
            auto result = std::make_shared<Decoded>();
            result->message = decode(file, deviceRate, *result);
            // Past the decks' own limit the decoder words it for a deck.
            if (result->message == deckTooLong || (result->message.isEmpty() && static_cast<double>(result->left.size()) > 60.0 * deviceRate))
                result->message = sampleTooLong;
            juce::MessageManager::callAsync([=] {
                if (!*token) return;
                if (result->message.isNotEmpty()) { done(false, result->message); return; }
                const bool ok = api.loadSample(instance, pad, result->left.data(), result->right.data(),
                    static_cast<std::int64_t>(result->left.size()), deviceRate, file.getFileNameWithoutExtension().toRawUTF8()) == 1;
                done(ok, ok ? juce::String() : juce::String("The DJ module could not load this sample."));
            });
        });
    }

private:
    static constexpr const char* deckTooLong = "DJ decks load tracks up to 15 minutes. This one is longer.";
    struct Decoded { std::vector<float> left, right; juce::String message; TrackAnalysis analysis; };

    static juce::String decode(const juce::File& file, double deviceRate, Decoded& out) {
        juce::AudioFormatManager formats;
        audio_import::registerFormats(formats);
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (!reader || reader->sampleRate <= 0.0 || reader->numChannels < 1) return audio_import::decodeFailureMessage(file);
        const double seconds = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
        if (reader->lengthInSamples <= 0) return "This file has no audio.";
        if (seconds > maxSeconds) return deckTooLong;
        const auto frames = static_cast<std::size_t>(reader->lengthInSamples);
        std::vector<float> left(frames), right(frames);
        constexpr int block = 1 << 16;
        for (std::size_t at = 0; at < frames;) {
            const int n = static_cast<int>(std::min<std::size_t>(block, frames - at));
            float* channels[2] = {left.data() + at, reader->numChannels > 1 ? right.data() + at : left.data() + at};
            if (!reader->read(channels, reader->numChannels > 1 ? 2 : 1, static_cast<juce::int64>(at), n)) return audio_import::decodeFailureMessage(file);
            at += static_cast<std::size_t>(n);
        }
        if (reader->numChannels < 2) right = left;
        if (std::abs(reader->sampleRate - deviceRate) > 0.5) {
            const auto outFrames = static_cast<std::size_t>(std::ceil(static_cast<double>(frames) * deviceRate / reader->sampleRate));
            const double ratio = reader->sampleRate / deviceRate;
            std::vector<float> l2(outFrames), r2(outFrames);
            juce::LagrangeInterpolator a, b;
            a.process(ratio, left.data(), l2.data(), static_cast<int>(outFrames));
            b.process(ratio, right.data(), r2.data(), static_cast<int>(outFrames));
            left = std::move(l2); right = std::move(r2);
        }
        out.left = std::move(left);
        out.right = std::move(right);
        return {};
    }

    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    std::shared_ptr<std::atomic<bool>> cancel = std::make_shared<std::atomic<bool>>(false);
    juce::ThreadPool pool{1};
};

}  // namespace alien::dj
