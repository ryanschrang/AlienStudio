#pragma once
#include "StemFileExport.h"
#include "StemSeparation.h"
#include "StemModelManifest.h"
#include "StemImportPlan.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>

inline void requireStem(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

inline void stemSeparationTests() {
    using namespace alien::stem_separation;
    constexpr std::size_t frames = 11, window = 8, overlap = 2;
    std::array<std::array<std::vector<float>, 2>, stemCount> rendered;
    const auto read = [](std::size_t start, std::size_t valid, StereoBuffer& audio) {
        for (std::size_t i = 0; i < valid; ++i) {
            audio[0][i] = static_cast<float>(start + i) * 0.1f;
            audio[1][i] = -audio[0][i];
        }
        return true;
    };
    const auto identity = [](const StereoBuffer& input, StemBuffer& stems) {
        for (auto& stem : stems)
            for (std::size_t channel = 0; channel < 2; ++channel)
                std::copy(input[channel].begin(), input[channel].end(), stem[channel].begin());
        return true;
    };
    const auto write = [&](Stem stem, std::size_t start, StereoView audio) {
        const auto index = static_cast<std::size_t>(stem);
        requireStem(start == rendered[index][0].size() && start == rendered[index][1].size(), "stem chunks arrive in order");
        rendered[index][0].insert(rendered[index][0].end(), audio.left, audio.left + audio.frames);
        rendered[index][1].insert(rendered[index][1].end(), audio.right, audio.right + audio.frames);
        return true;
    };
    const auto result = process(frames, window, overlap, read, identity, write);
    requireStem(result && result.framesWritten == frames, "stem pipeline streams every source frame");
    for (std::size_t stem = 0; stem < stemCount; ++stem) {
        requireStem(rendered[stem][0].size() == frames && rendered[stem][1].size() == frames, "each stem has the exact source length");
        for (std::size_t i = 0; i < frames; ++i) {
            const float expected = static_cast<float>(i) * 0.1f;
            requireStem(std::abs(rendered[stem][0][i] - expected) < 1e-6f
                        && std::abs(rendered[stem][1][i] + expected) < 1e-6f,
                    "overlap-add preserves identity audio and its tail");
        }
    }

    // The final window may contain fewer frames than the overlap. Its edge still has normalized weight.
    std::array<std::array<std::vector<float>, 2>, stemCount> shortTail;
    const auto shortWrite = [&](Stem stem, std::size_t start, StereoView audio) {
        const auto index = static_cast<std::size_t>(stem);
        requireStem(start == shortTail[index][0].size(), "short-tail chunks stay ordered");
        shortTail[index][0].insert(shortTail[index][0].end(), audio.left, audio.left + audio.frames);
        shortTail[index][1].insert(shortTail[index][1].end(), audio.right, audio.right + audio.frames);
        return true;
    };
    const auto shortResult = process(7, window, overlap, read, identity, shortWrite);
    requireStem(shortResult && shortResult.framesWritten == 7, "a final partial window writes its exact frame count");
    for (std::size_t stem = 0; stem < stemCount; ++stem)
        for (std::size_t i = 0; i < 7; ++i)
            requireStem(std::abs(shortTail[stem][0][i] - static_cast<float>(i) * 0.1f) < 1e-6f,
                        "a final tail shorter than the overlap remains normalized");

    int inferences = 0;
    const auto cancel = [&] { return inferences > 0; };
    const auto countInfer = [&](const StereoBuffer& input, StemBuffer& stems) {
        ++inferences;
        return identity(input, stems);
    };
    const auto cancelled = process(frames, window, overlap, read, countInfer,
                                   [](Stem, std::size_t, StereoView) { return true; }, cancel);
    requireStem(cancelled.status == Status::cancelled && cancelled.framesWritten == window - overlap,
            "cancellation stops between chunks and reports the flushed prefix");

    // Exercise the file workflow separately from the optional ONNX dependency.
    const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("Alien Studio stem test " + juce::Uuid().toString());
    requireStem(temp.createDirectory().wasOk(), "create the stem test folder");
    const auto source = temp.getChildFile("Source.wav");
    {
        std::unique_ptr<juce::OutputStream> stream = source.createOutputStream();
        auto writer = juce::WavAudioFormat().createWriterFor(stream,
            juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(16));
        std::array<float, frames> signal{};
        signal.fill(0.25f);
        const float* channels[]{signal.data()};
        requireStem(writer && writer->writeFromFloatArrays(channels, 1, static_cast<int>(frames)), "write mono source");
    }
    inferences = 0;
    const auto stopped = exportFiles(source, temp, 48000, window, overlap, countInfer, cancel);
    requireStem(stopped.error.containsIgnoreCase("cancelled") &&
        temp.getNumberOfChildFiles(juce::File::findDirectories) == 0, "a cancelled export leaves no partial output directory");
    const auto exported = exportFiles(source, temp, 48000, window, overlap, identity, {});
    requireStem(exported.error.isEmpty() && exported.directory.isDirectory(), "publish the full stem folder");
    requireStem(exported.directory.getNumberOfChildFiles(juce::File::findFiles) == 4, "publish four WAV files together");
    for (const auto* name : {"Drums.wav", "Bass.wav", "Other.wav", "Vocals.wav"}) {
        const auto file = exported.directory.getChildFile(name);
        std::unique_ptr<juce::AudioFormatReader> decoded(juce::WavAudioFormat().createReaderFor(file.createInputStream().release(), true));
        requireStem(decoded && decoded->numChannels == 2 && decoded->lengthInSamples == frames && decoded->sampleRate == 48000,
                    "each WAV has the expected stereo format and complete frame count");
        std::array<float, frames> left{}, right{};
        float* channels[]{left.data(), right.data()};
        requireStem(decoded->read(channels, 2, 0, static_cast<int>(frames))
                    && std::abs(left.back() - 0.25f) < 0.001f && left == right,
                    "mono source is duplicated to both channels, including its tail");
        decoded.reset();
        file.deleteFile();
    }
    exported.directory.deleteFile();
    source.deleteFile();
    temp.deleteFile();

    const auto invalid = process(frames, window, window, read, identity, write);
    requireStem(invalid.status == Status::invalidInput, "invalid overlap is refused before processing");
    const auto failure = process(frames, window, overlap, read,
                                 [](const StereoBuffer&, StemBuffer&) { return false; }, write);
    requireStem(failure.status == Status::inferenceFailed && failure.framesWritten == 0,
            "model inference failure is returned without claiming completed frames");
    const auto readFailure = process(frames, window, overlap,
                                     [](std::size_t, std::size_t, StereoBuffer&) { return false; }, identity, write);
    requireStem(readFailure.status == Status::readFailed && readFailure.framesWritten == 0,
                "source read failure is surfaced before output");
    const auto writeFailure = process(frames, window, overlap, read, identity,
                                      [](Stem, std::size_t, StereoView) { return false; });
    requireStem(writeFailure.status == Status::writeFailed && writeFailure.framesWritten == 0,
                "stem write failure is surfaced");

    const auto manifestJson = juce::String(R"({
        "schemaVersion": 1, "modelFile": "separator.onnx", "inputName": "mix", "outputName": "sources",
        "license": "MIT", "licenseUrl": "https://example.test/license",
        "sampleRate": 44100, "windowFrames": 8, "overlapFrames": 2,
        "inputShape": [1, 2, 8], "outputShape": [1, 4, 2, 8],
        "stems": ["vocals", "other", "bass", "drums"]
    })");
    const auto validManifest = model::parse(juce::JSON::parse(manifestJson));
    requireStem(validManifest && validManifest.manifest.outputOrder[0] == Stem::vocals
                    && validManifest.manifest.outputOrder[3] == Stem::drums
                    && validManifest.manifest.sampleRate == 44100,
                "user-supplied model manifest records tensor metadata and output stem order");
    auto wrongShape = manifestJson.replace("[1, 4, 2, 8]", "[1, 4, 1, 8]");
    requireStem(!model::parse(juce::JSON::parse(wrongShape)), "a mono or otherwise incompatible output tensor is refused");
    auto duplicateStem = manifestJson.replace("[\"vocals\", \"other\", \"bass\", \"drums\"]",
                                               "[\"vocals\", \"other\", \"bass\", \"bass\"]");
    requireStem(!model::parse(juce::JSON::parse(duplicateStem)), "a duplicated output stem is refused");
    auto unsafeModelPath = manifestJson.replace("separator.onnx", "../separator.onnx");
    requireStem(!model::parse(juce::JSON::parse(unsafeModelPath)), "model paths cannot escape the manifest folder");
    auto noLicense = manifestJson.replace("\"license\": \"MIT\",", "\"license\": \"\",");
    requireStem(!model::parse(juce::JSON::parse(noLicense)), "a model must identify its license and terms URL");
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
    {   // PARITY-35 part 4: only a selected range of the file is separated, and the Song range maps to file frames.
        const auto temp = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienStemRange", "", false);
        requireStem(temp.createDirectory().wasOk(), "create the stem range folder");
        const auto ramp = temp.getChildFile("Ramp.wav");
        constexpr int total = 40;
        {
            std::unique_ptr<juce::OutputStream> stream = ramp.createOutputStream();
            auto writer = juce::WavAudioFormat().createWriterFor(stream,
                juce::AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(16));
            std::array<float, total> signal{};
            for (int i = 0; i < total; ++i) signal[static_cast<std::size_t>(i)] = static_cast<float>(i) * 0.01f;
            const float* channels[]{signal.data()};
            requireStem(writer && writer->writeFromFloatArrays(channels, 1, total), "write the ramp source");
        }
        const auto identityInfer = [](const StereoBuffer& input, StemBuffer& stems) {
            for (auto& stem : stems) stem = input;
            return true;
        };
        const auto part = exportFiles(ramp, temp, 48000, window, overlap, identityInfer, {}, FrameRange{10, 20});
        requireStem(part.error.isEmpty() && part.directory.isDirectory(), "a selected range separates");
        for (const auto* name : {"Drums.wav", "Bass.wav", "Other.wav", "Vocals.wav"}) {
            std::unique_ptr<juce::AudioFormatReader> decoded(juce::WavAudioFormat().createReaderFor(part.directory.getChildFile(name).createInputStream().release(), true));
            requireStem(decoded && decoded->lengthInSamples == 20, "each stem is only as long as the selected range");
            std::array<float, 20> left{}, right{};
            float* channels[]{left.data(), right.data()};
            requireStem(decoded->read(channels, 2, 0, 20) && std::abs(left.front() - 0.10f) < 0.001f && std::abs(left.back() - 0.29f) < 0.001f,
                        "the stems hold the file's frames 10 to 29");
        }
        part.directory.deleteRecursively();
        for (const auto& bad : {FrameRange{-1, 5}, FrameRange{10, 0}, FrameRange{30, 11}, FrameRange{40, 1}}) {
            const auto refused = exportFiles(ramp, temp, 48000, window, overlap, identityInfer, {}, bad);
            requireStem(refused.error.containsIgnoreCase("outside") && refused.directory == juce::File{}, "a range outside the file is refused");
        }
        requireStem(temp.getNumberOfChildFiles(juce::File::findDirectories) == 0, "a refused range leaves no folder");
        temp.deleteRecursively();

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
