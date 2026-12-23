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
