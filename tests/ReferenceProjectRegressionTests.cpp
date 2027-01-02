// QA-01: end-to-end regressions on the reference projects in examples/. Each one is opened through the
// ProjectController, as File > Open does, and then:
//   - its WAV export is compared with a stored audio fingerprint,
//   - the same song played block by block on the live engine must give the exported samples,
//   - saving and reopening it repeatedly must change neither the file nor the audio,
//   - looping it must repeat the same audio and stop to silence.
// An optimised build (Release CI: main, and pull requests labelled "release") does all of it: three device
// block patterns, ten save cycles, ten minutes of looped audio. A Debug build (every pull request) checks all
// three fingerprints and live playback in one pattern, and saves and loops only the project with recorded
// audio, briefly, because the whole Debug suite runs close to its CI step's time limit.
// RepresentativeProjectTests checks only that the fixtures parse; nothing here replaces that.
//
// The reference projects use built-in synths and four short WAVs only; ReferenceFeatureChecks.h adds the rest
// (drums, Channel Rack, effects, routing, automation, tempo, warping, launching, stems, freeze, other rates).
//
// `--print <examples>` prints the fingerprints, to update the tables after an intended change of sound.
// ReferenceDeterminismChecks.h (LIVE-04) requires bit-for-bit repeats, and can record and compare renders.
#include "CommandEngine.h"
#include "PluginHost.h"
#include "ProjectController.h"
#include "WavExport.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <string_view>
#include <vector>

using namespace alien;

static void require(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}
static void pump(int ms = 10) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

