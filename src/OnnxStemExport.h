#pragma once
// PARITY-35: separates one audio file with the downloaded model. Only this pair of files needs ONNX Runtime.
#include "StemFileExport.h"
#include <atomic>
#include <optional>

namespace alien::stem_separation {
// Writes four WAVs into a new folder inside `parent`. Worker thread only.
FileResult separateWithModel(const juce::File& source, const juce::File& modelFolder, const juce::File& parent,
                             const std::atomic<bool>& cancelled, std::optional<FrameRange> range = {}, const Progress& progress = {});
}
