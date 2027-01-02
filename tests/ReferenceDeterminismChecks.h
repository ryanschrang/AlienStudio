#pragma once
// LIVE-04: the safety net for running the engine on several cores. The reference projects, and versions of them that
// put work on every kind of rack, must give the same samples bit for bit each time they are rendered or played, from
// separately opened sessions and fresh engines. Included by ReferenceProjectRegressionTests.cpp after its helpers.
//
// `--record <folder> <examples>` also writes every render as raw 32-bit float, and `--compare <folder> <examples>`
// requires the same bits as recorded. Record before a change to the engine and compare after it, with the same build
// configuration on the same PC: nothing is stored in the repository, as the last bits differ between compilers.
namespace {
enum class Capture { off, record, compare };
struct Captures { Capture mode{Capture::off}; juce::File folder; };
Captures captures;

// Float samples as one block of bytes, left then right.
juce::MemoryBlock bits(const Audio& audio) {
    juce::MemoryBlock out;
    out.append(audio.left.data(), audio.left.size() * sizeof(float));
    out.append(audio.right.data(), audio.right.size() * sizeof(float));
    return out;
}

void capture(const juce::String& name, const Audio& audio) {
    if (captures.mode == Capture::off) return;
    const auto file = captures.folder.getChildFile(juce::File::createLegalFileName(name) + ".f32");
    const auto now = bits(audio);
    if (captures.mode == Capture::record) {
        require(file.replaceWithData(now.getData(), now.getSize()), "recorded " + file.getFileName());
        return;
    }
    juce::MemoryBlock before;
    require(file.loadFileAsData(before), "a recording of " + name + " is in the folder");
    require(before == now, name + " differs from what was recorded");
    std::cout << "  same bits as recorded: " << name << '\n';
}

// The first frame where two renders differ, or -1 when they are the same bit for bit.
juce::int64 firstDifference(const Audio& a, const Audio& b) {
    if (a.frames() != b.frames()) return static_cast<juce::int64>(std::min(a.frames(), b.frames()));
    for (std::size_t i = 0; i < a.frames(); ++i)
        if (std::memcmp(&a.left[i], &b.left[i], sizeof(float)) != 0 || std::memcmp(&a.right[i], &b.right[i], sizeof(float)) != 0)
            return static_cast<juce::int64>(i);
    return -1;
}
void requireSameBits(const Audio& a, const Audio& b, const juce::String& what) {
    const auto at = firstDifference(a, b);
    require(at < 0, what + ": not the same bits, from frame " + juce::String(at) + ", largest difference "
            + juce::String(a.frames() == b.frames() ? worstDifference(a, b) : -1.0, 9));
}

Audio floatRender(const Session& session, int blockFrames = 512) {
    const juce::TemporaryFile target(".wav");
    WavExportOptions options;
    options.toTick = shortSong;
    options.blockFrames = blockFrames;
    options.file.bitDepth = 32;
    render(session, target.getFile(), options);
    return readWav(target.getFile(), sampleRate);
}

// The first two bars on a fresh engine's device callback, with uneven block sizes.
Audio floatPlay(Session& session, const juce::String& name) {
    auto& engine = *session.engine;
    engine.playing.store(false);
    engine.renderStreamsDeterministically();
    engine.prepare(sampleRate);
    const auto host = loadDevices(engine, *session.controller, sampleRate, true);
    session.controller->publishArrangement();
    session.waitIdle("preparing " + name);
    engine.recording.metronome.store(false);
    engine.patternMode.store(2);
    engine.timelineSeek.store(0);
    engine.playing.store(true);
    const auto frames = static_cast<std::size_t>(exportFrameCount(session.controller->document().timeline.tempoMap(), 0, shortSong, sampleRate));
    auto out = play(engine, frames, {441, 480, 128, 511});
    engine.playing.store(false);
    play(engine, 4096, {512});
    return out;
}

// Two bars of each reference project as it is on disk, exported and played from two separately opened sessions.
void referencesRepeat(const juce::File& examples) {
    for (const auto& reference : references()) {
        const juce::String name(reference.project);
        const auto fixture = examples.getChildFile(name);
        const auto twoBars = [&](Audio& exported, Audio& live) {
            Session session;
            session.open(fixture);
            if (!session.controller->document().timeline.hasRegions()) return false;   // a Session-only project
            exported = floatRender(session);
            live = floatPlay(session, name);
            return true;
        };
        Audio exported, live, exportedAgain, liveAgain;
        if (!twoBars(exported, live)) {
            // The Session-only project: its whole export, laid out on the Song by exportSong().
            Session first, second;
            first.open(fixture);
            second.open(fixture);
            exported = exportSong(first);
            requireSameBits(exportSong(second), exported, name + ", exported from two sessions");
            capture(name + " export", exported);
            continue;
        }
        require(twoBars(exportedAgain, liveAgain), name + " opens again");
        requireSameBits(exportedAgain, exported, name + ", exported from two sessions");
        requireSameBits(liveAgain, live, name + ", played on two engines");
        capture(name + " export", exported);
        capture(name + " live", live);
    }
    std::cout << "PASS: the reference projects render the same bits twice\n";
}

// Production's first two bars on the Song, with nothing else on its racks yet.
void shortProduction(Session& session, const juce::File& examples) {
    session.open(examples.getChildFile("production/Production.alienstudio"));
    std::vector<std::uint32_t> ids;
    for (const auto& region : session.controller->document().timeline.regions) ids.push_back(region.id);
    run(session, cmd::DeleteSongClips{ids}, "clear the Song");
    for (int t = 0; t < 4; ++t) run(session, cmd::PlaceSongClip{t, 0, 0, shortSong}, "place a two-bar clip");
}

// Exported twice from the session that built it, then once from a second session that opens it from disk.
// Returns the names of the renders that differ, empty when all three are the same bits.
juce::String repeats(Session& session, const juce::File& work, const juce::String& name, Audio& first) {
    first = floatRender(session);
    juce::String differing;
    if (firstDifference(floatRender(session), first) >= 0) differing << "two exports from one session; ";
    const auto file = work.getChildFile(juce::File::createLegalFileName(name) + ".alienstudio");
    session.save(file);
    Session second;
    second.open(file);
    if (firstDifference(floatRender(second), first) >= 0) differing << "the project opened again; ";
    return differing;
}

// Every stock effect, five on each of Production's four tracks. A batch that does not repeat is taken apart, one
// effect at a time, so the failure names the effect.
void everyStockEffect(const juce::File& examples, const juce::File& work) {
    constexpr int perTrack = 5, perBatch = 4 * perTrack;
    // All but the External Audio Effect: it plays through outboard hardware, so an offline export refuses it.
    std::vector<int> offline;
    for (int i = 0; i < static_cast<int>(stock::catalog.size()); ++i)
        if (juce::String(stock::catalog[static_cast<std::size_t>(i)].id) != "external") offline.push_back(i);
    const int effects = static_cast<int>(offline.size());
    juce::StringArray different;
    for (int from = 0; from < effects; from += perBatch) {
        Session session;
        shortProduction(session, examples);
        const auto dry = floatRender(session);
        for (int i = from; i < std::min(effects, from + perBatch); ++i)
            run(session, cmd::InsertDevice{RackStage::track, (i - from) / perTrack, (i - from) % perTrack, stockDevice(offline[static_cast<std::size_t>(i)])}, "stock effect");
        Audio wet;
        const auto name = "stock effects " + juce::String(from);
        const auto batch = repeats(session, work, name, wet);
        require(firstDifference(wet, dry) >= 0, name + " change the export");
        capture(name, wet);
        if (batch.isEmpty()) continue;
        for (int i = from; i < std::min(effects, from + perBatch); ++i) {
            Session alone;
            shortProduction(alone, examples);
            const int effect = offline[static_cast<std::size_t>(i)];
            run(alone, cmd::InsertDevice{RackStage::track, 0, 0, stockDevice(effect)}, "one stock effect");
            Audio ignored;
            const auto result = repeats(alone, work, "effect " + juce::String(effect), ignored);
            if (result.isNotEmpty()) different.add(juce::String(stock::catalog[static_cast<std::size_t>(effect)].name) + " (" + result + ")");
        }
        if (different.isEmpty()) different.add(name + " together (" + batch + ")");
    }
    require(different.isEmpty(), "these do not render the same bits twice: " + different.joinIntoString(", "));
    std::cout << "PASS: " << effects << " stock effects render the same bits twice\n";
}

// What decides the order work must be done in: tracks with inserts, a sidechain from one track to another, a bus
// feeding a bus, a return and master effects.
void routedProject(const juce::File& examples, const juce::File& work) {
    Session session;
    shortProduction(session, examples);
    for (int t = 0; t < 4; ++t) {
        run(session, cmd::InsertDevice{RackStage::track, t, 0, stockDevice(0)}, "track EQ");
        run(session, cmd::InsertDevice{RackStage::track, t, 1, stockDevice(1)}, "track compressor");
    }
    run(session, cmd::SetSidechain{RackStage::track, 2, 1, KeySource::track, 0}, "sidechain from track 1");
    run(session, cmd::CreateBus{}, "first bus");
    run(session, cmd::CreateBus{}, "second bus");
    run(session, cmd::InsertDevice{RackStage::bus, 0, 0, stockDevice(3)}, "bus delay");
    run(session, cmd::InsertDevice{RackStage::bus, 1, 0, stockDevice(1)}, "bus compressor");
    run(session, cmd::SetBusOutput{0, 1}, "bus into bus");
    run(session, cmd::SetTrackOutput{1, 0}, "track into the first bus");
    run(session, cmd::SetTrackOutput{2, 1}, "track into the second bus");
    run(session, cmd::CreateReturn{}, "return");
    run(session, cmd::InsertDevice{RackStage::returnTrack, 0, 0, stockDevice(2)}, "return reverb");
    for (int t = 0; t < 4; ++t) run(session, cmd::SetTrackSend{t, 0, 0.5}, "send");
    run(session, cmd::InsertDevice{RackStage::master, 0, 0, stockDevice(1)}, "master compressor");
    run(session, cmd::InsertDevice{RackStage::master, 0, 1, stockDevice(4)}, "master limiter");

    Audio exported;
    const auto differing = repeats(session, work, "routed", exported);
    require(differing.isEmpty(), "the routed project does not render the same bits twice: " + differing);
    requireSameBits(floatRender(session, 113), exported, "the routed project, rendered in blocks of 113");
    const auto live = floatPlay(session, "routed project");
    Session second;
    second.open(work.getChildFile("routed.alienstudio"));
    requireSameBits(floatPlay(second, "routed project"), live, "the routed project, played on two engines");
    capture("routed export", exported);
    capture("routed live", live);
    std::cout << "PASS: sidechain, buses, return and master render the same bits twice\n";
}

void determinismChecks(const juce::File& examples, const juce::File& work) {
    referencesRepeat(examples);
    routedProject(examples, work);
    everyStockEffect(examples, work);
}
}   // namespace
