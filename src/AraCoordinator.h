// PARITY-38 part 5: gives each sandboxed ARA insert its track's part of the song before the song is published to the
// engine, and marks the regions the plug-ins render so the engine leaves them alone. Message thread only.
#pragma once

#include "Arrangement.h"
#include "SandboxPlugin.h"
#include "SessionAudioClip.h"

#include <map>
#include <set>

namespace alien::ara {

class Coordinator {
public:
    // The decoded audio behind a region, or null when there is none.
    using AudioOf = std::function<const SessionAudioClip*(const timeline::Region&)>;
    struct Insert { int track{}; SandboxedPlugin* plugin{}; };

    // `folder` holds the shared audio files while they are in use.
    explicit Coordinator(juce::File folder) : folderForAudio(std::move(folder)) {}
    ~Coordinator() { files.clear(); folderForAudio.deleteFile(); }   // only goes when nothing is left in it

    // The same for a song about to be published or rendered: the engine's own choice of audio for each region.
    void apply(ArrangementPlayback& song, const std::vector<Insert>& inserts, const TrackNamer& nameOf, juce::String& errors) {
        apply(song.timeline, [&](const timeline::Region& r) { return r.row >= 0 && r.row < maxSessionTracks ? song.clipFor(r, static_cast<std::size_t>(r.row)).audio : nullptr; },
              inserts, nameOf, errors);
    }

