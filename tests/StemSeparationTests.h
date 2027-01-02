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

// A stand-in for the model: every stem's estimate is the mix scaled by that stem's weight, so each stem comes out as
// the mix times weight squared over the sum of the squares.
inline alien::stem_separation::Infer weightedModel(std::array<float, 4> weights) {
    return [weights](const alien::stem_separation::Magnitude& mix, alien::stem_separation::Estimates& out) {
        for (std::size_t stem = 0; stem < out.size(); ++stem)
            for (std::size_t i = 0; i < mix.size(); ++i) out[stem][i] = mix[i] * weights[stem];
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
    juce::Random random(35);
    const std::size_t frames = blockSamples + 30000;   // two model blocks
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
    const std::array<float, 4> weights{1.0f, 2.0f, 3.0f, 4.0f};
    const auto result = separate(frames, read, weightedModel(weights), stems.writer(), {}, [&](double p) { progress = p; });
    requireStem(result && result.framesWritten == frames && progress == 1.0, "every frame is separated and progress ends at 1");
    for (std::size_t stem = 0; stem < stemCount; ++stem) {
        const float share = weights[stem] * weights[stem] / 30.0f;
        for (std::size_t channel = 0; channel < 2; ++channel) {
            requireStem(stems.audio[stem][channel].size() == frames, "each stem is as long as the source");
            float worst = 0.0f;
            for (std::size_t i = 0; i < frames; ++i) worst = std::max(worst, std::abs(stems.audio[stem][channel][i] - share * mix[channel][i]));
            requireStem(worst < 1.0e-4f, "each stem is its share of the mix, from the first sample to the last, across the block join");
        }
    }

    {   // The model's tensor is [channel][frame][bin]: drums takes the low bins, bass the rest.
        const std::size_t length = 44100;
        std::vector<float> low(length), high(length), both(length);
        for (std::size_t i = 0; i < length; ++i) {
            low[i] = 0.4f * std::sin(juce::MathConstants<float>::twoPi * 40.0f * static_cast<float>(i) / 4096.0f);
            high[i] = 0.4f * std::sin(juce::MathConstants<float>::twoPi * 600.0f * static_cast<float>(i) / 4096.0f);
            both[i] = low[i] + high[i];
        }
        const auto split = [](const Magnitude& in, Estimates& out) {
            for (std::size_t i = 0; i < in.size(); ++i) {
                const bool below = i % modelBins < 200;
                out[0][i] = below ? in[i] : 0.0f;
                out[1][i] = below ? 0.0f : in[i];
                out[2][i] = out[3][i] = 0.0f;
            }
            return true;
        };
        const auto source = [&](std::size_t start, std::size_t count, float* left, float* right) {
            std::copy_n(both.data() + start, count, left);
            std::fill_n(right, count, 0.0f);
            return true;
        };
        StemCollector separated;
        requireStem(static_cast<bool>(separate(length, source, split, separated.writer())), "separate two tones");
        for (std::size_t i = 4096; i < length - 4096; ++i) {
            requireStem(std::abs(separated.audio[0][0][i] - low[i]) < 2.0e-3f && std::abs(separated.audio[1][0][i] - high[i]) < 2.0e-3f,
                        "the low tone lands in the first stem and the high tone in the second");
            requireStem(std::abs(separated.audio[0][1][i]) < 1.0e-4f, "a silent channel stays silent");
        }
    }

    expectedStart = 0;
    int runs = 0;
    const auto counting = [&](const Magnitude& in, Estimates& out) { ++runs; return weightedModel(weights)(in, out); };
    StemCollector partial;
    const auto cancelled = separate(frames, read, counting, partial.writer(), [&] { return runs > 0; });
    requireStem(cancelled.status == Status::cancelled && runs == 1, "cancelling stops before the next block");
    expectedStart = 0;
    requireStem(separate(frames, read, [](const Magnitude&, Estimates&) { return false; }, partial.writer()).status == Status::inferenceFailed,
                "a model failure is reported");
    requireStem(separate(100, [](std::size_t, std::size_t, float*, float*) { return false; }, weightedModel(weights), partial.writer()).status
                    == Status::readFailed, "a read failure is reported");
    expectedStart = 0;
    requireStem(separate(100, read, weightedModel(weights), [](Stem, const float*, const float*, std::size_t) { return false; }).status
                    == Status::writeFailed, "a write failure is reported");
    requireStem(separate(0, read, weightedModel(weights), partial.writer()).status == Status::invalidInput, "no audio is refused");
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
    const model::Open open = [&](const juce::String& name) -> std::unique_ptr<juce::InputStream> {
        ++requests;
        const auto found = server.find(name);
        if (found == server.end()) return nullptr;
        return std::make_unique<juce::MemoryInputStream>(found->second.toRawUTF8(), found->second.getNumBytesAsUTF8(), true);
    };
    requireStem(!model::present(temp, set) && model::verify(temp, set).contains("not downloaded"), "a missing model says it is not downloaded");

    server["b.onnx"] = "bass m0del";   // same size, different bytes
    auto failed = model::download(temp, open, {}, {}, set);
    requireStem(failed.error.contains("checksum") && !temp.getChildFile("b.onnx").exists() && !temp.getChildFile("b.onnx.part").exists(),
                "a file with the wrong hash is refused and removed");
    server["b.onnx"] = "short";
    requireStem(model::download(temp, open, {}, {}, set).error.contains("size"), "a file of the wrong size is refused");
    server.erase("b.onnx");
    requireStem(model::download(temp, open, {}, {}, set).error.contains("Could not download"), "an unreachable file is reported");
    server["b.onnx"] = contents[1];
    const auto stopped = model::download(temp, open, [] { return true; }, {}, set);
    requireStem(stopped.cancelled && !temp.getChildFile("b.onnx").exists(), "a cancelled download keeps nothing");

    requests = 0;
    double progress = 0.0;
    requireStem(static_cast<bool>(model::download(temp, open, {}, [&](double p) { progress = p; }, set)), "download the model");
    requireStem(requests == 3 && progress > 0.99, "only the missing files are fetched, and progress reaches the end");
    requireStem(model::present(temp, set) && model::verify(temp, set).isEmpty(), "the downloaded model verifies");
    requireStem(temp.getChildFile("d.onnx").replaceWithText("drums modeL") && model::verify(temp, set).contains("damaged"),
                "a changed file is found");
    requireStem(model::files[0].bytes > 0 && model::totalBytes() == 78856560, "the shipped file list adds up to the size shown to the user");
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