namespace {
constexpr double sampleRate = 48000.0;
constexpr int barFrames120 = 96000;   // one 4/4 bar at 120 BPM
#if defined(NDEBUG)
constexpr bool fullRun = true;
#else
constexpr bool fullRun = false;
#endif

struct Audio {
    std::vector<float> left, right;
    std::size_t frames() const noexcept { return left.size(); }
};

// One window of a fingerprint: the level of each channel in dBFS (RMS), and the loudest sample of either.
struct Window { double left, right, peak; };

double decibels(double value) { return value > 1.0e-6 ? 20.0 * std::log10(value) : -120.0; }

std::vector<Window> fingerprint(const Audio& audio, std::size_t windows) {
    std::vector<Window> out;
    for (std::size_t w = 0; w < windows; ++w) {
        const auto from = audio.frames() * w / windows, to = audio.frames() * (w + 1) / windows;
        double left = 0, right = 0, peak = 0;
        for (auto i = from; i < to; ++i) {
            left += static_cast<double>(audio.left[i]) * audio.left[i];
            right += static_cast<double>(audio.right[i]) * audio.right[i];
            peak = std::max({peak, static_cast<double>(std::abs(audio.left[i])), static_cast<double>(std::abs(audio.right[i]))});
        }
        const auto count = static_cast<double>(std::max<std::size_t>(1, to - from));
        out.push_back({decibels(std::sqrt(left / count)), decibels(std::sqrt(right / count)), decibels(peak)});
    }
    return out;
}

double worstDifference(const std::vector<float>& a, std::size_t aFrom, const std::vector<float>& b, std::size_t bFrom, std::size_t count) {
    require(aFrom + count <= a.size() && bFrom + count <= b.size(), "the compared ranges are inside the audio");
    double worst = 0;
    for (std::size_t i = 0; i < count; ++i) worst = std::max(worst, static_cast<double>(std::abs(a[aFrom + i] - b[bFrom + i])));
    return worst;
}
double worstDifference(const Audio& a, const Audio& b) {
    require(a.frames() == b.frames(), "both renders have the same length, " + juce::String(static_cast<juce::int64>(a.frames()))
            + " and " + juce::String(static_cast<juce::int64>(b.frames())));
    return std::max(worstDifference(a.left, 0, b.left, 0, a.frames()), worstDifference(a.right, 0, b.right, 0, a.frames()));
}

// An engine and controller with one project open, as the app holds them.
struct Session {
    std::unique_ptr<ToneEngine> engine = std::make_unique<ToneEngine>();
    std::unique_ptr<ProjectController> controller;
    juce::String lastStatus;
    int replaced{};   // documents opened; a failed open replaces nothing and leaves the current file as it was
    Session() {
        engine->prepare(sampleRate);
        controller = std::make_unique<ProjectController>(*engine);
        controller->onProjectStatus = [this](const juce::String& text, const juce::String&) { lastStatus = text; };
        controller->onDocumentReplaced = [this] { ++replaced; };
    }
    void waitIdle(const juce::String& what) {
        for (int i = 0; i < 3000 && controller->isBusy(); ++i) pump();
        require(!controller->isBusy(), "timed out: " + what);
    }
    void open(const juce::File& file) {
        const int before = replaced;
        controller->openProject(file);
        waitIdle("opening " + file.getFileName());
        require(replaced == before + 1 && controller->currentFile() == file, "opened " + file.getFileName() + ": " + lastStatus);
        require(!lastStatus.contains("offline"), "all media of " + file.getFileName() + " resolves: " + lastStatus);
        for (int i = 0; i < 5; ++i) pump();
        controller->releaseReplacedAudio();
    }
    void save(const juce::File& file, bool portable = false) {
        bool done = false, ok = false;
        controller->writeProject(file, portable, [&](bool result) { ok = result; done = true; });
        for (int i = 0; i < 3000 && !done; ++i) pump();
        require(done && ok, "saved " + file.getFileName() + ": " + lastStatus);
    }
    // The song the app would render. A project that is only Session scenes is laid out as one, four bars a scene.
    std::shared_ptr<ArrangementPlayback> song() const {
        auto result = controller->captureArrangement();
        auto& timeline = result->timeline;
        if (!timeline.hasRegions()) {
            const auto& doc = controller->document();
            timeline.setLengthBars(doc.sceneCount() * 4);
            for (int scene = 0; scene < doc.sceneCount(); ++scene)
                for (int track = 0; track < doc.trackCount(); ++track)
                    require(timeline.placeBars(track, scene, scene * 4, 4), "a Session scene goes on the Song");
        }
        return result;
    }
};

// What File > Export WAV does for a project without plugins: a copy of the project and song, a fresh engine.
Audio exportSong(const Session& session, int blockFrames = 512) {
    const auto& doc = session.controller->document();
    auto song = session.song();
    auto project = std::make_unique<SessionProjectData>(toProjectData(doc));
    std::vector<std::shared_ptr<const SessionAudioClip>> keepAlive;
    WavExportOptions options;
    options.rackClips = session.controller->rackClipsForExport(keepAlive);
    options.blockFrames = blockFrames;
    DrumSamplePointers drums{};
    for (int t = 0; t < doc.trackCount(); ++t)
        for (int p = 0; p < drumPadCount; ++p) drums[t][p] = doc.tracks[t].drumAssets[p].get();
    std::atomic<bool> never{false};
    juce::String error;
    const juce::TemporaryFile target(".wav");
    const bool rendered = exportArrangementWav(target.getFile(), *project, *song, drums, never, error, nullptr, options);
    require(rendered, "export: " + error);
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(target.getFile().createInputStream().release(), true));
    require(reader != nullptr && reader->sampleRate == sampleRate && reader->numChannels == 2, "the export reads back");
    juce::AudioBuffer<float> samples(2, static_cast<int>(reader->lengthInSamples));
    require(reader->read(&samples, 0, samples.getNumSamples(), 0, true, true), "the export is read whole");
    const auto* left = samples.getReadPointer(0);
    const auto* right = samples.getReadPointer(1);
    return {{left, left + samples.getNumSamples()}, {right, right + samples.getNumSamples()}};
}

