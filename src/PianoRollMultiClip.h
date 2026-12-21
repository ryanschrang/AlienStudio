#pragma once
// Multi-clip editing (PROD-05): the piano roll edits several Session clips at once. Their notes are
// merged into one pattern for the editor, and each edit is split back into the clips the notes came
// from. A note keeps its clip and its id in that clip, so the engine sees an edit of a playing clip
// as an edit (not a new set of notes); a note added in the editor belongs to the first clip, the one
// that was opened. Only clips with that clip's loop length are merged; clips of another length stay
// ghosts, since a shorter clip repeats and its copies could not be told apart.
//
// The merged pattern has no controller lanes, so this keeps them: each clip's points follow its own notes as they do
// in a single clip (PARITY-06), and commit() remembers each finished gesture so an editor undo or redo restores them.
//
// No JUCE and no audio code. Message thread only.
#include "PianoRollClipboard.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace alien {

struct MultiClipSource {
    int track{}, scene{};
    std::shared_ptr<const PianoRollPattern> pattern;
};

class MultiClipEdit {
public:
    // sources[0] is the clip that was opened. Returns false, and leaves this inactive, unless there are two or
    // more valid clips of the first one's loop length whose notes fit in one pattern (PianoRollPattern::maxNotes).
    bool begin(std::vector<MultiClipSource> sources) {
        end();
        if (sources.size() < 2 || sources[0].pattern == nullptr || !sources[0].pattern->valid()) return false;
        const int loop = sources[0].pattern->loopSteps;
        std::size_t total = 0;
        for (const auto& source : sources) {
            if (source.pattern == nullptr || !source.pattern->valid() || source.pattern->loopSteps != loop) return false;
            total += source.pattern->notes.size();
        }
        if (total > PianoRollPattern::maxNotes) return false;
        auto merged = std::make_shared<PianoRollPattern>();
        merged->loopSteps = loop;
        for (std::size_t s = 0; s < sources.size(); ++s)
            for (std::size_t i = 0; i < sources[s].pattern->notes.size(); ++i) {
                auto note = sources[s].pattern->notes[i];
                const auto id = mergedIdBase + static_cast<std::uint32_t>(merged->notes.size());
                owners.push_back({id, static_cast<int>(s), note.id});
                note.id = id;
                merged->notes.push_back(note);
            }
        // Merged notes have ids from mergedIdBase up; a note the editor adds gets a small one (add() counts up from 1),
        // so a new note can never take the id of a note deleted in the same edit and land in that note's clip.
        if (!merged->valid()) { owners.clear(); return false; }
        combinedPattern = std::move(merged);
        clips = std::move(sources);
        latest = {combinedPattern, owners, {}};
        for (const auto& source : clips) latest.parts.push_back(source.pattern);
        history = {latest};
        return true;
    }
    void end() { clips.clear(); owners.clear(); combinedPattern.reset(); history.clear(); latest = {}; }
    bool active() const noexcept { return clips.size() >= 2 && combinedPattern != nullptr; }
    const std::vector<MultiClipSource>& sources() const noexcept { return clips; }
    // The merged notes, for the editor (empty when inactive).
    const PianoRollPattern& combined() const noexcept { return combinedPattern != nullptr ? *combinedPattern : emptyPianoRoll(); }
    // Which clip (an index into sources()) a note in the editor belongs to: the opened clip for a note it does not know.
    int ownerOf(std::uint32_t id) const noexcept {
        for (const auto& owner : owners) if (owner.combined == id) return owner.source;
        return 0;
    }
    // Splits the editor's notes back into one pattern per clip, in sources() order. A note the editor added gets an
    // id of its own in the opened clip and is remembered, so later edits of it keep that id. Returns false (and
    // changes nothing) when `edited` is not a merged pattern of this edit (another loop length, or invalid), or when
    // the notes or pasted controller points of a clip do not fit in it. Lanes follow from where the last commit()
    // left them, so a whole drag counts as one move.
    bool split(const PianoRollPattern& edited, std::vector<std::shared_ptr<const PianoRollPattern>>& out,
               const PianoRollEditDetails& details = {}) {
        if (!active() || !edited.valid() || edited.loopSteps != combinedPattern->loopSteps) return false;
        // Notes exactly as an earlier gesture left them (editor undo or redo): that state comes back whole, with the
        // points a move replaced and each restored note in its own clip.
        if (details.pasted == nullptr)
            for (auto state = history.rbegin(); state != history.rend(); ++state)
                if (samePianoRollPattern(*state->merged, edited)) {
                    latest = *state;
                    owners = latest.owners;
                    out = latest.parts;
                    return true;
                }
        const auto& from = history.back();
        std::vector<std::shared_ptr<PianoRollPattern>> parts;
        for (std::size_t s = 0; s < clips.size(); ++s) {
            // The editor changes only notes: envelopes and groove stay the clip's own, and so do the controller lanes,
            // which start from the last gesture and follow the notes below.
            auto part = std::make_shared<PianoRollPattern>(*clips[s].pattern);
            part->notes.clear();
            part->controllers = from.parts[s]->controllers;
            parts.push_back(std::move(part));
        }
        auto known = owners;
        for (std::size_t i = 0; i < edited.notes.size(); ++i) {
            auto note = edited.notes[i];
            auto found = std::find_if(known.begin(), known.end(), [&](const Owner& o) { return o.combined == note.id; });
            if (found == known.end()) {
                // New in the editor: a fresh id in the opened clip, unused by its notes and by every other new note.
                std::uint32_t fresh = 0;
                for (const auto& o : known) if (o.source == 0) fresh = std::max(fresh, o.original);
                // Original IDs can reach UINT32_MAX in a valid saved pattern.
                // Wrap past zero and skip IDs already reserved for this clip,
                // including notes allocated earlier in this same split.
                bool available = false;
                for (std::size_t tries = 0; tries <= known.size(); ++tries) {
                    if (++fresh == 0) ++fresh;
                    if (std::none_of(known.begin(),known.end(),[fresh](const Owner& o) { return o.source == 0 && o.original == fresh; })) {
                        available = true; break;
                    }
                }
                if (!available) return false;
                known.push_back({note.id, 0, fresh});
                found = known.end() - 1;
            }
            auto& part = *parts[static_cast<std::size_t>(found->source)];
            if (part.notes.size() == PianoRollPattern::maxNotes) return false;
            note.id = found->original;
            part.notes.push_back(note);
        }
        for (std::size_t s = 0; s < parts.size(); ++s) followNotes(*from.parts[s], *parts[s], details.scaleTimes);
        // Pasted and duplicated notes are new, so they are all in the opened clip, and so are their points.
        if (details.pasted != nullptr
            && !details.pasted->pasteControllers(*parts[0], *from.parts[0], PianoRollPattern::toTicks(details.pasteStep)))
            return false;
        for (const auto& part : parts) if (!part->valid()) return false;
        std::vector<std::shared_ptr<const PianoRollPattern>> next(parts.begin(),parts.end());
        out = std::move(next);
        owners = std::move(known);
        // Forget notes the editor no longer has, so the list does not grow with every delete.
        std::erase_if(owners, [&](const Owner& o) { return edited.find(o.combined) == nullptr; });
        latest = {std::make_shared<const PianoRollPattern>(edited), owners, out};
        return true;
    }

