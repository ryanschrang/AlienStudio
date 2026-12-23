// ARA 2 hosting (PARITY-38, docs/ARA2_HOST_DESIGN.md). The SDK's own test plug-in is scanned and marked as ARA-capable,
// and an ordinary VST3 is not. The host controller then gives it a song: it builds, changes and tears down the document,
// lets the plug-in read the audio, and saves and restores the plug-in's own data. Arguments: the folder ARA_Examples was built in, the configuration, a non-ARA VST3.
#include "AraHost.h"
#include "PluginScan.h"

#include <iostream>

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

// The test plug-in of this configuration inside the build folder of ARA_Examples.
static juce::File findPlugIn(const juce::File& root, const juce::String& configuration) {
    juce::Array<juce::File> found;
    root.findChildFiles(found, juce::File::findFilesAndDirectories, true, "ARATestPlugIn.vst3");
    for (const auto& f : found)
        if (f.getFullPathName().containsIgnoreCase(juce::File::getSeparatorString() + configuration + juce::File::getSeparatorString())) return f;
    return {};
}

static juce::PluginDescription firstType(juce::AudioPluginFormatManager& formats, const juce::File& file) {
    for (auto* format : formats.getFormats()) {
        juce::OwnedArray<juce::PluginDescription> found;
        format->findAllTypesForFile(found, file.getFullPathName());
        if (!found.isEmpty()) return *found[0];
    }
    return {};
}

