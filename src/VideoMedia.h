#pragma once
#include "VideoDecoder.h"
#include <memory>
#include <string>

// PARITY-43: the platform's video file support (Windows Media Foundation). Other
// platforms have none: opening fails and muxing says so.
namespace alien::video {

bool supported() noexcept;

// Frames of a video file for the preview, scaled down to at most `maxWidth`.
// Call on the thread that will read them. Nullptr when the file cannot be decoded.
std::unique_ptr<FrameSource> openFile(const std::wstring& path, int maxWidth = 960);

// Writes an MP4 with the pictures of `video` (copied, not re-encoded) and the sound
// of `audioWav` (encoded as AAC); both start at zero. False with `error` set on
// failure or cancellation; a partial `output` is removed.
bool mux(const std::wstring& video, const std::wstring& audioWav, const std::wstring& output,
         const std::atomic<bool>& cancel, std::string& error);

} // namespace alien::video
