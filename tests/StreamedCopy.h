#pragma once
#include "SessionAudioClip.h"
#include <algorithm>
#include <memory>
// The same audio as a decoded clip, streamed from a pretend disk file. With `good` false the file opens but cannot be read.
namespace alien::test {
struct CopyFile final : DiskAudioFile {
    CopyFile(std::shared_ptr<const SessionAudioClip> source, bool readable)
        : DiskAudioFile(source->sampleRate, source->channels, static_cast<std::int64_t>(source->frames)), clip(std::move(source)), good(readable) {}
    struct Reader final : DiskAudioReader {
        explicit Reader(const CopyFile& f) : file(f) {}
        bool read(std::int64_t start, float* left, float* right, int count) override {
            if (!file.good || start < 0 || start + count > file.frames) return false;
            for (int i = 0; i < count; ++i) {
                const auto at = static_cast<std::size_t>(start + i);
                left[i] = file.clip->sampleAt(0, at);
                if (right != nullptr) right[i] = file.clip->sampleAt(1, at);
            }
            return true;
        }
        const CopyFile& file;
    };
    std::unique_ptr<DiskAudioReader> open() const override { return std::make_unique<Reader>(*this); }
    std::shared_ptr<const SessionAudioClip> clip;
    bool good{};
};
inline std::shared_ptr<SessionAudioClip> streamedCopy(std::shared_ptr<const SessionAudioClip> source, bool good = true) {
    auto made = std::make_shared<SessionAudioClip>();
    made->sampleRate = source->sampleRate; made->channels = source->channels; made->frames = source->frames;
    made->streamSource = std::make_shared<CopyFile>(std::move(source), good);
    return made;
}
} // namespace alien::test
