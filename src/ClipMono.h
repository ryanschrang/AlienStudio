#pragma once
// A clip's audio mixed to mono, in blocks, for the tools that listen to a clip (tempo, chords). A clip held in memory
// and one that streams from disk give the same samples. Message thread or a worker: it reads the file and allocates.
#include "SessionAudioClip.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace alien {

class ClipMono {
public:
    explicit ClipMono(const SessionAudioClip& source) : clip(source) {
        if (!clip.streamed()) return;
        try { reader = clip.streamSource->open(); } catch (...) {}
    }
    // False when the clip streams from a file that cannot be opened.
    bool ok() const noexcept { return !clip.streamed() || reader != nullptr; }
    // `count` frames from `start`, all inside the clip. False when the file cannot be read.
    bool read(std::size_t start, float* out, std::size_t count) {
        if (!ok() || start > clip.frames || count > clip.frames - start) return false;
        const bool stereo = clip.channels == 2;
        if (!clip.streamed()) {
            for (std::size_t i = 0; i < count; ++i)
                out[i] = stereo ? 0.5f * (clip.sampleAt(0, start + i) + clip.sampleAt(1, start + i)) : clip.sampleAt(0, start + i);
            return true;
        }
        if (stereo) right.resize(std::min(count, block));
        for (std::size_t done = 0; done < count;) {
            const auto part = std::min(count - done, block);
            if (!reader->read(static_cast<std::int64_t>(start + done), out + done, stereo ? right.data() : nullptr, static_cast<int>(part))) return false;
            if (stereo) for (std::size_t i = 0; i < part; ++i) out[done + i] = 0.5f * (out[done + i] + right[i]);
            done += part;
        }
        return true;
    }
private:
    static constexpr std::size_t block = 65536;
    const SessionAudioClip& clip;
    std::unique_ptr<DiskAudioReader> reader;
    std::vector<float> right;
};

} // namespace alien
