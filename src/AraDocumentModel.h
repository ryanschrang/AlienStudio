#pragma once
// PARITY-38 part 3, ARA2 (docs/ARA2_HOST_DESIGN.md): the host's model of an ARA document, built from the Song.
// No ARA SDK and no JUCE: this is the part that decides WHAT the plug-in is told. A later slice feeds a Document
// to juce::ARAHostDocumentController (beginEditing, create/update/destroy calls, endEditing).
//
// Mapping (design doc part 2):
//   audio source        one decoded audio file (the caller names it by a stable key)
//   audio modification  one per source for now, so clips that share a source share its edits
//   region sequence     a Session track row
//   playback region     an unwarped audio region on that row
//   musical context     the song's tempo map and meter map
// A region ARA cannot describe stays an ordinary Alien Studio region and is listed in `excluded` with the reason.
#include "Timeline.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace alien::ara {

struct SourceInfo {
    std::uint64_t key{};          // stable across saves; becomes the ARA persistent ID
    std::string name;
    double sampleRate{};
    std::int64_t sampleCount{};
    int channels{};
    bool operator==(const SourceInfo&) const = default;
};

struct Source { SourceInfo info; bool operator==(const Source&) const = default; };
struct Modification { std::uint64_t id{}, sourceKey{}; bool operator==(const Modification&) const = default; };
struct Sequence { int row{}; std::string name; bool operator==(const Sequence&) const = default; };
struct PlaybackRegion {
    std::uint32_t id{};                 // the timeline Region id
    std::uint64_t modification{};
    int sequence{};
    double startInModification{}, durationInModification{};   // seconds into the source
    double startInPlayback{}, durationInPlayback{};            // seconds on the song's timeline
    bool muted{};
    // The outgoing side of a crossfade: a clip playing on past its end. It goes to a renderer of its own, because the
    // host fades it the opposite way to the clip coming in and an instance returns one mixed signal.
    bool tail{};
    bool operator==(const PlaybackRegion&) const = default;
};
// A tail region is its clip's id with this bit set.
inline constexpr std::uint32_t tailBit = 0x80000000u;

// The clip that crossfades in as `left` ends, as ToneEngine chooses it, or null.
inline const timeline::Region* crossfadeFollower(const timeline::Timeline& song, const timeline::Region& left) {
    if (left.muted || left.fadeOut > 0) return nullptr;
    for (const auto& r : song.regions)
        if (r.row == left.row && r.start == left.end() && r.crossfade > 0 && !r.muted && r.version == 0 && !r.isPattern() && r.clip == 0)
            return &r;
    return nullptr;
}

struct TempoEntry { double seconds{}, quarter{}; bool operator==(const TempoEntry&) const = default; };
struct BarSignature { double quarter{}; int numerator{4}, denominator{4}; bool operator==(const BarSignature&) const = default; };

enum class Exclusion : std::uint8_t { notAudio, parkedVersion, warped, reversed, pitchShifted, looped, noSource, outsideSource };
struct Excluded { std::uint32_t region{}; Exclusion why{}; bool operator==(const Excluded&) const = default; };

// A note the plug-in found or the user edited in it, in song seconds (ARA note content).
struct Note {
    double start{}, duration{};
    float frequency{}, volume{};
    std::int32_t pitch{};   // MIDI note number
    std::int32_t unused{};
};

struct Document {
    std::vector<Source> sources;                // ascending by key
    std::vector<Modification> modifications;    // ascending by id
    std::vector<Sequence> sequences;            // ascending by row
    std::vector<PlaybackRegion> regions;        // ascending by id
    std::vector<TempoEntry> tempo;
    std::vector<BarSignature> bars;
    std::vector<Excluded> excluded;             // ascending by region id
    bool operator==(const Document&) const = default;
};

