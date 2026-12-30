// AlienDeviceTiming: times the shared playback callback on a real audio device (T1-04 D31,
// measurement gate 2 in docs/UNIVERSAL_TRACKS.md). It plays the capacity report's workloads one
// at a time through the chosen output device, records how long each callback took and how far
// apart callbacks arrived, and prints a Markdown table. The output is muted unless --audible is
// given: the engine still renders everything, the device just receives silence.
//
// The capacity report (RackIntegrationTests --capacity-report) times the same work offline. This
// tool is what measures it against a device's real deadlines.
#include "CallbackTiming.h"
#include "CapacityWorkloads.h"
#include "DiskAudioFile.h"
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <memory>
#include <new>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <avrt.h>
#pragma comment(lib, "avrt.lib")
#endif

// Allocations made on the audio thread while a workload is being recorded (AGENTS.md: none).
static thread_local bool inAudioCallback = false;
static std::atomic<std::size_t> callbackAllocations{0};
static std::atomic<bool> countingAllocations{false};
void* operator new(std::size_t size) {
    if (inAudioCallback && countingAllocations.load(std::memory_order_relaxed)) callbackAllocations.fetch_add(1, std::memory_order_relaxed);
    if (auto* pointer = std::malloc(size == 0 ? 1 : size)) return pointer;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* pointer) noexcept { std::free(pointer); }
void operator delete[](void* pointer) noexcept { std::free(pointer); }
void operator delete(void* pointer, std::size_t) noexcept { std::free(pointer); }
void operator delete[](void* pointer, std::size_t) noexcept { std::free(pointer); }