    // The gesture is finished: later edits follow from here.
    void commit() {
        if (!active()) return;
        std::erase_if(history, [&](const State& s) { return samePianoRollPattern(*s.merged, *latest.merged); });
        history.push_back(latest);
        if (history.size() > historyLimit) history.erase(history.begin());
    }
    // The controller points the selected notes own, each in its own clip, for the editor's Copy and Duplicate. Where
    // two clips have a point on one controller and tick, the first clip's wins.
    std::vector<MidiControllerPoint> selectionControllers(const PianoRollSelection& selection) const {
        std::vector<MidiControllerPoint> points;
        std::vector<std::size_t> under;
        for (std::size_t s = 0; s < latest.parts.size(); ++s) {
            const auto& part = *latest.parts[s];
            for (const auto& point : part.controllers) {
                controllerOwners(part.notes, point.tick, under);
                const bool selected = std::any_of(under.begin(), under.end(), [&](auto i) {
                    return std::any_of(latest.owners.begin(), latest.owners.end(), [&](const Owner& o) {
                        return o.source == static_cast<int>(s) && o.original == part.notes[i].id && selection.contains(o.combined);
                    });
                });
                if (!selected) continue;
                const auto at = std::lower_bound(points.begin(), points.end(), point.key(),
                    [](const auto& p, const auto& key) { return p.key() < key; });
                if (at == points.end() || at->key() != point.key()) points.insert(at, point);
            }
        }
        return points;
    }

private:
    static constexpr std::uint32_t mergedIdBase = 0x40000000u;
    static constexpr std::size_t historyLimit = 128;
    struct Owner { std::uint32_t combined; int source; std::uint32_t original; };
    // The clips as one finished gesture left them, by the merged notes the editor then showed.
    struct State {
        std::shared_ptr<const PianoRollPattern> merged;
        std::vector<Owner> owners;
        std::vector<std::shared_ptr<const PianoRollPattern>> parts;
    };
    std::vector<State> history;
    State latest;
    std::vector<MultiClipSource> clips;
    std::vector<Owner> owners;
    std::shared_ptr<const PianoRollPattern> combinedPattern;
};

} // namespace alien
