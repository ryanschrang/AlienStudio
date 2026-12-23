#pragma once
#include "AraDocumentModel.h"
#include "CommandEngine.h"
#include "ProjectController.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

// PARITY-38: the notes an ARA plug-in holds for a Song audio clip, as MIDI clips on a new track. The plug-in gives
// them in seconds of the Song; a clip holds at most 256 steps (16 bars of 4/4), so a long one becomes several.
namespace alien::ara_notes {

struct Converted {
    std::shared_ptr<song_clip::Pasted> clips;   // starts are from `at`; null when no note falls inside the audio clip
    std::int64_t at{};
    int notes{};
    bool truncated{};   // a clip reached its note limit
};

inline Converted convert(const std::vector<ara::Note>& found, const timeline::Region& audio, const timeline::TempoMap& tempo, int row) {
    constexpr std::int64_t step = PianoRollPattern::ticksPerStep;
    constexpr std::int64_t chunk = static_cast<std::int64_t>(PianoRollPattern::maxLoopSteps) * step;
    Converted out;
    out.at = audio.start;
    std::vector<PianoRollPattern> patterns;
    for (std::int64_t from = 0; from < audio.length; from += chunk) {
        PianoRollPattern pattern;
        pattern.loopSteps = static_cast<int>((std::min(chunk, audio.length - from) + step - 1) / step);
        patterns.push_back(std::move(pattern));
    }
    for (const auto& note : found) {
        if (!std::isfinite(note.start) || !std::isfinite(note.duration) || note.duration <= 0.0 || note.pitch < 0 || note.pitch > 127) continue;
        const auto tick = [&](double seconds) { return static_cast<std::int64_t>(std::llround(tempo.tickAfter(0.0, seconds))) - audio.start; };
        const auto start = std::max<std::int64_t>(0, tick(note.start));
        const auto end = std::min(audio.length, tick(note.start + note.duration));
        if (end <= start) continue;
        const auto index = static_cast<std::size_t>(start / chunk);
        const auto local = start % chunk;
        const float velocity = std::isfinite(note.volume) && note.volume > 0.0f ? std::clamp(note.volume, 0.1f, 1.0f) : 0.8f;
        // A note over a clip boundary is cut there.
        if (patterns[index].add(note.pitch, PianoRollPattern::fromTicks(static_cast<int>(local)),
                                PianoRollPattern::fromTicks(static_cast<int>(std::min(end - start, chunk - local))), velocity) == 0)
            out.truncated = true;
        else ++out.notes;
    }
    if (out.notes == 0) return out;
    out.clips = std::make_shared<song_clip::Pasted>();
    for (std::size_t i = 0; i < patterns.size(); ++i) {
        if (patterns[i].notes.empty()) continue;
        timeline::Region region;
        region.id = static_cast<std::uint32_t>(i + 1);
        region.row = row;
        region.source = -1;   // a placement clip belongs to no scene
        region.start = static_cast<std::int64_t>(i) * chunk;
        region.length = std::min(chunk, audio.length - region.start);
        region.clip = i + 1;   // names the entry in `placements`; the paste gives it a library clip of its own
        out.clips->placements[region.clip] = {std::make_shared<const PianoRollPattern>(std::move(patterns[i])), juce::String("Plug-in notes")};
        out.clips->clips.regions.push_back(region);
    }
    return out;
}

// A new track holding the notes under the audio clip's position, as one Undo step. Returns why not, or nothing.
inline juce::String toNewTrack(ProjectController& controller, std::uint32_t regionId, const std::vector<ara::Note>& found) {
    const auto& document = controller.document();
    const auto* audio = document.timeline.find(regionId);
    if (audio == nullptr || audio->isPattern()) return "That audio clip is no longer in the Song.";
    if (!document.canAddTrack()) return "There is no free track for the notes.";
    const int row = document.trackCount();
    const auto converted = convert(found, *audio, controller.songTempo(), row);
    if (converted.clips == nullptr) return "The plug-in found no notes in this clip.";
    command::CommandEngine commands(controller);
    const auto result = commands.batch({command::CreateTrack{}, command::PasteSongClips{converted.clips, converted.at, 0}}, "Notes from plug-in");
    if (!result.ok) return result.error;
    return converted.truncated ? "Some notes were left out: a clip holds at most " + juce::String(static_cast<int>(PianoRollPattern::maxNotes)) + "." : juce::String{};
}

} // namespace alien::ara_notes