namespace {

double nowUs() {
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Times the engine's callback and, unless audible, hands the device silence.
class TimedEngine final : public juce::AudioIODeviceCallback {
public:
    explicit TimedEngine(alien::CallbackTimingRecorder& r) : recorder(r) {}
    ToneEngine* engine{};
    bool audible{};
    void audioDeviceIOCallbackWithContext(const float* const* inputs, int inputCount, float* const* outputs, int outputCount,
                                          int samples, const juce::AudioIODeviceCallbackContext& context) override {
        inAudioCallback = true;
        const double start = nowUs();
        if (engine != nullptr) engine->audioDeviceIOCallbackWithContext(inputs, inputCount, outputs, outputCount, samples, context);
        recorder.record(start, nowUs() - start);
        inAudioCallback = false;
        if (!audible || engine == nullptr)
            for (int c = 0; c < outputCount; ++c) if (outputs[c] != nullptr) juce::FloatVectorOperations::clear(outputs[c], samples);
    }
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override { if (engine != nullptr) engine->audioDeviceAboutToStart(device); }
    void audioDeviceStopped() override { if (engine != nullptr) engine->audioDeviceStopped(); }
    void audioDeviceError(const juce::String& message) override { std::cerr << "device error: " << message << '\n'; }
private:
    alien::CallbackTimingRecorder& recorder;
};

struct Options {
    bool list{}, audible{}, inputs{}, offline{}, noteCost{};
    juce::String type, device, plugin, instrument;
    double rate{};
    std::vector<int> buffers;
    double seconds{5.0}, warmup{1.0};
    std::vector<int> workloads;   // indices into alien::capacity::cases(), empty for all
};

std::vector<int> numbers(const std::string& text) {
    std::vector<int> out; std::stringstream in(text); std::string item;
    while (std::getline(in, item, ',')) {
        try { std::size_t used = 0; const int v = std::stoi(item, &used); if (used != item.size()) return {}; out.push_back(v); }
        catch (...) { return {}; }
    }
    return out;
}

std::optional<Options> parse(int argc, char* argv[]) {
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto value = [&]() -> std::optional<std::string> { if (i + 1 >= argc) return std::nullopt; return std::string(argv[++i]); };
        if (arg == "--list") o.list = true;
        else if (arg == "--audible") o.audible = true;
        else if (arg == "--inputs") o.inputs = true;
        else if (arg == "--offline") o.offline = true;
        else if (arg == "--note-cost") o.noteCost = true;
        else if (arg == "--plugin") { const auto v = value(); if (!v) return std::nullopt; o.plugin = *v; }
        else if (arg == "--instrument") { const auto v = value(); if (!v) return std::nullopt; o.instrument = *v; }
        else if (arg == "--type") { const auto v = value(); if (!v) return std::nullopt; o.type = *v; }
        else if (arg == "--device") { const auto v = value(); if (!v) return std::nullopt; o.device = *v; }
        else if (arg == "--rate") { const auto v = value(); if (!v) return std::nullopt; o.rate = std::atof(v->c_str()); if (o.rate <= 0) return std::nullopt; }
        else if (arg == "--buffers") { const auto v = value(); if (!v) return std::nullopt; o.buffers = numbers(*v); if (o.buffers.empty()) return std::nullopt; }
        else if (arg == "--seconds") { const auto v = value(); if (!v) return std::nullopt; o.seconds = std::atof(v->c_str()); if (o.seconds < 0.5 || o.seconds > 600) return std::nullopt; }
        else if (arg == "--warmup") { const auto v = value(); if (!v) return std::nullopt; o.warmup = std::atof(v->c_str()); if (o.warmup < 0 || o.warmup > 60) return std::nullopt; }
        else if (arg == "--workloads") { const auto v = value(); if (!v) return std::nullopt; o.workloads = numbers(*v); if (o.workloads.empty()) return std::nullopt; }
        else return std::nullopt;
    }
    for (const int b : o.buffers) if (b < 16 || b > alien::PluginRuntime::blockSize * 16) return std::nullopt;
    return o;
}

void usage(const std::vector<alien::capacity::Case>& cases) {
    std::cerr << "usage: AlienDeviceTiming [--list] [--type NAME] [--device NAME] [--rate HZ] [--buffers 64,128,...]\n"
                 "                         [--seconds S] [--warmup S] [--workloads 0,1,...] [--audible] [--inputs]\n"
                 "                         [--plugin FILE.vst3] [--instrument FILE.vst3] [--offline] [--note-cost]\n"
                 "  --offline    open no device: call the callback on this thread, one period apart, at --rate and\n"
                 "               --buffers (both required); rows that need a device are skipped\n"
                 "  --note-cost  time what a Channel Rack synth note-on does (reset, setPatch, noteOn), then exit\n"
                 "  --list       list the device types and output devices, then exit\n"
                 "  --type       device type, e.g. \"Windows Audio\" or \"ASIO\" (default: the system default)\n"
                 "  --device     output device name (default: the type's default)\n"
                 "  --rate       sample rate (default: the device's current rate)\n"
                 "  --buffers    buffer sizes to time, one after another (default: the device's current size)\n"
                 "  --seconds    seconds recorded per workload and buffer size (default 5)\n"
                 "  --warmup     seconds played before recording starts (default 1)\n"
                 "  --workloads  which workloads, by number (default: all)\n"
                 "  --audible    send the rendered audio to the device (default: the device plays silence)\n"
                 "  --inputs     also open the type's default input device (two channels), for the input-monitoring\n"
                 "               workload; without it that workload is skipped. With --audible as well, the input is\n"
                 "               played back out loud: a microphone next to the speakers will feed back\n"
                 "  --plugin     a VST3 effect to put on every playing track, for the VST3 workload; without it\n"
                 "               that workload is skipped. It is loaded in this process, with no crash protection\n"
                 "  --instrument a VST3 instrument to play every playing track's MIDI, for the VST3 instrument\n"
                 "               workload; without it that workload is skipped. Loaded as --plugin is\n\nWorkloads:\n";
    for (std::size_t i = 0; i < cases.size(); ++i) std::cerr << "  " << i << "  " << cases[i].name << " (" << cases[i].tracks << " tracks in use)\n";
}

void wait(double seconds) { juce::MessageManager::getInstance()->runDispatchLoopUntil(static_cast<int>(seconds * 1000.0)); }

// Plays on for `seconds`, emptying a recording row's take queues every 10 ms, as the app's recording
// thread does (T1-04 D34); for any other row there is nothing to empty.
void playFor(alien::capacity::Rig& rig, double seconds) {
    const double end = juce::Time::getMillisecondCounterHiRes() + seconds * 1000.0;
    do { wait(0.01); rig.drainTakes(); } while (juce::Time::getMillisecondCounterHiRes() < end);
}

// T1-04 D32: the streamed workload plays a real file from disk. Writes `seconds` of a quiet stereo tone
// as 16-bit, 48 kHz WAV, a block at a time, and returns it as a clip that streams from that file, as a
// long import would.
std::shared_ptr<const alien::SessionAudioClip> writeStreamedClip(const juce::File& file, double seconds, juce::String& error) {
    constexpr double rate = 48000.0;
    constexpr int block = 512;
    const auto frames = static_cast<std::int64_t>(seconds * rate);
    {
        std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
        if (!stream) { error = "cannot create " + file.getFullPathName(); return {}; }
        juce::WavAudioFormat format;
        auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(rate).withNumChannels(2).withBitsPerSample(16));
        if (!writer) { error = "cannot write WAV to " + file.getFullPathName(); return {}; }
        std::array<float, block> left{}, right{};
        for (std::int64_t done = 0; done < frames; done += block) {
            const int count = static_cast<int>(std::min<std::int64_t>(block, frames - done));
            for (int i = 0; i < count; ++i)
                left[static_cast<std::size_t>(i)] = right[static_cast<std::size_t>(i)] =
                    0.1f * static_cast<float>(std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * static_cast<double>(done + i) / rate));
            const float* data[]{left.data(), right.data()};
            if (!writer->writeFromFloatArrays(data, 2, count)) { error = "cannot write " + file.getFullPathName(); return {}; }
        }
        if (!writer->flush()) { error = "cannot finish " + file.getFullPathName(); return {}; }
    }
    auto source = alien::JuceDiskAudioFile::inspect(file, error);
    if (!source) return {};
    auto clip = std::make_shared<alien::SessionAudioClip>();
    clip->sampleRate = source->sampleRate; clip->channels = source->channels;
    clip->frames = static_cast<std::size_t>(source->frames); clip->streamSource = std::move(source);
    if (!clip->valid() || !clip->streamed()) { error = "the streamed clip is not valid"; return {}; }
    return clip;
}