// Runs device callbacks of the given sizes, in turn, until `frames` have been played.
Audio play(ToneEngine& engine, std::size_t frames, const std::vector<int>& blocks) {
    Audio out;
    out.left.resize(frames);
    out.right.resize(frames);
    for (std::size_t done = 0, call = 0; done < frames; ++call) {
        const auto count = static_cast<int>(std::min<std::size_t>(static_cast<std::size_t>(blocks[call % blocks.size()]), frames - done));
        float* outputs[]{out.left.data() + done, out.right.data() + done};
        engine.audioDeviceIOCallbackWithContext(nullptr, 0, outputs, 2, count, {});
        done += static_cast<std::size_t>(count);
    }
    return out;
}

// Starts the Song on the session's live engine from the top, looping over its whole length if asked.
void startSong(Session& session, bool loop) {
    auto song = session.song();
    song->timeline.loopEnabled = loop;
    song->timeline.loopStart = 0;
    song->timeline.loopEnd = song->timeline.length();
    auto& engine = *session.engine;
    engine.recording.metronome.store(false);
    engine.patternMode.store(2);
    require(engine.arrangementMailbox.publish(std::shared_ptr<const ArrangementPlayback>(std::move(song))), "the live engine takes the song");
    engine.timelineSeek.store(0);
    engine.playing.store(true);
}

// --- The stored fingerprints -------------------------------------------------------------------------------
struct Reference {
    const char* project;
    std::size_t frames;          // length of the exported song
    std::vector<Window> windows;
};
// A change here means the reference songs sound different. Update only for an intended change (see --print).
const std::vector<Reference>& references() {
    static const std::vector<Reference> table{
        {"production/Production.alienstudio", 16 * barFrames120, {
            {-28.43, -28.43, -15.16}, {-27.97, -27.97, -16.28}, {-28.51, -28.51, -16.00}, {-28.43, -28.43, -15.16},
            {-28.15, -28.15, -15.42}, {-27.73, -27.73, -15.58}, {-28.20, -28.20, -15.90}, {-28.15, -28.15, -15.42},
            {-27.95, -27.95, -14.49}, {-28.20, -28.20, -13.62}, {-27.79, -27.79, -13.66}, {-27.95, -27.95, -14.49},
            {-28.15, -28.15, -15.42}, {-27.73, -27.73, -15.58}, {-28.20, -28.20, -15.90}, {-28.15, -28.15, -15.42},
        }},
        {"live/LivePerformance.alienstudio", 16 * 90000, {
            {-30.61, -30.61, -19.46}, {-30.61, -30.61, -19.46}, {-30.61, -30.61, -19.46}, {-30.61, -30.61, -19.46},
            {-30.31, -30.31, -18.09}, {-30.31, -30.31, -18.09}, {-30.31, -30.31, -18.09}, {-30.31, -30.31, -18.09},
            {-30.92, -30.92, -20.48}, {-30.92, -30.92, -20.48}, {-30.92, -30.92, -20.48}, {-30.92, -30.92, -20.48},
            {-30.31, -30.31, -18.09}, {-30.31, -30.31, -18.09}, {-30.31, -30.31, -18.09}, {-30.31, -30.31, -18.09},
        }},
        {"recording/MultitrackReference.alienstudio", 16 * barFrames120, {
            {-20.24, -20.24, -12.56}, {-20.26, -20.26, -12.56}, {-20.26, -20.26, -12.56}, {-20.26, -20.26, -12.56},
            {-20.26, -20.26, -12.56}, {-20.26, -20.26, -12.56}, {-20.26, -20.26, -12.56}, {-20.26, -20.26, -12.56},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
            {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00}, {-120.00, -120.00, -120.00},
        }},
    };
    return table;
}
// Recorded to 0.01 dB; the tolerance allows for another compiler's rounding, not for an audible change.
constexpr double levelTolerance = 0.05;

std::size_t windowsFor(const Reference& reference) {
    // A window is a bar; the recording reference, whose audio is all in its first two bars, has one a beat.
    return juce::String(reference.project).startsWith("recording") ? 64 : 16;
}

