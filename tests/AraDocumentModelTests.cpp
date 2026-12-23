// PARITY-38 part 3: the ARA document model built from a Song. No JUCE, no ARA SDK.
#include "AraDocumentModel.h"
#include "AraWire.h"
#include <cmath>
#include <cstdio>
#include <string>

using namespace alien;
using namespace alien::timeline;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-9; }

static Region audio(std::uint32_t id, int row, int scene, std::int64_t start, std::int64_t length) {
    Region r; r.id = id; r.row = row; r.source = scene; r.start = start; r.length = length; return r;
}
// Source key = the scene, so two regions on one scene share a source; 10 seconds at 48 kHz.
static const ara::SourceResolver resolver = [](const Region& r) -> std::optional<ara::SourceInfo> {
    if (r.source < 0 || r.source > 5) return std::nullopt;
    return ara::SourceInfo{static_cast<std::uint64_t>(100 + r.source), "take " + std::to_string(r.source), 48000.0, 480000, 2};
};
static const ara::TrackNamer namer = [](int row) { return "Track " + std::to_string(row + 1); };

int main() {
    Timeline song; song.tempo = 120.0; song.lengthBars = 8;
    song.regions = {audio(1, 0, 0, 0, ticksPerBar), audio(2, 0, 0, 2 * ticksPerBar, ticksPerBar), audio(3, 1, 1, ticksPerBar, 2 * ticksPerBar)};
    const auto doc = ara::buildDocument(song, resolver, namer);

    check(doc.regions.size() == 3, "three playback regions");
    check(doc.sources.size() == 2 && doc.modifications.size() == 2, "regions on one source share it and its modification");
    check(doc.sequences.size() == 2 && doc.sequences[0].name == "Track 1", "one sequence per track, named");
    // 120 bpm, 4/4: a bar is 2 s.
    check(near(doc.regions[0].startInPlayback, 0.0) && near(doc.regions[0].durationInPlayback, 2.0), "region 1 plays 0..2 s");
    check(near(doc.regions[1].startInPlayback, 4.0), "region 2 starts at 4 s");
    check(near(doc.regions[2].startInPlayback, 2.0) && near(doc.regions[2].durationInPlayback, 4.0), "region 3 plays 2..6 s");
    check(doc.excluded.empty(), "nothing excluded");
    check(doc.tempo.size() == 2 && near(doc.tempo[0].seconds, 0.0) && near(doc.tempo[1].seconds, 16.0) && near(doc.tempo[1].quarter, 32.0),
          "tempo entries at the start and end of 8 bars");
    check(doc.bars.size() == 1 && doc.bars[0].numerator == 4, "opening bar signature");

    // Offset into the source; a region that runs past the end of its source is cut to what exists.
    {
        Timeline t = song; t.regions = {audio(1, 0, 0, 0, 8 * ticksPerBar)};
        t.regions[0].audioOffset = 4.0;
        const auto d = ara::buildDocument(t, resolver, namer);
        check(d.regions.size() == 1 && near(d.regions[0].startInModification, 4.0) && near(d.regions[0].durationInModification, 6.0)
              && near(d.regions[0].durationInPlayback, 6.0), "region cut to the 10 s source");
        t.regions[0].audioOffset = 12.0;
        const auto past = ara::buildDocument(t, resolver, namer);
        check(past.regions.empty() && past.excluded.size() == 1 && past.excluded[0].why == ara::Exclusion::outsideSource, "offset past the end is excluded");
    }
    // Tempo changes: 120 bpm for one bar (2 s), then 60 bpm (a bar is 4 s).
    {
        Timeline t = song; t.tempoChanges = {{ticksPerBar, 60.0}}; t.regions = {audio(1, 0, 0, ticksPerBar, ticksPerBar)};
        const auto d = ara::buildDocument(t, resolver, namer);
        check(near(d.regions[0].startInPlayback, 2.0) && near(d.regions[0].durationInPlayback, 4.0), "tempo change stretches the span in seconds");
        check(d.tempo.size() == 3 && near(d.tempo[1].seconds, 2.0) && near(d.tempo[1].quarter, 4.0), "tempo entry at the change");
    }
    // Meter change: 3/4 from bar 2.
    {
        Timeline t = song; t.meterChanges = {{2, 3, 4}};
        const auto d = ara::buildDocument(t, resolver, namer);
        check(d.bars.size() == 2 && near(d.bars[1].quarter, 8.0) && d.bars[1].numerator == 3, "3/4 starts at quarter 8");
    }
    // Regions ARA cannot describe stay Alien Studio's, with a reason each.
    {
        Timeline t = song; t.regions.clear();
        Region warped = audio(1, 0, 0, 0, ticksPerBar); warped.warp.push_back({});
        Region rev = audio(2, 0, 0, 0, ticksPerBar); rev.reversed = true;
        Region pitched = audio(3, 0, 0, 0, ticksPerBar); pitched.transpose = 2;
        Region looped = audio(4, 0, 0, 0, ticksPerBar); looped.loopSource = true;
        Region none = audio(5, 0, 9, 0, ticksPerBar);
        Region midi = audio(6, 0, 0, 0, ticksPerBar); midi.clip = 7;
        Region lane = audio(7, rackRowBase, 0, 0, ticksPerBar);
        Region parked = audio(8, 0, 0, 0, ticksPerBar); parked.version = 2;
        t.regions = {warped, rev, pitched, looped, none, midi, lane, parked};
        const auto d = ara::buildDocument(t, resolver, namer);
        using E = ara::Exclusion;
        const E want[] = {E::warped, E::reversed, E::pitchShifted, E::looped, E::noSource, E::notAudio, E::notAudio, E::parkedVersion};
        check(d.regions.empty() && d.sources.empty() && d.excluded.size() == 8, "all eight excluded, nothing created");
        for (std::size_t i = 0; i < d.excluded.size(); ++i)
            check(d.excluded[i].region == i + 1 && d.excluded[i].why == want[i], "exclusion reason for region " + std::to_string(i + 1));
    }
    // Muted regions stay in the document, flagged.
    {
        Timeline t = song; t.regions = {audio(1, 0, 0, 0, ticksPerBar)}; t.regions[0].muted = true;
        check(ara::buildDocument(t, resolver, namer).regions[0].muted, "muted flag carried");
    }

    // Diffs.
    check(ara::diff(doc, doc).empty(), "no change, empty plan");
    {
        const auto first = ara::diff({}, doc);
        using O = ara::Op;
        check(first.steps.size() == 2 + 2 + 2 + 3, "first build creates 2 sources, 2 modifications, 2 sequences, 3 regions");
        // Creates are root-first: every source before every modification before every sequence before every region.
        std::size_t lastRank = 0; bool ordered = true;
        const auto rank = [](O op) { return op == O::createSource ? 1u : op == O::createModification ? 2u : op == O::createSequence ? 3u : 4u; };
        for (const auto& s : first.steps) { if (rank(s.op) < lastRank) ordered = false; lastRank = rank(s.op); }
        check(ordered, "creates are root-first");
        const auto last = ara::diff(doc, {});
        lastRank = 0; ordered = true;
        const auto drank = [](O op) { return op == O::destroyRegion ? 1u : op == O::destroyModification ? 2u : op == O::destroySource ? 3u : 4u; };
        for (const auto& s : last.steps) { if (drank(s.op) < lastRank) ordered = false; lastRank = drank(s.op); }
        check(last.steps.size() == 9 && ordered, "destroys are leaf-first");
    }
    {
        Timeline t = song; t.regions[1].start += ticksPerBar;              // move region 2
        const auto p = ara::diff(doc, ara::buildDocument(t, resolver, namer));
        check(p.steps.size() == 1 && p.steps[0].op == ara::Op::updateRegion && p.steps[0].id == 2, "a moved region is one update");
        t = song; t.regions[1].row = 3;                                    // region 2 to another track
        const auto q = ara::diff(doc, ara::buildDocument(t, resolver, namer));
        bool destroyed = false, created = false, sequence = false;
        for (const auto& s : q.steps) {
            destroyed |= s.op == ara::Op::destroyRegion && s.id == 2;
            created |= s.op == ara::Op::createRegion && s.id == 2;
            sequence |= s.op == ara::Op::createSequence && s.id == 3;
        }
        check(destroyed && created && sequence, "a region moved to another track is destroyed and created in the new sequence");
        t = song; t.regions.erase(t.regions.begin() + 2);                  // region 3 was alone on source 101 and track 2
        const auto r = ara::diff(doc, ara::buildDocument(t, resolver, namer));
        check(r.steps.size() == 4, "deleting the only region of a source drops region, modification, source and sequence");
        t = song; t.tempo = 90.0;
        check(ara::diff(doc, ara::buildDocument(t, resolver, namer)).musicalContextChanged, "tempo change flags the musical context");
    }

    {   // Part 5: one track's part of the document, which is what its sandbox worker is told.
        const auto one = ara::forTrack(doc, 1);
        check(one.sequences.size() == 1 && one.sequences[0].row == 0 && one.sequences[0].name == "Track 2", "the track's sequence, as row 0");
        check(one.regions.size() == 1 && one.regions[0].id == 3 && one.regions[0].sequence == 0, "only its regions");
        check(one.sources.size() == 1 && one.sources[0].info.key == 101 && one.modifications.size() == 1, "and the sources they use");
        check(one.tempo == doc.tempo && one.bars == doc.bars, "with the whole musical context");
        check(ara::forTrack(doc, 7).regions.empty() && ara::forTrack(doc, 7).sources.empty(), "an empty track has none");

        // It crosses to the worker as bytes, with the files the decoded audio is shared through.
        ara::DocumentMessage message{one, {{101, "C:/temp/take 101.pcm"}}};
        const auto bytes = ara::encodeDocument(message);
        const auto back = ara::decodeDocument(bytes.data(), bytes.size());
        check(back && back->document == one && back->files == message.files, "a document survives the wire");
        for (std::size_t length = 0; length < bytes.size(); ++length)
            if (ara::decodeDocument(bytes.data(), length)) { check(false, "a cut message is refused"); break; }

        // A slot's saved state holds the plug-in's own state and the ARA archive.
        const std::vector<std::uint8_t> plugin{1, 2, 3}, archive{4, 5};
        const auto packed = ara::packSlotState({plugin, archive});
        const auto slot = ara::unpackSlotState(packed.data(), packed.size());
        check(slot.plugin == plugin && slot.archive == archive, "both parts come back");
        const auto plain = ara::unpackSlotState(plugin.data(), plugin.size());
        check(plain.plugin == plugin && plain.archive.empty(), "a state without ARA data is the plug-in's own");
        check(ara::packSlotState({plugin, {}}) == plugin, "and is written as it was");
    }

    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("ARA document model passed");
    return 0;
}
