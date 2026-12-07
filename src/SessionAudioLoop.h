#pragma once
// Recording an audio loop into a Session clip (T2-05, live looping part 2). The message thread sizes a clip for the
// loop's length and hands this capture to the engine; the engine waits for the next launch boundary, writes the
// track's audio input into the clip for that many frames (later by the device's input and output latency, so the loop
// lines up with what was heard), and on the boundary where the loop ends starts playing the same clip as a loop, so
// it carries on without a gap. The message thread reads the clip only once the capture is done or cancelled.
//
// Overdub (live looping part 3): `source` is a looping clip the track is playing and `clip` a copy of it. On the next
// launch boundary the engine plays the copy in its place from the same frame, then adds the input to the copy for one
// pass of the loop, each input sample at the frame that was playing when it was heard (the device latency earlier), so
// the new layer is heard from the next pass on. If the track stops playing the copy first, the source plays again.
// With `continuous` (part 4) it layers pass after pass until finishRequested, and keeps what it wrote up to then.
#include "SessionAudioClip.h"
#include <atomic>
#include <cstdint>
#include <memory>

namespace alien {

struct SessionLoopCapture {
    enum State : int { waiting, recording, done, cancelled };
    // Set by the message thread before the engine sees the capture, then left alone until it is done or cancelled.
    std::shared_ptr<SessionAudioClip> clip;   // left (and right, in stereo) already `frames` long
    int track{}, scene{}, input{}, quantization{16};
    bool stereo{};
    std::shared_ptr<const SessionAudioClip> source;   // overdub: the loop the copy replaces (kept alive here)
    std::int64_t latency{};                   // samples the writing starts after the boundary
    std::atomic<int> state{waiting};
    std::atomic<bool> cancelRequested{false};
    // Audio thread only.
    std::int64_t sinceStart{};
    std::size_t written{};
    bool playing{};
    std::size_t startFrame{};                 // overdub: the loop's frame on the boundary the overdub began on
    // Overdub until stopped (live looping part 4): layers pass after pass until finishRequested, instead of one pass.
    bool continuous{};
    std::atomic<bool> finishRequested{false};
    std::int64_t finishAt{-1};                // audio thread: the sample the writing ends on, once asked to finish
    // Passes of the loop the input was added to, the last perhaps in part (message thread, once done).
    std::size_t passes() const noexcept { return clip && clip->frames > 0 ? (written + clip->frames - 1) / clip->frames : 0; }
    bool overdub() const noexcept { return source != nullptr; }
};

} // namespace alien
