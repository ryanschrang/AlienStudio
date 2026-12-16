#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

namespace alien::stem_separation {
juce::String exportWithOnnx(const juce::File& source, const juce::File& manifest, const juce::File& parent,
                            const std::atomic<bool>& cancelled);
// The same, and where the four stems were written (empty when the separation did not finish).
struct OnnxExportResult { juce::String status; juce::File directory; };
OnnxExportResult exportWithOnnxFolder(const juce::File& source, const juce::File& manifest, const juce::File& parent,
                                      const std::atomic<bool>& cancelled);
}