// Names a region's decoded audio, or nothing (a region with no audio behind it). The caller owns the Session lookup.
using SourceResolver = std::function<std::optional<SourceInfo>(const timeline::Region&)>;
// A track's name for its region sequence.
using TrackNamer = std::function<std::string(int row)>;

inline Document buildDocument(const timeline::Timeline& song, const SourceResolver& resolve, const TrackNamer& nameOf) {
    using namespace timeline;
    Document doc;
    const auto tempo = song.tempoMap();
    const auto tickSeconds = [&](std::int64_t tick) { return tempo.secondsBetween(0.0, static_cast<double>(tick)); };

    const auto exclude = [&](const Region& r, Exclusion why) { doc.excluded.push_back({r.id, why}); };
    for (const auto& r : song.regions) {
        if (r.isPattern() || r.clip != 0 || !isTrackRow(r.row)) { exclude(r, Exclusion::notAudio); continue; }
        if (r.version != 0) { exclude(r, Exclusion::parkedVersion); continue; }
        if (!r.warp.empty()) { exclude(r, Exclusion::warped); continue; }
        if (r.reversed) { exclude(r, Exclusion::reversed); continue; }
        if (r.pitchShifted()) { exclude(r, Exclusion::pitchShifted); continue; }
        if (r.loopSource) { exclude(r, Exclusion::looped); continue; }
        const auto info = resolve ? resolve(r) : std::nullopt;
        if (!info || info->sampleRate <= 0.0 || info->sampleCount <= 0) { exclude(r, Exclusion::noSource); continue; }

        const double sourceSeconds = static_cast<double>(info->sampleCount) / info->sampleRate;
        const double start = tickSeconds(r.start);
        // Unwarped audio plays in real time, so the span read from the source is the span played on the timeline.
        const double played = tempo.secondsBetween(static_cast<double>(r.start), static_cast<double>(r.end()));
        const double offset = std::max(0.0, r.audioOffset);
        const double readable = std::min(played, sourceSeconds - offset);
        if (!(readable > 0.0)) { exclude(r, Exclusion::outsideSource); continue; }

        if (std::none_of(doc.sources.begin(), doc.sources.end(), [&](const Source& s) { return s.info.key == info->key; })) {
            doc.sources.push_back({*info});
            doc.modifications.push_back({info->key, info->key});
        }
        if (std::none_of(doc.sequences.begin(), doc.sequences.end(), [&](const Sequence& s) { return s.row == r.row; }))
            doc.sequences.push_back({r.row, nameOf ? nameOf(r.row) : std::string{}});
        doc.regions.push_back({r.id, info->key, r.row, offset, readable, start, readable, r.muted});
        if (const auto* next = crossfadeFollower(song, r); next != nullptr && resolve(*next)) {
            const auto over = std::min(next->crossfade, next->length);
            const double more = std::min(tempo.secondsBetween(static_cast<double>(r.end()), static_cast<double>(r.end() + over)),
                                         sourceSeconds - offset - played);
            if (more > 0.0) doc.regions.push_back({r.id | tailBit, info->key, r.row, offset + played, more, start + played, more, false, true});
        }
    }

    const auto byKey = [](const auto& a, const auto& b) { return a.id < b.id; };
    std::sort(doc.sources.begin(), doc.sources.end(), [](const Source& a, const Source& b) { return a.info.key < b.info.key; });
    std::sort(doc.modifications.begin(), doc.modifications.end(), byKey);
    std::sort(doc.sequences.begin(), doc.sequences.end(), [](const Sequence& a, const Sequence& b) { return a.row < b.row; });
    std::sort(doc.regions.begin(), doc.regions.end(), byKey);
    std::sort(doc.excluded.begin(), doc.excluded.end(), [](const Excluded& a, const Excluded& b) { return a.region < b.region; });

    // Musical context: a tempo entry at the start, at every change and at the end of the song (ARA wants two or more).
    const auto perQuarter = static_cast<double>(ticksPerBeat);
    const auto addTempo = [&](std::int64_t tick) { doc.tempo.push_back({tickSeconds(tick), static_cast<double>(tick) / perQuarter}); };
    addTempo(0);
    for (const auto& c : song.tempoChanges) addTempo(c.tick);
    addTempo(std::max<std::int64_t>(song.length(), 1));
    // Bar signatures: the opening meter, then each change at its bar's start (in quarter notes).
    const auto meters = song.meterMap();
    const auto opening = meters.meterAtBar(0);
    doc.bars.push_back({0.0, opening.numerator, opening.denominator});
    for (const auto& c : song.meterChanges)
        if (c.bar > 0) doc.bars.push_back({static_cast<double>(meters.tickOfBar(c.bar)) / perQuarter, c.numerator, c.denominator});
    return doc;
}