void checkFingerprint(const Reference& reference, const Audio& audio) {
    require(audio.frames() == reference.frames, juce::String(reference.project) + " exports " + juce::String(static_cast<juce::int64>(reference.frames))
            + " frames, not " + juce::String(static_cast<juce::int64>(audio.frames())));
    const auto now = fingerprint(audio, windowsFor(reference));
    require(now.size() == reference.windows.size(), juce::String(reference.project) + " has a stored fingerprint");
    for (std::size_t w = 0; w < now.size(); ++w) {
        const auto& expected = reference.windows[w];
        const auto off = std::max({std::abs(now[w].left - expected.left), std::abs(now[w].right - expected.right),
                                   std::abs(now[w].peak - expected.peak)});
        require(off <= levelTolerance, juce::String(reference.project) + ", window " + juce::String(static_cast<int>(w)) + ": left "
                + juce::String(now[w].left, 2) + " dB, right " + juce::String(now[w].right, 2) + " dB, peak " + juce::String(now[w].peak, 2)
                + " dB; stored " + juce::String(expected.left, 2) + ", " + juce::String(expected.right, 2) + ", " + juce::String(expected.peak, 2));
    }
}

// --- The checks --------------------------------------------------------------------------------------------
void offlineMatchesLive(Session& session, const juce::String& name, const Audio& exported) {
    // The sizes a shared-mode device, a small ASIO buffer and a driver with uneven blocks would ask for.
    std::vector<std::vector<int>> patterns{{441, 480, 128, 511}};
    if (fullRun) patterns.insert(patterns.end(), {{512}, {64}});
    for (const auto& blocks : patterns) {
        session.engine->prepare(sampleRate);
        startSong(session, false);
        const auto live = play(*session.engine, exported.frames(), blocks);
        const auto worst = worstDifference(live, exported);
        require(worst < 3.0e-7, name + ": the live engine at blocks of " + juce::String(blocks.front())
                + " plays what was exported; largest difference " + juce::String(worst, 9));
        session.engine->playing.store(false);
        play(*session.engine, 4096, {512});
    }
}

void repeatedSaveAndLoad(const juce::File& fixture, const juce::File& work, const juce::String& name, const Audio& original) {
    const auto folder = work.getChildFile("repeat-" + fixture.getFileNameWithoutExtension());
    require(fixture.getParentDirectory().copyDirectoryTo(folder), "copy the fixture");
    const auto file = folder.getChildFile(fixture.getFileName());
    juce::String firstSave;
    constexpr int cycles = fullRun ? 10 : 2;
    auto session = std::make_unique<Session>();   // one app instance, saving and reopening again and again
    session->open(file);
    for (int cycle = 0; cycle < cycles; ++cycle) {
        session->save(file);
        const auto text = file.loadFileAsString();
        if (cycle == 0) firstSave = text;
        require(text == firstSave, name + ": save number " + juce::String(cycle + 1) + " writes the same file as the first");
        session->open(file);
    }
    require(worstDifference(exportSong(*session), original) == 0.0, name + " sounds the same after repeated saves and reopens");

    // Save portable, lose the original folder, and open the copy.
    const auto portable = work.getChildFile("portable-" + fixture.getFileNameWithoutExtension());
    require(portable.createDirectory().wasOk(), "portable folder");
    const auto moved = portable.getChildFile(fixture.getFileName());
    session->save(moved, true);
    session = nullptr;
    require(folder.deleteRecursively(), "remove the original folder");
    Session reopened;
    reopened.open(moved);
    require(worstDifference(exportSong(reopened), original) == 0.0, name + ": a portable copy sounds the same without the original");
}