// Audit item D: what RackPlayer::start does to a voice's own synth for each note, timed one call at a time.
// Item E swapped prepare() for allSoundOff(), so each is timed on a synth the note before has left dirty.
void noteOnCost(double rate) {
    constexpr int calls = 20000;
    auto synth = std::make_unique<alien::SynthEngine>();
    const alien::rack::Project project = [] { auto p = alien::rack::Project::createDefault(); p.setInstrumentPreset(0, 9); return p; }();
    const auto patch = project.channels[0].synthPatch();
    float heard = 0;
    std::cout << std::fixed << std::setprecision(3) << "sizeof(SynthEngine) " << sizeof(alien::SynthEngine) << " bytes, "
              << calls << " calls at " << rate << " Hz (mean, including one clock read)\n"
              << "| Call | us |\n| --- | ---: |\n";
    synth->prepare(rate);
    for (const bool prepares : {true, false}) {
        std::array<double, 3> total{};
        for (int n = 0; n < calls; ++n) {
            const double a = nowUs();
            if (prepares) synth->prepare(rate); else synth->allSoundOff();
            const double b = nowUs(); synth->setPatch(patch);
            const double c = nowUs(); synth->noteOn(60, 1.0f);
            const double d = nowUs();
            total[0] += b - a; total[1] += c - b; total[2] += d - c;
            for (int i = 0; i < 16; ++i) heard += synth->nextSample();   // used, so nothing above is optimised away
        }
        std::cout << "| " << (prepares ? "prepare" : "allSoundOff (what a note-on does)") << " | " << total[0] / calls << " |\n";
        if (!prepares) std::cout << "| setPatch | " << total[1] / calls << " |\n| noteOn | " << total[2] / calls << " |\n";
    }
    std::cerr << "(sum " << heard << ")\n";
}