int main(int argc, char** argv) {
    if (argc < 4) { std::cerr << "usage: AraHostTests <ara build folder> <configuration> <plain.vst3>\n"; return 2; }
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const auto araFile = findPlugIn(juce::File(argv[1]), argv[2]);
    check(araFile.exists(), "the ARA SDK test plug-in was built");
    if (!araFile.exists()) return 1;

    juce::AudioPluginFormatManager formats;
    addHostingFormats(formats);

    const auto ara = firstType(formats, araFile);
    check(ara.name.isNotEmpty() && ara.pluginFormatName == "VST3", "the ARA test plug-in is found as a VST3");
    check(ara.hasARAExtension, "and is marked ARA-capable");
    check(scan::describePlugin(ara).contains("[ARA]"), "the scan result says so (got " + scan::describePlugin(ara) + ")");

    const auto plain = firstType(formats, juce::File(argv[3]));
    check(plain.name.isNotEmpty() && !plain.hasARAExtension, "an ordinary VST3 is not marked");
    check(!scan::describePlugin(plain).contains("[ARA]"), "nor described as ARA");

    // The mark is kept in the saved plug-in list.
    juce::KnownPluginList list;
    list.addType(ara);
    const auto xml = list.createXml();
    juce::KnownPluginList reloaded;
    if (xml != nullptr) reloaded.recreateFromXml(*xml);
    check(reloaded.getNumTypes() == 1 && reloaded.getTypes().getReference(0).hasARAExtension, "the plug-in list remembers it");

    // The host controller against the plug-in.
    juce::String why;
    std::unique_ptr<juce::AudioPluginInstance> instance;
    for (auto* format : formats.getFormats())
        if (format->getName() == ara.pluginFormatName) instance = format->createInstanceFromDescription(ara, 48000.0, 256, why);
    check(instance != nullptr, "the ARA plug-in loads: " + why);
    if (instance == nullptr) return 1;

    std::atomic<int> reads{0};
    auto samples = std::make_shared<juce::AudioBuffer<float>>(2, 48000);
    for (int i = 0; i < samples->getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c) samples->setSample(c, i, 0.25f * std::sin(static_cast<float>(i) * 0.0576f));
    const ara::AudioSupplier supply = [&](std::uint64_t) { ++reads; return std::shared_ptr<const juce::AudioBuffer<float>>(samples); };

    ara::Document song;
    song.sources.push_back({{11, "take.wav", 48000.0, 48000, 2}});
    song.modifications.push_back({11, 11});
    song.sequences.push_back({0, "Vocals"});
    song.regions.push_back({1, 11, 0, 0.0, 1.0, 0.0, 1.0, false});
    song.tempo = {{0.0, 0.0}, {2.0, 4.0}};
    song.bars = {{0.0, 4, 4}};

    juce::MemoryBlock archive;
    {
        auto session = ara::Session::create(*instance, "Test song", supply, why);
        check(session != nullptr, "a document controller is made: " + why);
        if (session == nullptr) return 1;
        check(reads == 0, "no audio is asked for before there is a document");
        session->apply(song);
        check(session->document() == song && reads == 1, "the song becomes the document and its audio is fetched once");
        check(!session->hasNotes(11), "the plug-in has analysed nothing yet");
        check(session->analyse(11, 20000), "the plug-in analyses the source");
        check(session->samplesRead() >= 48000, "reading it through the host (" + juce::String(session->samplesRead()) + " samples)");
        check(session->hasNotes(11), "and has note content afterwards");
        session->apply({});   // every clip of the file deleted, then the delete undone
        session->apply(song);
        check(session->document() == song && session->hasNotes(11),
              "a file that comes back with an undo keeps what the plug-in knew about it");
        const auto notes = session->notes(1, 20000);
        check(!notes.empty() && notes.front().duration > 0.0 && notes.front().start >= 0.0 && notes.front().start < 1.0,
              "the region's notes are read back in song time (" + juce::String(static_cast<int>(notes.size())) + ")");
        check(session->notes(99, 100).empty(), "a region that is not there has none");

        // Editing: move and trim the region, add a second one on another track, change the tempo, take it away again.
        auto edited = song;
        edited.sequences.push_back({1, "Double"});
        edited.regions[0] = {1, 11, 0, 0.25, 0.5, 2.0, 0.5, true};
        edited.regions.push_back({2, 11, 1, 0.0, 1.0, 4.0, 1.0, false});
        edited.tempo = {{0.0, 0.0}, {1.0, 4.0}};
        session->apply(edited);
        check(session->document() == edited && reads == 2, "an edit keeps the source");   // once, and once more after the undo
        edited.regions[0].sequence = 1;   // moved to the other track: destroyed and created again
        edited.sequences.erase(edited.sequences.begin());
        session->apply(edited);
        check(session->document() == edited, "a region moves between tracks");

        archive = session->save();
        check(archive.getSize() > 0, "the plug-in's document data is saved");
        session->apply({});
        check(session->document() == ara::Document{}, "the document empties");
    }
    {
        // A later run of the project: the same song, then the saved data.
        auto session = ara::Session::create(*instance, "Test song", supply, why);
        check(session != nullptr, "a second document controller is made: " + why);
        if (session == nullptr) return 1;
        session->apply(song);
        check(!session->hasNotes(11), "a new document starts without the analysis");
        check(session->load(archive), "the saved data is restored");
        check(session->hasNotes(11), "with the analysis (nothing else could have delivered it: no model update was processed)");
        check(!session->load({}), "an empty archive is refused");
    }
    // Playback: an instance bound to a track renders that track's unmuted regions from the document.
    {
        struct Head final : juce::AudioPlayHead {
            juce::int64 at{};
            juce::Optional<PositionInfo> getPosition() const override {
                PositionInfo info;
                info.setTimeInSamples(at); info.setTimeInSeconds(static_cast<double>(at) / 48000.0);
                info.setIsPlaying(true);
                return info;
            }
        } head;
        std::unique_ptr<juce::AudioPluginInstance> player;
        for (auto* format : formats.getFormats())
            if (format->getName() == ara.pluginFormatName) player = format->createInstanceFromDescription(ara, 48000.0, 256, why);
        check(player != nullptr, "a second instance loads: " + why);
        if (player == nullptr) return 1;
        auto session = ara::Session::create(*player, "Test song", supply, why);
        check(session != nullptr, "a controller for playback: " + why);
        if (session == nullptr) return 1;
        session->apply(song);
        check(session->rendered().empty(), "nothing is taken from the host before an instance is bound");
        check(session->bind(*player, 0, why), "the instance becomes track 0's renderer: " + why);
        check(session->rendered() == std::vector<std::uint32_t>{1}, "and renders its region");

        // The largest difference from the source over one block at `position`, or the peak where silence is due.
        const auto play = [&](juce::int64 position, bool fromSource) {
            player->setPlayHead(&head);
            player->setNonRealtime(true);
            player->prepareToPlay(48000.0, 256);
            head.at = position;
            juce::AudioBuffer<float> block(juce::jmax(player->getTotalNumInputChannels(), player->getTotalNumOutputChannels()), 256);
            block.clear();
            juce::MidiBuffer midi;
            player->processBlock(block, midi);
            float worst = 0.0f;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < 256; ++i) {
                    const float due = fromSource ? samples->getSample(c, static_cast<int>(position) + i) : 0.0f;
                    worst = std::max(worst, std::abs(block.getSample(c, i) - due));
                }
            player->releaseResources();
            return worst;
        };
        check(play(4800, true) < 1.0e-4f, "the bound instance plays the region's audio");
        check(play(96000, false) == 0.0f, "and nothing outside the region");

        check(session->select(*player, 1) && !session->select(*player, 99), "the plug-in's view is told which clip is selected");

        auto muted = song;
        muted.regions[0].muted = true;
        session->apply(muted);
        check(session->rendered().empty() && play(4800, false) == 0.0f, "a muted region is not rendered");

        auto added = song;
        added.regions.push_back({2, 11, 0, 0.0, 0.5, 2.0, 0.5, false});
        session->apply(added);
        check(session->rendered() == std::vector<std::uint32_t>{1, 2}, "a region added to the track joins the renderer");
        session->apply({});
        check(session->rendered().empty() && play(4800, false) == 0.0f, "removed regions leave it");

        session->apply(song);
        session->unbind(*player);
        check(session->rendered().empty(), "an unbound instance takes nothing");
        session.reset();
        player.reset();
    }
    instance.reset();

    if (failures == 0) std::cout << "ARA host passed\n";
    return failures == 0 ? 0 : 1;
}