// Loops the Song for a long stretch of audio. The first pass starts from silence; from the second on each
// pass also carries the previous one's releases, so passes are compared with the second. A stuck note, a voice
// that is never freed or a position that drifts makes a later pass differ.
void longPlayback(Session& session, const juce::String& name, const Audio& exported) {
    const auto length = exported.frames();
    // Three passes are the fewest that compare a later pass with the second.
    const auto passes = fullRun ? static_cast<int>(std::ceil(600.0 * sampleRate / static_cast<double>(length))) : 3;
    session.engine->prepare(sampleRate);
    startSong(session, true);
    const auto first = play(*session.engine, length, {512});
    require(worstDifference(first, exported) < 3.0e-7, name + ": the first looped pass is the exported song");
    const auto second = play(*session.engine, length, {512});
    double worst = 0;
    for (int pass = 2; pass < passes; ++pass) worst = std::max(worst, worstDifference(play(*session.engine, length, {512}), second));
    require(worst < 1.0e-5, name + ": pass after pass plays the same audio; largest difference " + juce::String(worst, 9));
    for (int t = 0; t < session.controller->document().trackCount(); ++t)
        require(!session.engine->sessionStreamFailed(t) && session.engine->sessionStreamUnderruns(t) == 0, name + ": no stream failed or ran dry");

    session.engine->playing.store(false);
    play(*session.engine, static_cast<std::size_t>(sampleRate * 5), {512});   // releases ring out
    const auto after = play(*session.engine, static_cast<std::size_t>(sampleRate), {512});
    require(fingerprint(after, 1).front().peak < -90.0, name + " is silent after Stop");
    std::cout << "  " << name << ": " << passes << " passes, " << passes * static_cast<double>(length) / sampleRate << " s of audio\n";
}
}   // namespace

#include "ReferenceFeatureChecks.h"
#include "ReferenceDeterminismChecks.h"

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const bool print = argc == 3 && std::string_view(argv[1]) == "--print";
    const bool record = argc == 4 && std::string_view(argv[1]) == "--record";
    const bool compare = argc == 4 && std::string_view(argv[1]) == "--compare";
    require(argc == 2 || print || record || compare, "arguments: [--print | --record <folder> | --compare <folder>] <examples directory>");
    if (record || compare) {
        captures = {record ? Capture::record : Capture::compare, juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(argv[2]))};
        require(captures.folder.createDirectory().wasOk(), "the folder for the renders");
    }
    const auto examples = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String(argv[argc - 1]));
    const auto work = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienReferenceRegression", "", false);
    require(work.createDirectory().wasOk(), "work folder");
    ProjectController::recoveryDirectoryOverride() = work.getChildFile("app-data");   // never the user's autosave or recent list

    for (const auto& reference : references()) {
        const juce::String name(reference.project);
        const auto fixture = examples.getChildFile(name);
        require(fixture.existsAsFile(), "missing fixture " + name);
        Session session;
        session.open(fixture);
        const auto exported = exportSong(session);
        if (print) {
            std::cout << name << " frames " << exported.frames() << '\n';
            for (const auto& w : fingerprint(exported, windowsFor(reference)))
                std::cout << "{" << juce::String(w.left, 2) << ", " << juce::String(w.right, 2) << ", " << juce::String(w.peak, 2) << "},\n";
            continue;
        }
        checkFingerprint(reference, exported);
        require(worstDifference(exportSong(session, 113), exported) == 0.0, name + ": the export does not depend on the render block size");
        std::cout << "PASS: " << name << " matches its fingerprint\n";
        offlineMatchesLive(session, name, exported);
        std::cout << "PASS: " << name << " plays live as it exports\n";
        if (!fullRun && !name.startsWith("recording")) continue;
        repeatedSaveAndLoad(fixture, work, name, exported);
        std::cout << "PASS: " << name << " survives repeated save and load\n";
        longPlayback(session, name, exported);
        std::cout << "PASS: " << name << " plays on in a loop and stops to silence\n";
    }
    if (!print) {
        featureChecks(examples, work);
        determinismChecks(examples, work);
    }
    work.deleteRecursively();
    return 0;
}