// Audit item D: the same rows with no device, for buffer sizes a device will not open. Each callback is
// called on this thread one period after the one before (spinning in between, so the CPU stays awake).
int runOffline(const Options& o, const std::vector<alien::capacity::Case>& cases, const std::vector<int>& chosen,
               const alien::capacity::Media& media) {
    std::cout << "# Shared playback callback, offline (no device)\n\n" << o.rate << " Hz, " << o.seconds << " s per row, after "
              << o.warmup << " s of warm-up; " << juce::SystemStats::getCpuModel() << "; " << alien::maxSessionTracks
              << " tracks compiled. Callbacks are paced one period apart on a normal thread.\n\n"
              << "| Workload | Tracks in use | Buffer frames | Callbacks | p50 us | p95 us | p99 us | max us | p95 / budget % | Over budget | Callback allocations |\n"
              << "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |\n" << std::fixed << std::setprecision(1);
    // The scheduling class a device's own callback thread asks for, so Windows preempts this one as rarely.
#if defined(_WIN32)
    DWORD mmcssTask = 0;
    if (const HANDLE task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcssTask); task == nullptr)
        std::cerr << "offline: no Pro Audio scheduling; long callbacks may be Windows', not the engine's\n";
    else AvSetMmThreadPriority(task, AVRT_PRIORITY_CRITICAL);
#endif
    int failures = 0;
    for (const int frames : o.buffers) {
        const double periodUs = frames * 1.0e6 / o.rate;
        std::vector<float> left(static_cast<std::size_t>(frames)), right(left.size());
        float* outputs[]{left.data(), right.data()};
        alien::CallbackTimingRecorder recorder(static_cast<std::size_t>(o.seconds * 1.0e6 / periodUs) + 256);
        for (const int index : chosen) {
            const auto& c = cases[static_cast<std::size_t>(index)];
            const bool vst = c.kind == 13 || c.kind == 14;
            if (c.kind == 9 || c.kind == 12 || vst || alien::capacity::monitorsInput(c)) { std::cerr << c.name << ": skipped (needs a device)\n"; continue; }
            auto rig = std::make_unique<alien::capacity::Rig>(o.rate);
            if (const char* failed = alien::capacity::configure(*rig, c, media)) { std::cerr << c.name << ": " << failed << '\n'; ++failures; continue; }
            alien::capacity::begin(*rig, c);
            double due = nowUs();
            const auto play = [&](double seconds) {
                for (auto blocks = static_cast<long long>(seconds * 1.0e6 / periodUs); blocks > 0; --blocks) {
                    while (nowUs() < due) {}
                    const double start = nowUs();
                    due = std::max(due + periodUs, start);
                    inAudioCallback = true;
                    rig->engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, frames, {});
                    recorder.record(start, nowUs() - start);
                    inAudioCallback = false;
                }
            };
            play(o.warmup);
            callbackAllocations.store(0); countingAllocations.store(true);
            recorder.arm();
            play(o.seconds);
            recorder.disarm();
            countingAllocations.store(false);
            const auto s = recorder.summarise(periodUs);
            std::cout << "| " << c.name << " | " << c.tracks << " | " << frames << " | " << s.callbacks << " | " << s.p50 << " | " << s.p95
                << " | " << s.p99 << " | " << s.max << " | " << s.p95BudgetPercent() << " | " << s.overBudget << " | "
                << callbackAllocations.load() << " |" << std::endl;
            if (const char* stopped = alien::capacity::stillPlaying(*rig, c)) { std::cerr << c.name << ": " << stopped << '\n'; ++failures; }
        }
    }
    return failures == 0 ? 0 : 1;
}

void listDevices(juce::AudioDeviceManager& manager) {
    for (auto* type : manager.getAvailableDeviceTypes()) {
        type->scanForDevices();
        std::cout << type->getTypeName() << '\n';
        for (const auto& name : type->getDeviceNames(false)) std::cout << "  " << name << '\n';
    }
}

} // namespace

