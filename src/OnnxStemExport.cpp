#include "OnnxStemExport.h"
#include "OnnxStemModel.h"

namespace alien::stem_separation {

FileResult separateWithModel(const juce::File& source, const juce::File& modelFolder, const juce::File& parent,
                             const std::atomic<bool>& cancelled, std::optional<FrameRange> range, const Progress& progress) {
    try {
        model::SpleeterModel spleeter;
        juce::String error;
        if (!spleeter.open(modelFolder, error)) return {{}, error};
        auto result = exportFiles(source, parent,
            [&](const Magnitude& mix, Estimates& estimates) { return spleeter.infer(mix, estimates, error); },
            [&] { return cancelled.load(); }, range, progress);
        if (error.isNotEmpty() && !result.cancelled) return {{}, error};
        return result;
    } catch (const std::exception& exception) {
        return {{}, "Stem separation failed: " + juce::String(exception.what())};
    }
}

} // namespace alien::stem_separation
