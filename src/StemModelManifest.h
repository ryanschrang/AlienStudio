#pragma once
// CONV-02: sidecar contract for a user-supplied, local ONNX model. The app ships neither model weights nor a default
// model. A manifest makes tensor layout, audio rate, chunk size, output order and the model's declared license explicit.
#include "StemSeparation.h"
#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>

namespace alien::stem_separation::model {

struct Manifest {
    juce::String modelFile;
    juce::String inputName;
    juce::String outputName;
    juce::String license;
    juce::String licenseUrl;
    int sampleRate{};
    std::size_t windowFrames{};
    std::size_t overlapFrames{};
    std::array<Stem, stemCount> outputOrder{Stem::drums, Stem::bass, Stem::other, Stem::vocals};
};

struct ManifestResult {
    Status status{Status::invalidInput};
    Manifest manifest;
    juce::String error;
    explicit operator bool() const noexcept { return status == Status::complete; }
};

inline bool readInt(const juce::var& value, int& result) {
    if (!value.isInt()) return false;
    result = static_cast<int>(value);
    return true;
}

inline ManifestResult parse(const juce::var& root) {
    const auto fail = [](const char* message) { return ManifestResult{Status::invalidInput, {}, message}; };
    if (!root.isObject()) return fail("The stem model manifest must be a JSON object.");

    int version = 0, sampleRate = 0, window = 0, overlap = 0;
    if (!readInt(root.getProperty("schemaVersion", {}), version) || version != 1)
        return fail("Unsupported stem model manifest version.");
    const auto modelFile = root.getProperty("modelFile", {}).toString();
    if (modelFile.isEmpty() || modelFile.containsChar('/') || modelFile.containsChar('\\')
        || modelFile == "." || modelFile == ".." || !modelFile.endsWithIgnoreCase(".onnx"))
        return fail("The modelFile must be the name of an ONNX file beside the manifest.");
    const auto inputName = root.getProperty("inputName", {}).toString();
    const auto outputName = root.getProperty("outputName", {}).toString();
    const auto license = root.getProperty("license", {}).toString();
    const auto licenseUrl = root.getProperty("licenseUrl", {}).toString();
    if (inputName.isEmpty() || outputName.isEmpty()) return fail("The ONNX inputName and outputName are required.");
    if (license.isEmpty() || licenseUrl.isEmpty()) return fail("Declare the model's license and a URL to its license terms.");
    if (!readInt(root.getProperty("sampleRate", {}), sampleRate) || sampleRate < 8000 || sampleRate > 192000)
        return fail("The model sampleRate must be between 8000 and 192000 Hz.");
    if (!readInt(root.getProperty("windowFrames", {}), window) || window < 2
        || static_cast<std::size_t>(window) > maxWindowFrames)
        return fail("The model windowFrames is outside the supported range.");
    if (!readInt(root.getProperty("overlapFrames", {}), overlap) || overlap < 1 || overlap >= window)
        return fail("The model overlapFrames must be positive and shorter than its window.");

    const auto inputShape = root.getProperty("inputShape", {});
    const auto outputShape = root.getProperty("outputShape", {});
    if (!inputShape.isArray() || inputShape.size() != 3 || !outputShape.isArray() || outputShape.size() != 4)
        return fail("The model must declare fixed input [1,2,window] and output [1,4,2,window] shapes.");
    const int expectedInput[] = {1, 2, window};
    const int expectedOutput[] = {1, 4, 2, window};
    for (int i = 0; i < 3; ++i) {
        int dimension = 0;
        if (!readInt(inputShape[i], dimension) || dimension != expectedInput[i])
            return fail("The ONNX input shape must be [1,2,windowFrames].");
    }
    for (int i = 0; i < 4; ++i) {
        int dimension = 0;
        if (!readInt(outputShape[i], dimension) || dimension != expectedOutput[i])
            return fail("The ONNX output shape must be [1,4,2,windowFrames].");
    }
    const auto stems = root.getProperty("stems", {});
    if (!stems.isArray() || stems.size() != static_cast<int>(stemCount))
        return fail("Declare the four output stems in tensor order: drums, bass, other and vocals.");
    Manifest manifest{modelFile, inputName, outputName, license, licenseUrl, sampleRate,
                      static_cast<std::size_t>(window), static_cast<std::size_t>(overlap)};
    std::array<bool, stemCount> found{};
    for (int index = 0; index < static_cast<int>(stemCount); ++index) {
        const auto name = stems[index].toString().toLowerCase();
        const std::array<juce::String, stemCount> names{"drums", "bass", "other", "vocals"};
        const auto it = std::find(names.begin(), names.end(), name);
        if (it == names.end()) return fail("A stem name must be drums, bass, other or vocals.");
        const auto stemIndex = static_cast<std::size_t>(std::distance(names.begin(), it));
        if (found[stemIndex]) return fail("Each stem must appear exactly once in the output order.");
        found[stemIndex] = true;
        manifest.outputOrder[static_cast<std::size_t>(index)] = static_cast<Stem>(stemIndex);
    }
    return {Status::complete, std::move(manifest), {}};
}

inline ManifestResult load(const juce::File& file) {
    if (!file.existsAsFile() || file.getSize() <= 0 || file.getSize() > 32 * 1024)
        return {Status::readFailed, {}, "The stem model manifest is missing, empty or larger than 32 KB."};
    juce::var root;
    const auto parsed = juce::JSON::parse(file.loadFileAsString(), root);
    if (parsed.failed()) return {Status::invalidInput, {}, "The stem model manifest is not valid JSON."};
    auto result = parse(root);
    if (!result) return result;
    const auto model = file.getSiblingFile(result.manifest.modelFile);
    if (!model.existsAsFile() || model.getSize() <= 0)
        return {Status::readFailed, {}, "The ONNX model file named by the manifest is missing or empty."};
    return result;
}

} // namespace alien::stem_separation::model