// What the document controller must be told to turn `before` into `after`. Applied in this order inside one
// beginEditing/endEditing pair: destroys leaf-first (regions, modifications, sources, sequences), then creates
// root-first (sources, modifications, sequences, regions), then region updates. The musical context is a
// content-reader answer, not a model object, so a change of it is only flagged.
enum class Op : std::uint8_t { destroyRegion, destroyModification, destroySource, destroySequence,
                               createSource, createModification, createSequence, createRegion, updateRegion };
struct Step { Op op{}; std::uint64_t id{}; bool operator==(const Step&) const = default; };
struct Plan {
    std::vector<Step> steps;
    bool musicalContextChanged{};
    bool empty() const noexcept { return steps.empty() && !musicalContextChanged; }
};

inline Plan diff(const Document& before, const Document& after) {
    Plan plan;
    const auto removed = [&](const auto& was, const auto& now, auto keyOf, Op op) {
        for (const auto& a : was)
            if (std::none_of(now.begin(), now.end(), [&](const auto& b) { return keyOf(b) == keyOf(a); })) plan.steps.push_back({op, static_cast<std::uint64_t>(keyOf(a))});
    };
    const auto added = [&](const auto& was, const auto& now, auto keyOf, Op op) { removed(now, was, keyOf, op); };
    const auto modKey = [](const Modification& m) { return m.id; };
    const auto sourceKey = [](const Source& s) { return s.info.key; };
    const auto seqKey = [](const Sequence& s) { return s.row; };

    // A region whose modification or sequence changed is destroyed and created again: ARA cannot move it.
    const auto moved = [&](const PlaybackRegion& r) {
        const auto old = std::find_if(before.regions.begin(), before.regions.end(), [&](const PlaybackRegion& b) { return b.id == r.id; });
        return old != before.regions.end() && (old->modification != r.modification || old->sequence != r.sequence);
    };
    for (const auto& r : before.regions) {
        const auto now = std::find_if(after.regions.begin(), after.regions.end(), [&](const PlaybackRegion& a) { return a.id == r.id; });
        if (now == after.regions.end() || moved(*now)) plan.steps.push_back({Op::destroyRegion, r.id});
    }
    removed(before.modifications, after.modifications, modKey, Op::destroyModification);
    removed(before.sources, after.sources, sourceKey, Op::destroySource);
    removed(before.sequences, after.sequences, seqKey, Op::destroySequence);
    added(before.sources, after.sources, sourceKey, Op::createSource);
    added(before.modifications, after.modifications, modKey, Op::createModification);
    added(before.sequences, after.sequences, seqKey, Op::createSequence);
    for (const auto& r : after.regions) {
        const auto old = std::find_if(before.regions.begin(), before.regions.end(), [&](const PlaybackRegion& b) { return b.id == r.id; });
        if (old == before.regions.end() || moved(r)) plan.steps.push_back({Op::createRegion, r.id});
        else if (!(*old == r)) plan.steps.push_back({Op::updateRegion, r.id});
    }
    plan.musicalContextChanged = before.tempo != after.tempo || before.bars != after.bars;
    return plan;
}

}  // namespace alien::ara
