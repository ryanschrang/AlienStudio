#include "OnnxStemExport.h"
#include "OnnxStemModel.h"

namespace alien::stem_separation {

FileResult separateWithModel(const juce::File& source, const juce::File& modelFolder, const juce::File& parent,
                             const std::atomic<bool>& cancelled, std::optional<FrameRange> range, const Progress& progress) {
    try {
        model::StemFissionModel network;
        juce::String error;
        if (!network.open(modelFolder, error)) return {{}, error};
        auto result = exportFiles(source, parent,
            [&](const std::vector<float>& mel, const std::vector<float>& spectrum, std::vector<float>& masks) {
                return network.infer(mel, spectrum, masks, error);
            },
            [&] { return cancelled.load(); }, range, progress);
        if (error.isNotEmpty() && !result.cancelled) return {{}, error};
        return result;
    } catch (const std::exception& exception) {
        return {{}, "Stem separation failed: " + juce::String(exception.what())};
    }
}

} // namespace alien::stem_separation
