// ARA 2 through the sandbox (PARITY-38 part 5, docs/ARA2_HOST_DESIGN.md): the SDK's test plug-in runs in AlienPluginWorker,
// is given a track's document and the decoded audio through a shared file, renders it at the transport position, keeps its
// ARA data in the slot's saved state, and gets all of it back after the worker dies.
// Arguments: the worker, the folder ARA_Examples was built in, the configuration.
#include "AraCoordinator.h"
#include "PluginHost.h"
#include "SandboxPlugin.h"
#include "PluginScan.h"

#include <cmath>
#include <iostream>
#include <thread>

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

struct Head final : juce::AudioPlayHead {
    juce::int64 at{};
    juce::Optional<PositionInfo> getPosition() const override {
        PositionInfo info;
        info.setTimeInSamples(at); info.setTimeInSeconds(static_cast<double>(at) / 48000.0);
        info.setIsPlaying(true);
        return info;
    }
};

int main(int argc, char** argv) {
    if (argc < 4) { std::cerr << "usage: SandboxAraTests <worker> <ara build folder> <configuration>\n"; return 2; }
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    const juce::File worker(argv[1]);
    juce::Array<juce::File> found;
    juce::File(argv[2]).findChildFiles(found, juce::File::findFilesAndDirectories, true, "ARATestPlugIn.vst3");
    juce::File bundle;
    for (const auto& f : found)
        if (f.getFullPathName().containsIgnoreCase(juce::File::getSeparatorString() + juce::String(argv[3]) + juce::File::getSeparatorString())) bundle = f;
    check(bundle.exists(), "the ARA SDK test plug-in was built");
    if (!bundle.exists()) return 1;

    juce::AudioPluginFormatManager formats;
    addHostingFormats(formats);
    juce::OwnedArray<juce::PluginDescription> types;
    for (auto* format : formats.getFormats())
        if (format->getName() == "VST3") format->findAllTypesForFile(types, bundle.getFullPathName());
    check(!types.isEmpty() && types[0]->hasARAExtension, "it scans as ARA");
    if (types.isEmpty()) return 1;
    PluginState state;
    if (auto xml = types[0]->createXml()) state.descriptionXml = xml->toString();

    // The decoded take, shared with the worker.
    juce::AudioBuffer<float> take(2, 48000);
    for (int i = 0; i < take.getNumSamples(); ++i)
        for (int c = 0; c < 2; ++c) take.setSample(c, i, 0.25f * std::sin(static_cast<float>(i) * 0.0576f));
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AlienAraTests-" + juce::String(juce::Random::getSystemRandom().nextInt(1000000)));
    auto shared = ara::SharedAudio::write(folder, 11, take);
    check(shared != nullptr, "the take is written for the worker");
    if (shared == nullptr) return 1;
    {
        const auto read = ara::openSharedAudio(shared->file());
        check(read != nullptr && read->getNumChannels() == 2 && read->getNumSamples() == 48000 && read->getSample(1, 4800) == take.getSample(1, 4800),
              "and reads back the same");
    }

    ara::DocumentMessage song;
    song.document.sources.push_back({{11, "take.wav", 48000.0, 48000, 2}});
    song.document.modifications.push_back({11, 11});
    song.document.sequences.push_back({0, "Vocals"});
    song.document.regions.push_back({1, 11, 0, 0.0, 1.0, 0.0, 1.0, false});
    song.document.tempo = {{0.0, 0.0}, {2.0, 4.0}};
    song.document.bars = {{0.0, 4, 4}};
    song.files = {{11, shared->file().getFullPathName().toStdString()}};

    Head head;
    {
        // The app's host: an ARA plug-in first on a track goes to the worker even with the sandbox option off.
        auto runtime = std::make_unique<PluginRuntime>();
        PluginHost host(*runtime);
        host.sandboxWorker = worker;
        std::vector<PluginRackState> racks(2);
        racks[1].effects.push_back(state);
        const auto errors = host.restore(racks, {}, ReturnRacks{}, 48000);
        const auto inserts = host.araInserts();
        check(errors.isEmpty() && inserts.size() == 1 && inserts[0].track == 1 && inserts[0].plugin->isAra(), "the host loads an ARA insert: " + errors);
    }
    juce::AudioBuffer<float> block(2, PluginRuntime::blockSize);
    juce::MidiBuffer midi;
    // The largest difference from the take over one block at `position` (from silence when it is not due there).
    const auto play = [&](juce::AudioProcessor& plugin, juce::int64 position, bool due, float left = 1.0f, float right = 1.0f) {
        plugin.setPlayHead(&head);
        plugin.setNonRealtime(true);   // wait for the worker: a busy machine must not turn a block into silence
        head.at = position;
        block.clear();
        plugin.processBlock(block, midi);
        float worst = 0.0f;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < block.getNumSamples(); ++i)
                worst = std::max(worst, std::abs(block.getSample(c, i)
                    - (due ? take.getSample(c, static_cast<int>(position) + i) * (c == 0 ? left : right) : 0.0f)));
        return worst;
    };

    juce::String why;
    juce::MemoryBlock saved;
    {
        auto plugin = instantiateSandboxedPlugin(state, false, 48000.0, worker, why, true);
        check(plugin != nullptr, "the ARA plug-in loads in the worker: " + why);
        auto* sandboxed = dynamic_cast<SandboxedPlugin*>(plugin.get());
        if (sandboxed == nullptr) return 1;
        check(sandboxed->isAra(), "and is bound for ARA");
        check(sandboxed->setAraDocument(song, why), "it takes the track's document: " + why);
        check(play(*plugin, 4800, true) < 1.0e-4f, "and renders the region at the transport position");
        check(play(*plugin, 96000, false) == 0.0f, "with silence outside it");
        // What the host still plays itself passes through.
        head.at = 96000;
        for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill(block.getWritePointer(c), 0.125f, block.getNumSamples());
        plugin->processBlock(block, midi);
        check(block.getSample(0, 100) == 0.125f && block.getSample(1, 200) == 0.125f, "the input is added to what is rendered");

        auto muted = song;
        muted.document.regions[0].muted = true;
        check(sandboxed->setAraDocument(muted, why) && play(*plugin, 4800, false) == 0.0f, "a muted region is silent");
        check(sandboxed->setAraDocument(song, why) && play(*plugin, 4800, true) < 1.0e-4f, "and back when unmuted");

        plugin->getStateInformation(saved);
        const auto parts = ara::unpackSlotState(static_cast<const std::uint8_t*>(saved.getData()), saved.getSize());
        check(!parts.archive.empty(), "the saved state carries the ARA data");

        // The worker dies; its replacement is given the plug-in, the document and the ARA data again.
        sandboxed->supervisor()->sharedChannel()->header().shutdownRequested.store(1);
        for (int i = 0; i < 2000 && (sandboxed->restartCount() < 1 || !sandboxed->supervisor()->hostPort()->isAvailable()) && !sandboxed->hasFailed(); ++i) {
            sandboxed->service();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        check(sandboxed->restartCount() >= 1 && !sandboxed->hasFailed(), "a dead worker is replaced");
        check(play(*plugin, 4800, true) < 1.0e-4f, "and renders the region again");
    }
    {
        // A later run of the project: the saved state, then the document.
        auto later = state;
        later.stateBase64 = saved.toBase64Encoding();
        auto plugin = instantiateSandboxedPlugin(later, false, 48000.0, worker, why, true);
        auto* sandboxed = dynamic_cast<SandboxedPlugin*>(plugin.get());
        check(sandboxed != nullptr, "the saved slot loads again: " + why);
        if (sandboxed == nullptr) return 1;
        juce::MemoryBlock early;
        plugin->getStateInformation(early);
        const auto kept = ara::unpackSlotState(static_cast<const std::uint8_t*>(early.getData()), early.getSize());
        check(!kept.archive.empty(), "a save before the document arrives keeps the ARA data");
        check(sandboxed->setAraDocument(song, why) && play(*plugin, 4800, true) < 1.0e-4f, "it renders: " + why);
    }
    {
        // The coordinator: a song in, the insert told, and the regions it renders marked for the engine to skip.
        using namespace alien::timeline;
        SessionAudioClip clip;
        clip.sampleRate = 48000.0; clip.channels = 2; clip.frames = 48000;
        clip.left.assign(take.getReadPointer(0), take.getReadPointer(0) + 48000);
        clip.right.assign(take.getReadPointer(1), take.getReadPointer(1) + 48000);
        Timeline timeline; timeline.tempo = 120.0; timeline.lengthBars = 8;
        Region region; region.id = 1; region.row = 0; region.length = ticksPerBar;
        Region reversed = region; reversed.id = 2; reversed.start = 2 * ticksPerBar; reversed.reversed = true;
        Region other = region; other.id = 3; other.row = 1;
        timeline.regions = {region, reversed, other};
        const auto audioOf = [&](const Region&) -> const SessionAudioClip* { return &clip; };
        const auto names = [](int) { return std::string("Vocals"); };

        auto plugin = instantiateSandboxedPlugin(state, false, 48000.0, worker, why, true);
        auto* sandboxed = dynamic_cast<SandboxedPlugin*>(plugin.get());
        check(sandboxed != nullptr, "an insert for the coordinator: " + why);
        if (sandboxed == nullptr) return 1;
        check(sandboxed->showEditor(1, why), "the ARA insert opens its window on a clip: " + why);
        const auto files = folder.getChildFile("coordinator");
        {
            ara::Coordinator coordinator(files);
            auto published = timeline;
            juce::String errors;
            coordinator.apply(published, audioOf, {{0, sandboxed}}, names, errors);
            check(errors.isEmpty(), errors);
            check(published.regions[0].araRendered, "the plug-in's region is marked");
            check(!published.regions[1].araRendered, "a reversed region stays with the engine");
            check(!published.regions[2].araRendered, "and so does another track's");
            check(play(*plugin, 4800, true, 0.5f, 0.5f) < 1.0e-4f, "and the plug-in renders it, at the level the engine plays clips");

            // The clip's gain, fades and envelopes are applied to what the plug-in renders.
            auto shaped = timeline;
            shaped.regions[0].gain = 0.5;
            shaped.regions[0].panEnvelope = {{0, 0.5f}};   // half way right: the left side is halved
            coordinator.apply(shaped, audioOf, {{0, sandboxed}}, names, errors);
            check(play(*plugin, 4800, true, 0.125f, 0.25f) < 1.0e-4f, "the clip's gain and pan envelope are applied");
            shaped = timeline;
            shaped.regions[0].fadeIn = ticksPerBeat;   // half a second at 120 bpm
            coordinator.apply(shaped, audioOf, {{0, sandboxed}}, names, errors);
            const auto faded = [&](juce::int64 position) {
                head.at = position;
                block.clear();
                plugin->processBlock(block, midi);
                float worst = 0.0f;
                for (int i = 0; i < block.getNumSamples(); ++i) {
                    const auto at = static_cast<int>(position) + i;
                    const auto level = 0.5f * std::min(1.0f, static_cast<float>(at) / 24000.0f);
                    worst = std::max(worst, std::abs(block.getSample(0, i) - take.getSample(0, at) * level));
                }
                return worst;
            };
            check(faded(4800) < 1.0e-3f && faded(12000) < 1.0e-3f, "a fade-in rises across the rendered clip");
            coordinator.apply(published = timeline, audioOf, {{0, sandboxed}}, names, errors);
            check(play(*plugin, 4800, true, 0.5f, 0.5f) < 1.0e-4f, "and removing it takes the fade away");
            // A crossfade between two rendered clips: the outgoing one plays on past its end, mirroring the incoming one.
            {
                auto crossed = timeline;
                crossed.regions[0].length = ticksPerBeat;             // [0, 24000) samples
                Region incoming = region;
                incoming.id = 4; incoming.start = ticksPerBeat; incoming.crossfade = ticksPerBeat / 2;   // over 12000 samples
                crossed.regions.push_back(incoming);
                coordinator.apply(crossed, audioOf, {{0, sandboxed}}, names, errors);
                check(errors.isEmpty() && crossed.regions[0].araRendered && crossed.regions[3].araRendered, "both sides of a crossfade are rendered " + errors);
                const auto crossfaded = [&](juce::int64 position) {
                    head.at = position;
                    block.clear();
                    plugin->processBlock(block, midi);
                    float worst = 0.0f;
                    for (int i = 0; i < block.getNumSamples(); ++i) {
                        const auto at = static_cast<int>(position) + i;
                        const double x = std::clamp((at - 24000) / 12000.0, 0.0, 1.0) * 1.5707963267948966;
                        const auto in = at >= 24000 ? static_cast<float>(std::sin(x)) * take.getSample(0, at - 24000) : 0.0f;
                        const auto out = at < 24000 ? take.getSample(0, at) : at < 36000 ? static_cast<float>(std::cos(x)) * take.getSample(0, at) : 0.0f;
                        worst = std::max(worst, std::abs(block.getSample(0, i) - 0.5f * (in + out)));
                    }
                    return worst;
                };
                check(crossfaded(4800) < 1.0e-3f && crossfaded(26400) < 1.0e-3f && crossfaded(31200) < 1.0e-3f,
                      "the outgoing clip's tail plays under the incoming clip");
                check(crossfaded(40800) < 1.0e-3f, "and stops where the crossfade ends");
            }
            coordinator.apply(published = timeline, audioOf, {{0, sandboxed}}, names, errors);
            const auto notes = sandboxed->araNotes(1, why);
            check(!notes.empty() && notes.front().duration > 0.0, "its notes come back from the worker: " + why);
            check(files.getNumberOfChildFiles(juce::File::findFiles) == 1, "one file for the one source");
            auto again = timeline;
            coordinator.apply(again, audioOf, {{0, sandboxed}}, names, errors);
            check(again.regions[0].araRendered && errors.isEmpty(), "an unchanged song is marked again");
            plugin.reset();   // the worker maps the files, and not every Windows deletes a mapped one
        }
        check(files.getNumberOfChildFiles(juce::File::findFiles) == 0, "the files go with the coordinator");
    }
    shared.reset();
    check(!folder.getChildFile("ara-11.pcm").existsAsFile(), "the shared audio is removed with its owner");
    folder.deleteRecursively();

    if (failures == 0) std::cout << "Sandboxed ARA passed\n";
    return failures == 0 ? 0 : 1;
}
