#pragma once
// Recording an audio loop into a Session clip (T2-05, live looping part 2). The message thread sizes a clip for the
// loop's length and hands this capture to the engine; the engine waits for the next launch boundary, writes the
// track's audio input into the clip for that many frames (later by the device's input and output latency, so the loop
// lines up with what was heard), and on the boundary where the loop ends starts playing the same clip as a loop, so
// it carries on without a gap. The message thread reads the clip only once the capture is done or cancelled.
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
    std::int64_t latency{};                   // samples the writing starts after the boundary
    std::atomic<int> state{waiting};
    std::atomic<bool> cancelRequested{false};
    // Audio thread only.
    std::int64_t sinceStart{};
    std::size_t written{};
    bool playing{};
};

} // namespace alien