    // Regions ARA cannot describe (and audio streamed from disk) stay with the engine. A plug-in that cannot take its
    // document keeps none of them either, so the track is still heard.
    void apply(timeline::Timeline& song, const AudioOf& audioOf, const std::vector<Insert>& inserts, const TrackNamer& nameOf, juce::String& errors) {
        if (inserts.empty()) { files.clear(); known.clear(); return; }
        std::map<std::uint64_t, const SessionAudioClip*> clips;
        const auto whole = buildDocument(song, [&](const timeline::Region& r) -> std::optional<SourceInfo> {
            const auto* clip = audioOf(r);
            if (clip == nullptr || clip->streamed() || clip->sliceSource || clip->frames == 0 || clip->left.size() != clip->frames)
                return std::nullopt;
            const auto key = cachedKeyOf(*clip);
            clips.emplace(key, clip);
            return SourceInfo{key, "Audio", clip->sampleRate, static_cast<std::int64_t>(clip->frames), clip->channels};
        }, nameOf);

        std::set<std::uint64_t> used;
        for (const auto& insert : inserts) {
            DocumentMessage message{forTrack(whole, insert.track), {}};
            message.levels = levelsOf(song, message.document, false);
            message.tailLevels = levelsOf(song, message.document, true);
            message.gain = timeline::audioClipLevel;
            bool shared = true;
            for (const auto& source : message.document.sources) {
                const auto key = source.info.key;
                used.insert(key);
                if (files.count(key) == 0)
                    if (auto written = write(key, *clips.at(key))) files[key] = std::move(written);
                if (files.count(key) == 0) { shared = false; break; }
                message.files.push_back({key, files.at(key)->file().getFullPathName().toStdString()});
            }
            juce::String error;
            if (!shared) error = "The audio could not be shared with the ARA plug-in.";
            else if (insert.plugin->araDocument() == encodeDocument(message) || insert.plugin->setAraDocument(message, error)) {
                for (auto& r : song.regions)
                    if (std::any_of(message.document.regions.begin(), message.document.regions.end(), [&](const PlaybackRegion& p) { return p.id == r.id; }))
                        r.araRendered = true;
                continue;
            }
            errors << error << '\n';
        }
        std::erase_if(files, [&](const auto& entry) { return used.count(entry.first) == 0; });
    }

private:
    // What ToneEngine multiplies each of these clips by, so a clip sounds the same whether or not the plug-in renders it.
    static std::vector<RegionLevel> levelsOf(const timeline::Timeline& song, const Document& document, bool tails) {
        using namespace timeline;
        const auto tempo = song.tempoMap();
        const auto seconds = [&](double tick) { return tempo.secondsBetween(0.0, tick); };
        std::vector<RegionLevel> levels;
        for (const auto& played : document.regions) {
            if (played.tail != tails) continue;
            const auto found = std::find_if(song.regions.begin(), song.regions.end(), [&](const Region& r) { return r.id == (played.id & ~tailBit); });
            if (found == song.regions.end() || found->muted) continue;
            const Region& r = *found;
            // A tail plays on from its clip's end, under the crossfade of the clip coming in.
            const Region* next = tails ? crossfadeFollower(song, r) : nullptr;
            if (tails && next == nullptr) continue;
            const auto from = tails ? r.end() : r.start;
            const auto span = tails ? std::min(next->crossfade, next->length) : r.length;
            const auto levelAt = [&](double into) {
                if (tails) {
                    const double content = static_cast<double>(r.offset + r.length) + into;
                    const double level = r.gain * envelopeValue(r.volumeEnvelope, envelopeTick(content, r.volumeLoop), 1.0)
                        * fadeGain(next->crossfadeCurve, 1.0 - into / static_cast<double>(span)) * audioClipLevel;
                    const double pan = envelopeValue(r.panEnvelope, envelopeTick(content, r.panLoop), 0.0);
                    return LevelPoint{seconds(static_cast<double>(from) + into), static_cast<float>(level * (1.0 - std::max(0.0, pan))),
                                      static_cast<float>(level * (1.0 + std::min(0.0, pan)))};
                }
                const double content = static_cast<double>(r.offset) + into;
                double gain = r.gain * envelopeValue(r.volumeEnvelope, envelopeTick(content, r.volumeLoop), 1.0);
                if (r.fadeIn > 0) gain *= fadeGain(r.fadeInCurve, into / static_cast<double>(r.fadeIn));
                if (r.fadeOut > 0) gain *= fadeGain(r.fadeOutCurve, (static_cast<double>(r.length) - into) / static_cast<double>(r.fadeOut));
                if (r.crossfade > 0) gain *= fadeGain(r.crossfadeCurve, into / static_cast<double>(r.crossfade));
                const double level = gain * audioClipLevel, pan = envelopeValue(r.panEnvelope, envelopeTick(content, r.panLoop), 0.0);
                return LevelPoint{seconds(static_cast<double>(r.start) + into), static_cast<float>(level * (1.0 - std::max(0.0, pan))),
                                  static_cast<float>(level * (1.0 + std::min(0.0, pan)))};
            };
            // Sampled every 5 ms, keeping only the points a straight line would miss.
            const double length = static_cast<double>(span);
            const auto steps = std::max(1, static_cast<int>(std::ceil((seconds(static_cast<double>(from + span)) - seconds(static_cast<double>(from))) / 0.005)));
            RegionLevel level;
            auto kept = levelAt(0.0), last = kept;
            level.points.push_back(kept);
            double low[2]{-1.0e30, -1.0e30}, high[2]{1.0e30, 1.0e30};   // the slopes that still pass every point skipped
            for (int i = 1; i <= steps; ++i) {
                const auto next = levelAt(length * i / steps);
                const float now[2]{next.left, next.right}, from[2]{kept.left, kept.right};
                double span = next.seconds - kept.seconds;
                bool straight = true;
                for (int c = 0; c < 2; ++c) {
                    const double slope = (now[c] - from[c]) / span;
                    straight = straight && slope >= low[c] && slope <= high[c];
                }
                if (!straight) {
                    level.points.push_back(last);
                    kept = last;
                    span = next.seconds - kept.seconds;
                    low[0] = low[1] = -1.0e30;
                    high[0] = high[1] = 1.0e30;
                }
                const float anchor[2]{kept.left, kept.right};
                for (int c = 0; c < 2; ++c) {
                    low[c] = std::max(low[c], (now[c] - 1.0e-4 - anchor[c]) / span);
                    high[c] = std::min(high[c], (now[c] + 1.0e-4 - anchor[c]) / span);
                }
                last = next;
            }
            level.points.push_back(last);
            levels.push_back(std::move(level));
        }
        std::sort(levels.begin(), levels.end(), [](const RegionLevel& a, const RegionLevel& b) { return a.points.front().seconds < b.points.front().seconds; });
        return levels;
    }
    // Hashing every sample on every edit would stall the screen, so a clip seen before is recognised by where its audio
    // is and a few of its samples.
    struct Known { const float* left{}; std::size_t frames{}; std::uint64_t sample{}, key{}; };
    std::uint64_t cachedKeyOf(const SessionAudioClip& clip) {
        std::uint64_t sample = 0;
        const auto step = std::max<std::size_t>(1, clip.frames / 1024);
        for (std::size_t i = 0; i < clip.frames; i += step) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &clip.left[i], sizeof bits);
            sample = sample * 31 + bits;
        }
        auto& entry = known[&clip];
        if (entry.left != clip.left.data() || entry.frames != clip.frames || entry.sample != sample)
            entry = {clip.left.data(), clip.frames, sample, keyOf(clip)};
        return entry.key;
    }
    // A source's identity is its audio, so it survives a save, a reload and a renamed file. Every sample counts: two
    // takes can differ in a few of them.
    static std::uint64_t keyOf(const SessionAudioClip& clip) {
        std::uint64_t hash = 1469598103934665603ull;
        const auto mix = [&](std::uint64_t v) { hash = (hash ^ v) * 1099511628211ull; };
        mix(static_cast<std::uint64_t>(clip.sampleRate));
        mix(static_cast<std::uint64_t>(clip.channels));
        mix(clip.frames);
        for (const auto* channel : {&clip.left, &clip.right})
            for (const float sample : *channel) {
                std::uint32_t bits = 0;
                std::memcpy(&bits, &sample, sizeof bits);
                mix(bits);
            }
        return hash >> 1;   // fits the signed number in the file's name
    }
    std::unique_ptr<SharedAudio> write(std::uint64_t key, const SessionAudioClip& clip) const {
        const float* channels[]{clip.left.data(), clip.channels == 2 ? clip.right.data() : clip.left.data()};
        const juce::AudioBuffer<float> view(const_cast<float* const*>(channels), clip.channels, static_cast<int>(clip.frames));
        return SharedAudio::write(folderForAudio, key, view);
    }

    juce::File folderForAudio;
    std::map<std::uint64_t, std::unique_ptr<SharedAudio>> files;
    std::map<const SessionAudioClip*, Known> known;
};

}  // namespace alien::ara
