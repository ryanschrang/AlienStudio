#pragma once
#include "StemFileExport.h"
#include "StemImportPlan.h"
#include "StemModelStore.h"
#include "StemSeparation.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>

inline void requireStem(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

// A stand-in for the model: every stem's mask is a real number, its weight, so each stem comes out as the mix times it.
inline alien::stem_separation::Infer weightedModel(std::array<float, 4> weights) {
    return [weights](const std::vector<float>& mel, const std::vector<float>& spectrum, std::vector<float>& masks) {
        using namespace alien::stem_separation;
        if (mel.size() != melValues || spectrum.size() != spectrumValues) return false;
        masks.assign(maskValues, 0.0f);
        const auto plane = static_cast<std::ptrdiff_t>(chunkFrames * spectrumBins);
        for (std::size_t stem = 0; stem < stemCount; ++stem)
            std::fill_n(masks.begin() + static_cast<std::ptrdiff_t>(stem * channelCount) * plane, channelCount * plane, weights[stem]);
        return true;
    };
}

struct StemCollector {
    std::array<std::array<std::vector<float>, 2>, 4> audio;
    alien::stem_separation::Write writer() {
        return [this](alien::stem_separation::Stem stem, const float* left, const float* right, std::size_t count) {
            auto& out = audio[static_cast<std::size_t>(stem)];
            out[0].insert(out[0].end(), left, left + count);
            out[1].insert(out[1].end(), right, right + count);
            return true;
        };
    }
};

inline void stemPipelineTests() {
    using namespace alien::stem_separation;
    const std::array<float, 4> weights{0.1f, 0.2f, 0.3f, 0.4f};
    juce::Random random(35);
    // A short song (one chunk, no extension) and one long enough to be mirrored at both ends and cross-faded.
    for (const std::size_t frames : {std::size_t{30000}, 2 * chunkSamples + 12345}) {
        std::array<std::vector<float>, 2> mix;
        for (auto& channel : mix) {
            channel.resize(frames);
            for (auto& sample : channel) sample = random.nextFloat() - 0.5f;
        }
        std::size_t expectedStart = 0;
        const auto read = [&](std::size_t start, std::size_t count, float* left, float* right) {
            requireStem(start == expectedStart && start + count <= frames, "the source is read once, front to back");
            expectedStart += count;
            std::copy_n(mix[0].data() + start, count, left);
            std::copy_n(mix[1].data() + start, count, right);
            return true;
        };
        StemCollector stems;
        double progress = 0.0;
        const auto result = separate(frames, read, weightedModel(weights), stems.writer(), {}, [&](double p) { progress = p; });
        requireStem(result && result.framesWritten == frames && progress == 1.0, "every frame is separated and progress ends at 1");
        for (std::size_t stem = 0; stem < stemCount; ++stem)
            for (std::size_t channel = 0; channel < 2; ++channel) {
                requireStem(stems.audio[stem][channel].size() == frames, "each stem is as long as the source");
                float worst = 0.0f;
                for (std::size_t i = 0; i < frames; ++i)
                    worst = std::max(worst, std::abs(stems.audio[stem][channel][i] - weights[stem] * mix[channel][i]));
                requireStem(worst < 1.0e-4f, "each stem is its mask of the mix, from the first sample to the last, across the chunk joins");
            }
    }
    requireStem(layoutFor(44100).chunks == 1 && layoutFor(44100).padding == 0, "a short song is one chunk");
    requireStem(layoutFor(3 * chunkSamples).padding == chunkStep && layoutFor(3 * chunkSamples).chunks == 7, "a long song is extended at both ends");

    {   // The masks are complex and laid out [real, imaginary][stem][channel]: an imaginary 1 turns a phase, on one channel only.
        const std::size_t length = 44100;
        std::vector<float> tone(length);
        for (std::size_t i = 0; i < length; ++i) tone[i] = 0.4f * std::cos(juce::MathConstants<float>::twoPi * 64.0f * static_cast<float>(i) / 2048.0f);
        const auto turn = [](const std::vector<float>&, const std::vector<float>&, std::vector<float>& masks) {
            masks.assign(maskValues, 0.0f);
            const auto plane = static_cast<std::ptrdiff_t>(chunkFrames * spectrumBins);
            const std::size_t bassRight = 1 * channelCount + 1;
            std::fill_n(masks.begin() + static_cast<std::ptrdiff_t>(stemCount * channelCount + bassRight) * plane, plane, 1.0f);
            return true;
        };
        const auto source = [&](std::size_t start, std::size_t count, float* left, float* right) {
            std::copy_n(tone.data() + start, count, left);
            std::copy_n(tone.data() + start, count, right);
            return true;
        };
        StemCollector separated;
        requireStem(static_cast<bool>(separate(length, source, turn, separated.writer())), "separate a tone");
        for (std::size_t i = 4096; i < length - 4096; ++i) {
            const float quarter = -0.4f * std::sin(juce::MathConstants<float>::twoPi * 64.0f * static_cast<float>(i) / 2048.0f);
            requireStem(std::abs(separated.audio[1][1][i] - quarter) < 2.0e-3f, "the bass stem's right channel takes the imaginary mask");
            requireStem(std::abs(separated.audio[1][0][i]) < 1.0e-5f && std::abs(separated.audio[0][1][i]) < 1.0e-5f, "and nothing else does");
        }
    }

    {   // The model takes [left real, left imaginary, right real, right imaginary]: audio on the right only fills planes 2 and 3.
        bool ordered = false;
        const auto look = [&](const std::vector<float>&, const std::vector<float>& spectrum, std::vector<float>& masks) {
            std::array<float, 4> loudest{};
            const std::size_t plane = chunkFrames * spectrumBins;
            for (std::size_t p = 0; p < 4; ++p)
                for (std::size_t i = 0; i < plane; ++i) loudest[p] = std::max(loudest[p], std::abs(spectrum[p * plane + i]));
            ordered = loudest[0] == 0.0f && loudest[1] == 0.0f && loudest[2] > 1.0f && loudest[3] > 1.0f;
            masks.assign(maskValues, 0.0f);
            return true;
        };
        const auto rightOnly = [](std::size_t start, std::size_t count, float* left, float* right) {
            for (std::size_t i = 0; i < count; ++i) {
                left[i] = 0.0f;
                right[i] = 0.5f * std::sin(0.031f * static_cast<float>(start + i));
            }
            return true;
        };
        StemCollector ignored;
        requireStem(separate(44100, rightOnly, look, ignored.writer()) && ordered, "the spectrum is in the model's plane order");
    }

    {   // The resampler: a tone keeps its pitch, level and time.
        const Resampler down(44100, 24000, 6, 0.99);
        std::vector<float> in(44100), out;
        for (std::size_t i = 0; i < in.size(); ++i) in[i] = std::sin(juce::MathConstants<float>::twoPi * 440.0f * static_cast<float>(i) / 44100.0f);
        down.process(in, out);
        requireStem(out.size() == 24000, "one second stays one second");
        for (std::size_t i = 100; i < out.size() - 100; ++i)
            requireStem(std::abs(out[i] - std::sin(juce::MathConstants<float>::twoPi * 440.0f * static_cast<float>(i) / 24000.0f)) < 5.0e-3f,
                        "a resampled tone is the same tone");
    }

    {   // The encoder's spectrogram: silence sits at the floor, and a tone lights the band at its pitch.
        const MelSpectrogram mel;
        std::vector<float> mono(8 * encoderRate, 0.0f), bands;
        mel.apply(mono, bands);
        requireStem(bands.size() == melValues && bands[1000] < -2.0f, "silence is near the floor");
        for (std::size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * std::sin(juce::MathConstants<float>::twoPi * 1000.0f * static_cast<float>(i) / encoderRate);
        mel.apply(mono, bands);
        const auto row = bands.begin() + 400 * melBands;
        const auto loudest = static_cast<std::size_t>(std::max_element(row, row + melBands) - row);
        requireStem(loudest >= 35 && loudest <= 39, "1 kHz is in the mel band for 1 kHz");
    }

    const std::size_t frames = 2 * chunkSamples;
    const auto silence = [](std::size_t, std::size_t count, float* left, float* right) {
        std::fill_n(left, count, 0.0f);
        std::fill_n(right, count, 0.0f);
        return true;
    };
    int runs = 0;
    const auto counting = [&](const std::vector<float>& m, const std::vector<float>& x, std::vector<float>& y) {
        ++runs;
        return weightedModel(weights)(m, x, y);
    };
    StemCollector partial;
    const auto cancelled = separate(frames, silence, counting, partial.writer(), [&] { return runs > 0; });
    requireStem(cancelled.status == Status::cancelled && runs == 1, "cancelling stops during the first chunk's output");
    requireStem(separate(100, silence, [](const std::vector<float>&, const std::vector<float>&, std::vector<float>&) { return false; },
                         partial.writer()).status == Status::inferenceFailed, "a model failure is reported");
    requireStem(separate(100, [](std::size_t, std::size_t, float*, float*) { return false; }, weightedModel(weights), partial.writer()).status
                    == Status::readFailed, "a read failure is reported");
    requireStem(separate(100, silence, weightedModel(weights), [](Stem, const float*, const float*, std::size_t) { return false; }).status
                    == Status::writeFailed, "a write failure is reported");
    requireStem(separate(0, silence, weightedModel(weights), partial.writer()).status == Status::invalidInput, "no audio is refused");
}

inline void stemWriteWav(const juce::File& file, const std::vector<float>& left, double rate, int channels) {
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
        .withNumChannels(channels).withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    const float* data[]{left.data(), left.data()};
    requireStem(writer && writer->writeFromFloatArrays(data, channels, static_cast<int>(left.size())), "write a source file");
}

inline std::array<std::vector<float>, 2> stemReadWav(const juce::File& file) {
    std::unique_ptr<juce::AudioFormatReader> reader(juce::WavAudioFormat().createReaderFor(file.createInputStream().release(), true));
    requireStem(reader && reader->numChannels == 2 && reader->sampleRate == 44100.0, "a stem is 44.1 kHz stereo");
    std::array<std::vector<float>, 2> audio;
    for (auto& channel : audio) channel.resize(static_cast<std::size_t>(reader->lengthInSamples));
    float* data[]{audio[0].data(), audio[1].data()};
    requireStem(reader->read(data, 2, 0, static_cast<int>(reader->lengthInSamples)), "read a stem");
    return audio;
}

inline void stemExportTests() {
    using namespace alien::stem_separation;
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStemExport", "", false);
    requireStem(temp.createDirectory().wasOk(), "create the export folder");
    const auto model = weightedModel({1.0f, 0.0f, 0.0f, 0.0f});   // everything is drums
    const auto peakOf = [](const std::vector<float>& audio) {
        return static_cast<std::size_t>(std::max_element(audio.begin(), audio.end()) - audio.begin());
    };
    struct Case { double rate; int channels; std::size_t frames, impulse; };
    for (const auto& c : {Case{44100.0, 2, 20000, 7000}, Case{48000.0, 1, 96000, 48000}, Case{96000.0, 2, 96000, 24000},
                          Case{22050.0, 1, 22050, 11025}}) {
        const auto source = temp.getChildFile("Source " + juce::String(c.rate) + ".wav");
        std::vector<float> signal(c.frames, 0.0f);
        signal[c.impulse] = 0.8f;
        stemWriteWav(source, signal, c.rate, c.channels);
        const auto done = exportFiles(source, temp, model, {});
        requireStem(done.error.isEmpty() && done.directory.isDirectory(), "any sample rate and mono separate");
        const auto drums = stemReadWav(done.directory.getChildFile("Drums.wav"));
        const double ratio = 44100.0 / c.rate;
        requireStem(std::abs(static_cast<double>(drums[0].size()) - static_cast<double>(c.frames) * ratio) <= 1.0,
                    "the stems last as long as the source");
        requireStem(std::abs(static_cast<double>(peakOf(drums[0])) - static_cast<double>(c.impulse) * ratio) <= 1.0,
                    "a click stays where it was, so the stems line up with the source");
        requireStem(drums[0] == drums[1], "a mono source is heard on both channels");
        for (const auto* name : stemFileNames) requireStem(done.directory.getChildFile(name).existsAsFile(), "all four files are written");
        done.directory.deleteRecursively();
        source.deleteFile();
    }

    const auto ramp = temp.getChildFile("Ramp.wav");
    std::vector<float> signal(44100);
    for (std::size_t i = 0; i < signal.size(); ++i) signal[i] = static_cast<float>(i) / 88200.0f;
    stemWriteWav(ramp, signal, 44100.0, 1);
    const auto part = exportFiles(ramp, temp, model, {}, FrameRange{10000, 20000});
    requireStem(part.error.isEmpty(), "a selected range separates");
    const auto drums = stemReadWav(part.directory.getChildFile("Drums.wav"));
    requireStem(drums[0].size() == 20000 && std::abs(drums[0][5000] - signal[15000]) < 1.0e-3f, "the stems hold the selected frames only");
    part.directory.deleteRecursively();
    for (const auto& bad : {FrameRange{-1, 5}, FrameRange{10, 0}, FrameRange{44000, 101}})
        requireStem(exportFiles(ramp, temp, model, {}, bad).error.containsIgnoreCase("outside"), "a range outside the file is refused");
    const auto stopped = exportFiles(ramp, temp, model, [] { return true; });
    requireStem(stopped.cancelled && stopped.directory == juce::File{}, "a cancelled export says so");
    requireStem(temp.getNumberOfChildFiles(juce::File::findDirectories) == 0, "cancelled and refused exports leave no folder");
    requireStem(exportFiles(temp.getChildFile("missing.wav"), temp, model, {}).error.isNotEmpty(), "a missing file is refused");
    temp.deleteRecursively();
}

inline void stemModelStoreTests() {
    namespace model = alien::stem_separation::model;
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStemModel", "", false);
    const std::array<juce::String, 4> contents{"drums model", "bass model", "other model", "vocals model"};
    std::array<std::string, 4> hashes;
    for (std::size_t i = 0; i < 4; ++i)
        hashes[i] = juce::SHA256(contents[i].toRawUTF8(), contents[i].getNumBytesAsUTF8()).toHexString().toStdString();
    const auto size = [&](std::size_t i) { return static_cast<juce::int64>(contents[i].getNumBytesAsUTF8()); };
    const model::Files set{{{"d.onnx", size(0), hashes[0].c_str()}, {"b.onnx", size(1), hashes[1].c_str()},
                            {"o.onnx", size(2), hashes[2].c_str()}, {"v.onnx", size(3), hashes[3].c_str()}}};
    std::map<juce::String, juce::String> server{{"d.onnx", contents[0]}, {"b.onnx", contents[1]}, {"o.onnx", contents[2]}, {"v.onnx", contents[3]}};
    int requests = 0;
    juce::int64 lastOffset = -1, cut = -1;   // `cut`: the connection drops after this many bytes
    const model::Open open = [&](const juce::String& name, juce::int64 offset) -> std::unique_ptr<juce::InputStream> {
        ++requests;
        lastOffset = offset;
        const auto found = server.find(name);
        if (found == server.end()) return nullptr;
        const auto* bytes = found->second.toRawUTF8();
        auto length = static_cast<juce::int64>(found->second.getNumBytesAsUTF8());
        if (cut >= 0) length = std::min(length, cut);
        return std::make_unique<juce::MemoryInputStream>(bytes + offset, static_cast<size_t>(std::max<juce::int64>(0, length - offset)), true);
    };
    requireStem(!model::present(temp, set) && model::verify(temp, set).contains("not downloaded"), "a missing model says it is not downloaded");

    server["b.onnx"] = "bass m0del";   // same size, different bytes
    auto failed = model::download(temp, open, {}, {}, set);
    requireStem(failed.error.contains("checksum") && !temp.getChildFile("b.onnx").exists() && !temp.getChildFile("b.onnx.part").exists(),
                "a file with the wrong hash is refused and removed");
    server["b.onnx"] = "short";
    requireStem(model::download(temp, open, {}, {}, set).error.contains("part way"), "a download that ends early is reported");
    requireStem(temp.getChildFile("b.onnx.part").getSize() == 5, "and what arrived is kept");
    temp.getChildFile("b.onnx.part").deleteFile();
    server["b.onnx"] = contents[1];
    cut = 4;
    requireStem(!model::download(temp, open, {}, {}, set) && temp.getChildFile("b.onnx.part").getSize() == 4, "a dropped connection keeps its bytes");
    cut = -1;
    requireStem(static_cast<bool>(model::download(temp, open, {}, {}, set)) && temp.getChildFile("b.onnx").loadFileAsString() == contents[1],
                "the next download carries on from there");
    temp.getChildFile("b.onnx").deleteFile();
    temp.getChildFile("o.onnx").deleteFile();
    temp.getChildFile("v.onnx").deleteFile();
    server.erase("b.onnx");
    temp.getChildFile("b.onnx.part").deleteFile();
    requireStem(model::download(temp, open, {}, {}, set).error.contains("Could not download"), "an unreachable file is reported");
    server["b.onnx"] = contents[1];
    const auto stopped = model::download(temp, open, [] { return true; }, {}, set);
    requireStem(stopped.cancelled && !temp.getChildFile("b.onnx").exists(), "a cancelled download keeps nothing");

    requests = 0;
    double progress = 0.0;
    requireStem(static_cast<bool>(model::download(temp, open, {}, [&](double p) { progress = p; }, set)), "download the model");
    requireStem(requests == 3 && lastOffset == 0 && progress > 0.99, "only the missing files are fetched, and progress reaches the end");
    requireStem(model::present(temp, set) && model::verify(temp, set).isEmpty(), "the downloaded model verifies");
    requireStem(temp.getChildFile("d.onnx").replaceWithText("drums modeL") && model::verify(temp, set).contains("damaged"),
                "a changed file is found");
    requireStem(model::files[0].bytes > 0 && model::totalBytes() == 889323248, "the shipped file list adds up to the size shown to the user");
    temp.deleteRecursively();
}

inline void stemSeparationTests() {
    stemPipelineTests();
    stemExportTests();
    stemModelStoreTests();
    {   // PARITY-35: the four stems go on four tracks, in order, only when all four files are there.
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStemPlan", "", false);
        requireStem(folder.createDirectory().wasOk(), "create the stem plan folder");
        requireStem(alien::stem_import::plan(folder).empty() && alien::stem_import::plan(folder.getChildFile("missing")).empty(), "an empty or missing folder plans nothing");
        for (const auto* name : {"Drums", "Bass", "Other"}) requireStem(folder.getChildFile(juce::String(name) + ".wav").replaceWithText("x"), "write a stem file");
        requireStem(alien::stem_import::plan(folder).empty(), "a folder missing one stem plans nothing");
        requireStem(folder.getChildFile("Vocals.wav").replaceWithText("x") && folder.getChildFile("notes.txt").replaceWithText("x"), "write the last stem and an extra file");
        const auto planned = alien::stem_import::plan(folder);
        requireStem(planned.size() == 4 && planned[0].trackName == "Drums" && planned[1].trackName == "Bass" && planned[2].trackName == "Other"
                    && planned[3].trackName == "Vocals" && planned[3].file == folder.getChildFile("Vocals.wav"), "a complete folder plans four tracks in order and ignores other files");
        folder.deleteRecursively();
    }
    {   // PARITY-35 part 2: the stems go under the earliest aligned Song clip that is still heard, and mute only it.
        namespace stems = alien::stem_import;
        requireStem(!stems::underOriginal({}), "no Song clip of the file offers no line-up");
        requireStem(!stems::underOriginal({{7, 960, false, false}, {8, 0, true, true}}),
                    "a trimmed, warped or transposed clip, or one already muted, is not lined up with");
        const auto placed = stems::underOriginal({{5, 3840, false, true}, {9, 1920, false, true}, {3, 1920, false, true}, {4, 0, false, false}});
        requireStem(placed && placed->tick == 1920 && placed->mute == std::vector<std::uint32_t>{3},
                    "the earliest aligned clip wins (lowest id on a tie) and only it is muted");
        const auto cursor = stems::atTick(7680);
        requireStem(cursor.tick == 7680 && cursor.mute.empty() && stems::atTick(-5).tick == 0,
                    "at the cursor mutes nothing and never starts before the Song");
    }
    {   // PARITY-35 part 3: replacing the original picks the same clip and tick, and asks for it to be removed, not muted.
        namespace stems = alien::stem_import;
        const std::vector<stems::SourceClip> clips{{5, 3840, false, true}, {3, 1920, false, true}, {4, 0, false, false}};
        const auto under = stems::underOriginal(clips);
        const auto replaced = stems::replaceOriginal(clips);
        requireStem(under && replaced && !under->remove && replaced->remove && replaced->tick == under->tick && replaced->mute == under->mute,
                    "replacing the original lines up like Under the original clip but removes the clip");
        requireStem(!stems::replaceOriginal({}) && !stems::replaceOriginal({{7, 960, false, false}}), "nothing to replace when no clip is lined up");
        requireStem(!stems::atTick(0).remove, "the other placements never remove a clip");
    }
    {   // PARITY-35 part 4: a Song time range maps to file frames.
        namespace stems = alien::stem_import;
        const std::vector<alien::timeline::TempoChange> none;
        const alien::timeline::TempoMap flat{none, 120.0};   // 1920 ticks to the second
        const stems::SourceClip clip{1, 1920, false, true};
        const auto inside = stems::rangeOf(clip, 3840, 9600, flat, 48000.0, 480000);
        requireStem(inside && inside->frames.start == 48000 && inside->frames.frames == 144000 && inside->tick == 3840,
                    "a range inside the clip is the file's seconds 1 to 4, starting at the range's tick");
        const auto early = stems::rangeOf(clip, 0, 5760, flat, 48000.0, 480000);
        requireStem(early && early->frames.start == 0 && early->frames.frames == 96000 && early->tick == 1920,
                    "a range that starts before the clip starts at the clip");
        const auto past = stems::rangeOf(clip, 3840, 900000, flat, 48000.0, 480000);
        requireStem(past && past->frames.start == 48000 && past->frames.start + past->frames.frames == 480000, "a range past the end stops at the file's end");
        requireStem(!stems::rangeOf(clip, 0, 1920, flat, 48000.0, 480000) && !stems::rangeOf(clip, 3840, 4300, flat, 48000.0, 480000)
                    && !stems::rangeOf(clip, 5760, 3840, flat, 48000.0, 480000), "a range before the clip, under half a second, or empty plans nothing");
        requireStem(!stems::rangeOf({1, 1920, false, false}, 3840, 9600, flat, 48000.0, 480000), "a clip that is not lined up with its file plans nothing");
        const std::vector<alien::timeline::TempoChange> faster{{3840, 240.0}};
        const alien::timeline::TempoMap changing{faster, 120.0};
        const auto tempoRange = stems::rangeOf(clip, 3840, 5760, changing, 48000.0, 480000);
        requireStem(tempoRange && tempoRange->frames.start == 48000 && tempoRange->frames.frames == 24000 && tempoRange->tick == 3840,
                    "a tempo change shortens the seconds a range covers");
    }
    std::cout << "PASS: stem separation pipeline\n";
}
