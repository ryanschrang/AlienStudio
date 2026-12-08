#pragma once
#include <juce_core/juce_core.h>
#include <atomic>

namespace alien::stem_separation {
juce::String exportWithOnnx(const juce::File& source, const juce::File& manifest, const juce::File& parent,
                            const std::atomic<bool>& cancelled);
}