int main(int argc, char* argv[]) {
    juce::ScopedJuceInitialiser_GUI juceInit;
    auto cases = alien::capacity::cases(static_cast<int>(alien::maxSessionTracks));
    for (const auto& c : alien::capacity::baselineCases()) cases.push_back(c);
    const auto options = parse(argc, argv);
    if (!options) { usage(cases); return 2; }
    for (const int w : options->workloads) if (w < 0 || w >= static_cast<int>(cases.size())) { usage(cases); return 2; }

    if (options->noteCost) { noteOnCost(options->rate > 0 ? options->rate : 48000.0); return 0; }
    if (options->offline) {
        if (options->rate <= 0 || options->buffers.empty()) { usage(cases); return 2; }
        const alien::capacity::Media media;
        std::vector<int> chosen = options->workloads;
        if (chosen.empty()) for (std::size_t i = 0; i < cases.size(); ++i) chosen.push_back(static_cast<int>(i));
        return runOffline(*options, cases, chosen, media);
    }

    juce::AudioDeviceManager manager;
    if (options->list) { listDevices(manager); return 0; }
    if (const auto error = manager.initialise(options->inputs ? 2 : 0, 2, nullptr, true); error.isNotEmpty()) { std::cerr << "cannot open audio: " << error << '\n'; return 1; }
    if (options->type.isNotEmpty()) {
        manager.setCurrentAudioDeviceType(options->type, true);
        if (manager.getCurrentAudioDeviceType() != options->type) { std::cerr << "no device type \"" << options->type << "\" (try --list)\n"; return 1; }
    }
    auto setup = manager.getAudioDeviceSetup();
    if (options->device.isNotEmpty()) setup.outputDeviceName = options->device;
    if (options->rate > 0) setup.sampleRate = options->rate;
    // T1-04 D33: inputs only when asked for (--inputs), the first two of the type's default input device.
    if (options->inputs) { setup.useDefaultInputChannels = false; setup.inputChannels.clear(); setup.inputChannels.setRange(0, 2, true); }
    else { setup.inputDeviceName = {}; setup.useDefaultInputChannels = false; setup.inputChannels.clear(); }
    if (const auto error = manager.setAudioDeviceSetup(setup, true); error.isNotEmpty()) { std::cerr << "cannot open the device: " << error << '\n'; return 1; }
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr) { std::cerr << "no output device is open (try --list)\n"; return 1; }
    auto buffers = options->buffers;
    if (buffers.empty()) buffers.push_back(device->getCurrentBufferSizeSamples());

    alien::capacity::Media media;
    if (!media.valid()) { std::cerr << "workload media could not be built\n"; return 1; }
    std::vector<int> chosen = options->workloads;
    if (chosen.empty()) for (std::size_t i = 0; i < cases.size(); ++i) chosen.push_back(static_cast<int>(i));
    // T1-04 D32: the file the streamed row plays, in the temporary folder, removed when the tool ends.
    // It lasts through warm-up, up to 3 s waiting for the clips to start, and recording, with 2 s to spare.
    std::optional<juce::TemporaryFile> streamedFile;
    if (std::any_of(chosen.begin(), chosen.end(), [&](int i) { return cases[static_cast<std::size_t>(i)].kind == 9; })) {
        streamedFile.emplace(".wav");
        juce::String error;
        media.streamed = writeStreamedClip(streamedFile->getFile(), options->warmup + 3.0 + options->seconds + 2.0, error);
        if (!media.streamed) { std::cerr << "streamed workload: " << error << '\n'; return 1; }
    }
    // T1-04 D36/D37: the VST3s the plugin rows put on every playing track, one instance each: an effect
    // (--plugin) and an instrument (--instrument). The format and the descriptions outlive every rig, so
    // every instance is gone before they are.
    juce::VST3PluginFormat vst3;
    juce::OwnedArray<juce::PluginDescription> effectTypes, instrumentTypes;
    const auto loadVst3 = [&vst3](const juce::String& path, bool instrument, juce::OwnedArray<juce::PluginDescription>& types,
                                  juce::String& name, std::function<std::unique_ptr<juce::AudioProcessor>()>& make) {
        const juce::File file(juce::File::getCurrentWorkingDirectory().getChildFile(path));
        if (!file.exists()) { std::cerr << "no plugin at " << file.getFullPathName() << '\n'; return false; }
        vst3.findAllTypesForFile(types, file.getFullPathName());
        // An effect is the file's first plugin; an instrument the first that says it is one.
        const juce::PluginDescription* chosen = nullptr;
        for (const auto* type : types) if (!instrument || type->isInstrument) { chosen = type; break; }
        if (chosen == nullptr) {
            std::cerr << "no VST3 " << (instrument ? "instrument" : "plugin") << " found in " << file.getFullPathName() << '\n';
            return false;
        }
        name = chosen->name;
        make = [&vst3, chosen]() -> std::unique_ptr<juce::AudioProcessor> {
            juce::String error;
            auto instance = vst3.createInstanceFromDescription(*chosen, 48000.0, alien::PluginRuntime::blockSize, error);
            if (!instance) std::cerr << chosen->name << ": " << error << '\n';
            return instance;   // prepared again at the device's rate when its slot is
        };
        return true;
    };
    if (options->plugin.isNotEmpty() && !loadVst3(options->plugin, false, effectTypes, media.effectName, media.makeEffect)) return 1;
    if (options->instrument.isNotEmpty()
        && !loadVst3(options->instrument, true, instrumentTypes, media.instrumentName, media.makeInstrument)) return 1;
    // T1-04 D35: the folder the disk-recording row writes its takes (and their recovery journals) into,
    // in the temporary folder and removed, with everything in it, when the tool ends.
    struct RemovedAtExit { juce::File folder; ~RemovedAtExit() { if (folder != juce::File()) folder.deleteRecursively(); } } recordings;
    if (std::any_of(chosen.begin(), chosen.end(), [&](int i) { return cases[static_cast<std::size_t>(i)].kind == 12; })) {
        recordings.folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienDeviceTiming takes", {}, false);
        if (!recordings.folder.createDirectory().wasOk()) { std::cerr << "cannot create " << recordings.folder.getFullPathName() << '\n'; return 1; }
        media.recordingFolder = recordings.folder;
    }

    std::cout << "# Shared playback callback on an audio device\n\n"
        << "| Setting | Value |\n| --- | --- |\n"
        << "| Device type | " << device->getTypeName() << " |\n"
        << "| Output device | " << device->getName() << " |\n"
        << "| Sample rate | " << device->getCurrentSampleRate() << " Hz |\n"
        << "| CPU | " << juce::SystemStats::getCpuModel() << ", " << juce::SystemStats::getNumPhysicalCpus() << " cores / "
        << juce::SystemStats::getNumCpus() << " threads |\n"
        << "| OS | " << juce::SystemStats::getOperatingSystemName() << " |\n"
        << "| Build | " << alien::maxSessionTracks << " tracks / " << alien::maxSessionScenes << " scenes compiled |\n"
        << "| Output | " << (options->audible ? "audible" : "muted (rendered, then silenced)") << " |\n"
        << "| Input | " << (options->inputs ? manager.getAudioDeviceSetup().inputDeviceName + ", " + juce::String(device->getActiveInputChannels().countNumberOfSetBits()) + " channels open"
                                             : juce::String("none (input-monitoring rows need --inputs)")) << " |\n"
        << "| Plugin | " << (media.makeEffect ? media.effectName + " (" + options->plugin + ")" : juce::String("none (the VST3 row needs --plugin)")) << " |\n"
        << "| Instrument | " << (media.makeInstrument ? media.instrumentName + " (" + options->instrument + ")"
                                                       : juce::String("none (the VST3 instrument row needs --instrument)")) << " |\n"
        << "| Recorded | " << options->seconds << " s per row, after " << options->warmup << " s of warm-up |\n\n"
        << "Durations are the engine's whole callback, timed inside the device callback. Late: a callback that\n"
        << "started more than 1.5 buffer periods after the one before. Over budget: one that took longer than a\n"
        << "buffer period. Xruns: the device's own count, where the driver reports one. Other desktop activity was\n"
        << "not controlled; one run is an observation on this machine, not a guarantee.\n\n"
        << "| Workload | Tracks in use | Buffer frames | Callbacks | p50 us | p95 us | p99 us | max us | p95 / budget % | Over budget | Late | Longest gap us | Xruns | Callback allocations |\n"
        << "| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |\n"
        << std::fixed << std::setprecision(1);

    int failures = 0;
    std::vector<int> timedSizes;   // a size the device substituted for another is timed once
    for (const int frames : buffers) {
        setup = manager.getAudioDeviceSetup();
        setup.bufferSize = frames;
        if (const auto error = manager.setAudioDeviceSetup(setup, true); error.isNotEmpty()) {
            std::cerr << "buffer size " << frames << " refused: " << error << '\n'; ++failures; continue;
        }
        device = manager.getCurrentAudioDevice();
        if (device == nullptr) { std::cerr << "the device closed\n"; return 1; }
        const int actual = device->getCurrentBufferSizeSamples();
        const double rate = device->getCurrentSampleRate();
        if (actual != frames) std::cerr << "asked for " << frames << " frames, the device uses " << actual << '\n';
        if (std::find(timedSizes.begin(), timedSizes.end(), actual) != timedSizes.end()) {
            std::cerr << actual << " frames already timed; skipped\n"; continue;
        }
        timedSizes.push_back(actual);
        const double periodUs = actual * 1.0e6 / rate;
        alien::CallbackTimingRecorder recorder(static_cast<std::size_t>(options->seconds * rate / std::max(1, actual) * 2.0) + 256);
        TimedEngine timed(recorder);
        timed.audible = options->audible;
        for (const int index : chosen) {
            const auto& c = cases[static_cast<std::size_t>(index)];
            if (alien::capacity::monitorsInput(c) && !options->inputs) { std::cerr << c.name << ": skipped (needs --inputs)\n"; continue; }
            if (c.kind == 13 && !media.makeEffect) { std::cerr << c.name << ": skipped (needs --plugin)\n"; continue; }
            if (c.kind == 14 && !media.makeInstrument) { std::cerr << c.name << ": skipped (needs --instrument)\n"; continue; }
            auto rig = std::make_unique<alien::capacity::Rig>(rate);
            if (const char* failed = alien::capacity::configure(*rig, c, media)) { std::cerr << c.name << ": " << failed << '\n'; ++failures; continue; }
            timed.engine = &rig->engine;
            manager.addAudioCallback(&timed);   // prepares the engine at the device's rate, as the app does
            alien::capacity::begin(*rig, c);   // after: preparing refuses a take asked for before it (D34)
            playFor(*rig, options->warmup);
            // Record only once the row is playing: a streamed clip starts when its first audio is read (D32).
            for (int waited = 0; !alien::capacity::started(*rig, c) && waited < 3000; waited += 10) playFor(*rig, 0.01);
            const int xrunsBefore = device->getXRunCount();
            callbackAllocations.store(0); countingAllocations.store(true);
            recorder.arm();
            playFor(*rig, options->seconds);
            recorder.disarm();
            countingAllocations.store(false);
            const int xrunsAfter = device->getXRunCount();
            playFor(*rig, std::max(0.05, 4.0 * periodUs / 1.0e6));   // a callback inside record() finishes its entry
            const char* stopped = alien::capacity::stillPlaying(*rig, c);
            manager.removeAudioCallback(&timed);
            timed.engine = nullptr;
            // D35: with no callback left to race the writers, the disk takes are finished and checked.
            const char* unfinished = rig->finishDiskTakes();
            const auto s = recorder.summarise(periodUs);
            std::cout << "| " << c.name << " | " << c.tracks << " | " << actual << " | " << s.callbacks << " | " << s.p50 << " | " << s.p95
                << " | " << s.p99 << " | " << s.max << " | " << s.p95BudgetPercent() << " | " << s.overBudget << " | " << s.late << " | "
                << s.maxIntervalUs << " | " << (xrunsBefore < 0 || xrunsAfter < 0 ? std::string("n/a") : std::to_string(xrunsAfter - xrunsBefore))
                << " | " << callbackAllocations.load() << " |" << std::endl;
            if (s.dropped != 0) std::cerr << c.name << ": " << s.dropped << " callbacks arrived with the recorder full\n";
            if (s.callbacks != 0) {   // where a spike fell, so a regular one can be told from a one-off
                std::cerr << c.name << ": longest callback #" << s.longest << " of " << s.callbacks << " ("
                          << s.longest * periodUs / 1000.0 << " ms into the recording)";
                if (!s.overBudgetAt.empty()) {
                    std::cerr << "; over budget at #";
                    for (std::size_t k = 0; k < s.overBudgetAt.size(); ++k) std::cerr << (k ? ", #" : "") << s.overBudgetAt[k];
                }
                std::cerr << '\n';
            }
            if (s.callbacks == 0) { std::cerr << c.name << ": no callbacks arrived\n"; ++failures; }
            if (stopped != nullptr) { std::cerr << c.name << ": " << stopped << '\n'; ++failures; }
            if (unfinished != nullptr) { std::cerr << c.name << ": " << unfinished << '\n'; ++failures; }
        }
    }
    manager.closeAudioDevice();
    return failures == 0 ? 0 : 1;
}
