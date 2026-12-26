// PARITY-38: a crossfade between two clips an ARA plug-in renders, through export and through freeze. Neither reuses
// the live plug-in: each restores the racks into a fresh host on a fresh engine, gives a fresh coordinator the song
// before the first prepare, and renders offline (MainComponent's export and freeze). The outgoing clip's tail must be
// in the file. Arguments: the worker, the folder ARA_Examples was built in, the configuration.
#include "AraCoordinator.h"
#include "PluginHost.h"
#include "PluginScan.h"
#include "SandboxPlugin.h"
#include "ToneEngine.h"
#include "WavExport.h"

#include <cmath>
#include <iostream>

using namespace alien;

static int failures = 0;
static void check(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

// Renders the song the way the app does and returns the file's left channel, or nothing.
static std::vector<float> render(const juce::File& worker, const PluginState& plugin, const SessionAudioClip& clip, bool freeze) {
    using namespace alien::timeline;
    const juce::String what = freeze ? "freeze: " : "export: ";
    auto project = std::make_unique<SessionProjectData>();
    project->bpm = 120;
    project->plugins[0].effects = {plugin};
    auto song = std::make_unique<ArrangementPlayback>();
    auto& t = song->timeline;
    t.setLengthBars(1); t.tempo = 120;
    Region outgoing; outgoing.row = 0; outgoing.source = 0; outgoing.length = ticksPerBeat;               // samples [0, 24000)
    Region incoming = outgoing; incoming.start = ticksPerBeat; incoming.length = 2 * ticksPerBeat;        // from 24000, the take again
    incoming.crossfade = ticksPerBeat / 2;                                                                 // over 12000 samples
    check(t.place(outgoing) && t.place(incoming), what + "the two clips are placed");
    song->clips[0][0].audio = &clip;
    project->timeline = t;
    check(project->valid(), what + "the project is one the app could hold");

    auto engine = std::make_unique<ToneEngine>();
    engine->prepare(48000);
    PluginHost host(*engine->plugins, juce::File{});
    host.sandboxWorker = worker;
    std::vector<PluginRackState> racks(project->plugins.size());
    racks[0] = project->plugins[0];
    auto errors = host.restore(racks, {}, ReturnRacks{}, 48000);
    std::vector<ara::Coordinator::Insert> inserts;
    for (const auto& insert : host.araInserts()) inserts.push_back({insert.track, insert.plugin});
    check(errors.isEmpty() && inserts.size() == 1, what + "the render's host loads the ARA insert " + errors);
    if (inserts.size() != 1) return {};

    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("AlienAraExportTests-" + juce::String(juce::Random::getSystemRandom().nextInt(1000000)));
    std::vector<float> left;
    {
        ara::Coordinator coordinator(folder);
        coordinator.apply(*song, inserts, [](int) { return std::string("Vocals"); }, errors);
        check(errors.isEmpty() && song->timeline.regions.size() == 2 && song->timeline.regions[0].araRendered && song->timeline.regions[1].araRendered,
              what + "the plug-in takes both clips " + errors);

        WavExportOptions options;
        if (freeze) { options.freezeTrack = 0; options.toTick = ticksPerBar; }
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-ara-crossfade", ".wav");
        juce::String error; std::atomic<bool> never{false}; DrumSamplePointers noDrums{};
        const bool rendered = exportArrangementWav(file, *project, *song, noDrums, never, error, engine.get(), options);
        check(rendered, what + "it renders: " + error);
        juce::WavAudioFormat format;
        auto stream = rendered ? file.createInputStream() : nullptr;
        if (std::unique_ptr<juce::AudioFormatReader> reader{stream ? format.createReaderFor(stream.release(), true) : nullptr}) {
            juce::AudioBuffer<float> samples(static_cast<int>(reader->numChannels), static_cast<int>(reader->lengthInSamples));
            reader->read(&samples, 0, samples.getNumSamples(), 0, true, true);
            left.assign(samples.getReadPointer(0), samples.getReadPointer(0) + samples.getNumSamples());
        }
        file.deleteFile();
        host.restore(std::vector<PluginRackState>(racks.size()), {}, ReturnRacks{}, 48000);   // the worker lets go of the shared audio
    }
    folder.deleteRecursively();
    return left;
}

int main(int argc, char** argv) {
    if (argc < 4) { std::cerr << "usage: SandboxAraExportTests <worker> <ara build folder> <configuration>\n"; return 2; }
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
    const auto description = types[0]->createXml();
    const PluginState state(description ? description->toString() : juce::String{}, {});   // the constructor gives it its instance id

    // One second of a sine that never repeats at the clips' offsets, so a clip in the wrong place shows.
    SessionAudioClip clip;
    clip.sampleRate = 48000.0; clip.channels = 2; clip.frames = 48000;
    clip.left.resize(48000); clip.right.resize(48000);
    for (std::size_t i = 0; i < 48000; ++i) clip.left[i] = clip.right[i] = 0.25f * std::sin(static_cast<float>(i) * 0.0576f);

    // What the track holds: the outgoing clip, then its tail falling on the equal-power curve under the incoming clip.
    const auto expected = [&](int at) {
        const double x = std::clamp((at - 24000) / 12000.0, 0.0, 1.0) * 1.5707963267948966;
        const float in = at >= 24000 ? static_cast<float>(std::sin(x)) * clip.left[static_cast<std::size_t>(at - 24000)] : 0.0f;
        const float out = at < 24000 ? clip.left[static_cast<std::size_t>(at)] : at < 36000 ? static_cast<float>(std::cos(x)) * clip.left[static_cast<std::size_t>(at)] : 0.0f;
        return timeline::audioClipLevel * (in + out);
    };
    for (const bool freeze : {false, true}) {
        const juce::String what = freeze ? "freeze: " : "export: ";
        const auto left = render(worker, state, clip, freeze);
        check(left.size() >= 60000, what + "the file covers the clips");
        if (left.size() < 60000) continue;
        // The file's level is the track's path to the file (fader and pan law for an export, none for a freeze): one
        // constant, taken from the loudest sample of the outgoing clip on its own.
        int loudest = 2400;
        for (int i = 2400; i < 21600; ++i)
            if (std::abs(expected(i)) > std::abs(expected(loudest))) loudest = i;
        const float scale = left[static_cast<std::size_t>(loudest)] / expected(loudest);
        check(scale > 0.1f && scale < 2.0f, what + "the outgoing clip is in the file (level " + juce::String(scale) + ")");
        const auto worst = [&](int from, int to) {
            float most = 0.0f;
            for (int i = from; i < to; ++i) most = std::max(most, std::abs(left[static_cast<std::size_t>(i)] - scale * expected(i)));
            return most;
        };
        const float limit = 2.0e-3f;
        check(worst(1200, 23400) < limit, what + "the outgoing clip plays before the crossfade (off by " + juce::String(worst(1200, 23400)) + ")");
        check(worst(24600, 35400) < limit, what + "its tail plays under the incoming clip, on the crossfade curve (off by " + juce::String(worst(24600, 35400)) + ")");
        check(worst(36600, 59000) < limit, what + "and the incoming clip plays on alone after it (off by " + juce::String(worst(36600, 59000)) + ")");
    }

    if (failures == 0) std::cout << "Sandboxed ARA export and freeze passed\n";
    return failures == 0 ? 0 : 1;
}
