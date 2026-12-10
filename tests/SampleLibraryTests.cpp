#include "SampleLibrary.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static juce::File writeTone(const juce::File& file, double hz, int frames = 2000) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::AudioBuffer<float> buffer(1, frames);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        buffer.setSample(0, i, 0.4f * std::sin(juce::MathConstants<double>::twoPi * hz * i / 8000.0));
    std::unique_ptr<juce::OutputStream> stream(file.createOutputStream());
    juce::WavAudioFormat format;
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(8000.0).withNumChannels(1).withBitsPerSample(16));
    require(writer != nullptr && writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples()), "write tone");
    writer.reset();
    return file;
}

int main() {
    using namespace alien::samplelib;
    const auto kick = parseSampleName("Kick_128bpm_Cmin_loop.wav");
    require(kick.bpm == 128 && kick.hasKey && kick.keyRoot == 0 && kick.minor && kick.instrument == "kick" && kick.loop && !kick.oneShot, "kick name carries bpm, key, instrument and loop");
    const auto snare = parseSampleName("Snare_OneShot_F#.wav");
    require(snare.instrument == "snare" && snare.oneShot && snare.hasKey && snare.keyRoot == 6 && !snare.minor, "snare name carries one-shot and F#");
    const auto hat = parseSampleName("Hat_140BPM.wav");
    require(hat.instrument == "hat" && hat.bpm == 140 && hat.oneShot && !hat.hasKey, "hat name carries bpm without a key");
    const auto bass = parseSampleName("Bass_Am_loop.wav");
    require(bass.instrument == "bass" && bass.loop && bass.hasKey && bass.keyRoot == 9 && bass.minor, "bass name carries A minor and is not a one-shot");
    const auto amen = parseSampleName("Amen_break.wav");
    require(!amen.hasKey && amen.instrument.isEmpty() && amen.bpm == 0, "Amen is not parsed as A minor");
    const auto piano = parseSampleName("Piano_Cmaj.wav");
    require(piano.instrument == "piano" && piano.hasKey && piano.keyRoot == 0 && !piano.minor && !piano.oneShot, "piano C major");
    require(parseSampleName("Gm.wav").hasKey && parseSampleName("Gm.wav").minor && parseSampleName("Gm.wav").keyRoot == 7, "Gm is G minor");
    require(!parseSampleName("ableton_chat.wav").hasKey && parseSampleName("ableton_chat.wav").instrument.isEmpty(), "ordinary words are not a key or a hat");
    require(bpmFromName("loop120bpm") == 120 && bpmFromName("bpm_99_pad") == 99 && bpmFromName("bpm_20") == 0, "bpm sits before or after the marker and stays in range");

    const auto range = parseBpmFilter("120-140");
    require(range.valid && range.min == 120 && range.max == 140, "bpm range");
    const auto exact = parseBpmFilter("128");
    require(exact.valid && exact.min == 127.5 && exact.max == 128.5, "single bpm matches half a beat either side");
    require(parseBpmFilter(">100").min == 100 && parseBpmFilter("<90").max == 90 && parseBpmFilter("").valid && parseBpmFilter("").min == 0, "open and empty bpm filters");
    require(!parseBpmFilter("fast").valid && !parseBpmFilter("140-80").valid, "nonsense and reversed ranges are rejected");

    std::vector<float> low(2000), near(2000), high(2000);
    for (int i = 0; i < 2000; ++i) {
        low[static_cast<std::size_t>(i)] = 0.4f * std::sin(juce::MathConstants<double>::twoPi * 100.0 * i / 8000.0);
        near[static_cast<std::size_t>(i)] = 0.4f * std::sin(juce::MathConstants<double>::twoPi * 105.0 * i / 8000.0);
        high[static_cast<std::size_t>(i)] = 0.4f * std::sin(juce::MathConstants<double>::twoPi * 3000.0 * i / 8000.0);
    }
    const auto lowPrint = fingerprintSamples(low.data(), 2000, 8000);
    const auto nearPrint = fingerprintSamples(near.data(), 2000, 8000);
    const auto highPrint = fingerprintSamples(high.data(), 2000, 8000);
    require(lowPrint && nearPrint && highPrint, "prints from tones");
    const float closeScore = fingerprintSimilarity(*lowPrint, *nearPrint);
    const float farScore = fingerprintSimilarity(*lowPrint, *highPrint);
    require(closeScore > 0.9f && closeScore > farScore && farScore < 0.72f, "a nearby tone ranks above a distant one");
    require(!fingerprintSamples(nullptr, 10, 8000) && !fingerprintSamples(low.data(), 4, 8000), "short or missing audio has no print");

    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienSampleLibrary", "", false);
    require(root.createDirectory().wasOk(), "library fixture");
    const auto drums = root.getChildFile("Drums");
    const auto music = root.getChildFile("Music");
    const auto nested = drums.getChildFile("Inside");
    require(nested.createDirectory().wasOk() && music.createDirectory().wasOk(), "place folders");
    const auto kickFile = writeTone(drums.getChildFile("Kick_128bpm_Cmin.wav"), 80);
    const auto padFile = writeTone(music.getChildFile("Pad_100bpm_Fmaj.wav"), 3000);
    const auto twinFile = writeTone(music.getChildFile("Kick_twin.wav"), 80);
    music.getChildFile("Chords.mid").replaceWithText("not audio");
    auto supported = [](const juce::File& file) {
        const auto extension = file.getFileExtension().toLowerCase();
        return extension == ".wav" || extension == ".mid";
    };
    auto isAudio = [](const juce::File& file) { return file.hasFileExtension(".wav"); };

    Library library;
    juce::String error;
    require(library.addPlace(drums, error), "add drums");
    require(!library.addPlace(drums, error) && error.contains("already"), "a place is not added twice");
    require(!library.addPlace(nested, error) && error.contains("inside"), "a folder inside a place is refused");
    require(library.addPlace(music, error) && library.placeCount() == 2, "second place");
    std::atomic<bool> cancel{false};
    require(library.ingest(0, cancel, supported, isAudio) && library.ingest(1, cancel, supported, isAudio), "index both places");
    require(library.recordCount() == 4 && library.audioCount() == 3, "wav and midi across both places, midi is not audio");
    require(library.find(kickFile)->bpm == 128 && library.find(kickFile)->hasKey && library.find(kickFile)->keyRoot == 0 && library.find(kickFile)->oneShot, "indexed kick keeps its auto tags");
    require(library.find(music.getChildFile("Chords.mid"))->audio == false, "midi is stored without pretending it is audio");
    require(library.setFavorite(kickFile, true) && library.setTagsCsv(kickFile, "punchy, dusty, punchy") && library.find(kickFile)->tags.size() == 2, "favorite and unique tags");
    const auto* drumsCollection = library.addCollection("Drums", error);
    require(drumsCollection != nullptr && drumsCollection->colour == 0 && error.isEmpty(), "first collection takes the first colour");
    require(library.setCollection(kickFile, drumsCollection->id, true), "put the kick in the collection");
    require(library.addCollection("Drums", error) == nullptr && error.contains("already"), "collection names are unique");
    require(library.searchBlob(kickFile).contains("dusty") && library.searchBlob(kickFile).contains("128bpm") && library.searchBlob(kickFile).contains("cmin") && library.searchBlob(kickFile).contains("drums"), "search text includes tags, bpm, key and collection");
    require(library.displayPath(kickFile).startsWith("Drums/"), "display path is place plus relative path");

    std::atomic<bool> stopped{true};
    require(!library.ingest(0, stopped, supported, isAudio) && library.find(kickFile)->favorite, "a cancelled scan does not drop saved favorites");
    require(library.ensurePrint(kickFile, cancel) && library.ensurePrint(twinFile, cancel) && library.ensurePrint(padFile, cancel), "prints are cached on the records");
    const auto ranked = library.rankSimilar(kickFile.getFullPathName(), 8, 0.72f);
    require(!ranked.empty() && ranked.front().path == twinFile.getFullPathName() && ranked.front().score > 0.9f, "the twin kick is the closest sound");
    require(std::none_of(ranked.begin(), ranked.end(), [&](const SimilarHit& hit) { return hit.path == padFile.getFullPathName(); }), "the pad is not similar to the kick");
    require(!library.ensurePrint(music.getChildFile("Chords.mid"), cancel), "midi is not fingerprinted");

    const auto store = root.getChildFile("SampleLibrary.json");
    require(library.save(store), "save library");
    Library restored;
    require(restored.load(store) && restored.placeCount() == 2 && restored.recordCount() == 4, "reload library");
    require(restored.find(kickFile)->favorite && restored.find(kickFile)->tags.contains("dusty") && restored.find(kickFile)->collectionIds.contains(drumsCollection->id), "favorite, tags and collection survive");
    require(restored.find(kickFile)->hasPrint && restored.find(kickFile)->bpmManual == false, "the fingerprint is saved and the filename bpm stays automatic");
    require(restored.noteTempo(kickFile, 99) && restored.find(kickFile)->bpmManual, "detected tempo is marked manual");
    writeTone(kickFile, 90, 1500);
    require(restored.ingest(0, cancel, supported, isAudio), "reindex after the file changes");
    require(restored.find(kickFile)->favorite && restored.find(kickFile)->bpmManual && restored.find(kickFile)->bpm == 99 && !restored.find(kickFile)->hasPrint, "a changed file keeps the star and the manual tempo and drops the stale print");
    kickFile.deleteFile();
    require(restored.ingest(0, cancel, supported, isAudio) && restored.find(kickFile) == nullptr, "a deleted file leaves the index");

    Library filtered;
    // Paths go through juce::File so Windows and Linux store the same string the filter looks up.
    // The folder is never created: the filter reads only the cached records.
    const auto indexRoot = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-synth-index");
    for (int i = 0; i < 2000; ++i) {
        const auto file = indexRoot.getChildFile("k" + juce::String(i));
        Record record;
        record.path = file.getFullPathName();
        record.audio = true;
        record.bpm = i % 2 == 0 ? 128 : 90;
        record.hasKey = true;
        record.keyRoot = i % 12;
        record.favorite = i == 3;
        record.instrument = "kick";
        filtered.addSynthetic(record);
    }
    Filter favorites; favorites.favoritesOnly = true;
    Filter fast; fast.bpmMin = 120; fast.bpmMax = 140; fast.keyRoot = 0;
    int favoriteCount = 0, fastCount = 0;
    for (int i = 0; i < 2000; ++i) {
        const auto file = indexRoot.getChildFile("k" + juce::String(i));
        if (filtered.passes(file, favorites)) ++favoriteCount;
        if (filtered.passes(file, fast)) ++fastCount;
    }
    require(favoriteCount == 1 && fastCount == 167, "filters read the cached index and do not touch the disk");

    auto corrupt = root.getChildFile("Broken.json");
    corrupt.replaceWithText("{");
    Library broken;
    require(!broken.load(corrupt) && broken.placeCount() == 0 && broken.recordCount() == 0, "a corrupt library is refused and left empty");
    require(!corrupt.existsAsFile() && root.getChildFile("SampleLibrary.unreadable.json").existsAsFile(), "the unreadable file is moved aside");
    require(root.deleteRecursively(), "remove library fixtures");
    return 0;
}
