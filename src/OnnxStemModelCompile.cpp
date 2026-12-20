// Compile the optional ONNX adapter with the app when the local runtime is enabled.
#include "OnnxStemModel.h"
#include "OnnxStemExport.h"
#include "StemFileExport.h"

namespace alien::stem_separation {

juce::String exportWithOnnx(const juce::File& source, const juce::File& manifest, const juce::File& parent,
                            const std::atomic<bool>& cancelled) {
    return exportWithOnnxFolder(source, manifest, parent, cancelled).status;
}

OnnxExportResult exportWithOnnxFolder(const juce::File& source, const juce::File& manifest, const juce::File& parent,
                                      const std::atomic<bool>& cancelled, std::optional<FrameRange> range) {
    try {
        model::OnnxStemModel model;
        juce::String error;
        if (!model.open(manifest, error)) return {error, {}};
        const auto result = exportFiles(source, parent, model.sampleRate(), model.windowFrames(), model.overlapFrames(),
            [&](const StereoBuffer& input, StemBuffer& output) { return model.infer(input, output, error); },
            [&] { return cancelled.load(); }, range);
        if (error.isNotEmpty()) return {error, {}};
        if (result.error.isNotEmpty()) return {result.error, {}};
        return {"Separated four stems into " + result.directory.getFullPathName(), result.directory};
    } catch (const std::exception& exception) {
        return {"Stem separation failed: " + juce::String(exception.what()), {}};
    }
}

} // namespace alien::stem_separation
