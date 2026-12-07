#pragma once
// Optional CONV-02 ONNX Runtime adapter. This runs only when a caller invokes it from an offline worker; it is never
// connected to ToneEngine's callback. The user supplies the local model and sidecar manifest.
#if defined(ALIEN_ENABLE_ONNX_STEM_SEPARATION)
#include "StemModelManifest.h"
#include <onnxruntime_cxx_api.h>
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace alien::stem_separation::model {

class OnnxStemModel {
public:
    OnnxStemModel() : environment(ORT_LOGGING_LEVEL_WARNING, "AlienStudio.StemSeparation") {}

    bool open(const juce::File& manifestFile, juce::String& error) {
        session.reset();
        inputTensor.clear();
        const auto loaded = load(manifestFile);
        if (!loaded) { error = loaded.error; return false; }
        const auto modelFile = manifestFile.getSiblingFile(loaded.manifest.modelFile);
        try {
            Ort::SessionOptions options;
            options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
            options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
            options.SetIntraOpNumThreads(1);
            options.SetInterOpNumThreads(1);
#if JUCE_WINDOWS
            auto candidate = std::make_unique<Ort::Session>(environment, modelFile.getFullPathName().toWideCharPointer(), options);
#else
            const auto path = modelFile.getFullPathName().toStdString();
            auto candidate = std::make_unique<Ort::Session>(environment, path.c_str(), options);
#endif
            Ort::AllocatorWithDefaultOptions allocator;
            std::string inputName = loaded.manifest.inputName.toStdString();
            std::string outputName = loaded.manifest.outputName.toStdString();
            if (!hasTensor(*candidate, allocator, true, inputName,
                           {1, 2, static_cast<std::int64_t>(loaded.manifest.windowFrames)})) {
                error = "The ONNX model input name or fixed [1,2,window] float tensor does not match its manifest.";
                return false;
            }
            if (!hasTensor(*candidate, allocator, false, outputName,
                           {1, 4, 2, static_cast<std::int64_t>(loaded.manifest.windowFrames)})) {
                error = "The ONNX model output name or fixed [1,4,2,window] float tensor does not match its manifest.";
                return false;
            }
            const auto count = loaded.manifest.windowFrames;
            std::vector<float> preparedInput(count * 2, 0.0f);
            manifest = loaded.manifest;
            inputTensor = std::move(preparedInput);
            session = std::move(candidate);
            inputNode = std::move(inputName);
            outputNode = std::move(outputName);
            error.clear();
            return true;
        } catch (const Ort::Exception& e) {
            error = "Could not open the ONNX model: " + juce::String(e.what());
        } catch (const std::exception& e) {
            error = "Could not prepare the ONNX model: " + juce::String(e.what());
        }
        session.reset();
        inputTensor.clear();
        return false;
    }

    std::size_t windowFrames() const noexcept { return manifest.windowFrames; }
    std::size_t overlapFrames() const noexcept { return manifest.overlapFrames; }
    int sampleRate() const noexcept { return manifest.sampleRate; }
    bool ready() const noexcept { return session != nullptr; }

    bool infer(const StereoBuffer& input, StemBuffer& output, juce::String& error) {
        if (session == nullptr || input[0].size() != manifest.windowFrames || input[1].size() != manifest.windowFrames) {
            error = "The ONNX model is not open or the input window has the wrong size.";
            return false;
        }
        for (auto& stem : output)
            for (auto& channel : stem)
                if (channel.size() != manifest.windowFrames) {
                    error = "The output buffers do not match the model window size.";
                    return false;
                }
        try {
            const auto count = manifest.windowFrames;
            for (std::size_t frame = 0; frame < count; ++frame) {
                inputTensor[frame] = input[0][frame];
                inputTensor[count + frame] = input[1][frame];
            }
            const std::array<std::int64_t, 3> dimensions{1, 2, static_cast<std::int64_t>(count)};
            const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            auto tensor = Ort::Value::CreateTensor<float>(memory, inputTensor.data(), inputTensor.size(),
                                                           dimensions.data(), dimensions.size());
            const char* inputNames[] = {inputNode.c_str()};
            const char* outputNames[] = {outputNode.c_str()};
            Ort::RunOptions options;
            auto values = session->Run(options, inputNames, &tensor, 1, outputNames, 1);
            if (values.size() != 1 || !values[0].IsTensor()) {
                error = "The ONNX model did not return one tensor for its declared output.";
                return false;
            }
            const auto info = values[0].GetTensorTypeAndShapeInfo();
            const auto shape = info.GetShape();
            if (info.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
                || shape != std::vector<std::int64_t>{1, 4, 2, static_cast<std::int64_t>(count)}) {
                error = "The ONNX output changed shape or is not float32.";
                return false;
            }
            const float* separated = values[0].GetTensorData<float>();
            for (std::size_t source = 0; source < stemCount; ++source) {
                const auto destination = static_cast<std::size_t>(manifest.outputOrder[source]);
                for (std::size_t channel = 0; channel < 2; ++channel) {
                    const auto offset = (source * 2 + channel) * count;
                    std::copy_n(separated + offset, count, output[destination][channel].begin());
                }
            }
            error.clear();
            return true;
        } catch (const Ort::Exception& e) {
            error = "ONNX inference failed: " + juce::String(e.what());
        } catch (const std::exception& e) {
            error = "ONNX inference failed: " + juce::String(e.what());
        }
        return false;
    }

private:
    static bool hasTensor(Ort::Session& candidate, Ort::AllocatorWithDefaultOptions& allocator, bool input,
                          const std::string& name, const std::vector<std::int64_t>& expected) {
        const auto count = input ? candidate.GetInputCount() : candidate.GetOutputCount();
        for (std::size_t i = 0; i < count; ++i) {
            auto nodeName = input ? candidate.GetInputNameAllocated(i, allocator)
                                  : candidate.GetOutputNameAllocated(i, allocator);
            if (nodeName.get() == nullptr || name != nodeName.get()) continue;
            const auto type = input ? candidate.GetInputTypeInfo(i) : candidate.GetOutputTypeInfo(i);
            const auto tensor = type.GetTensorTypeAndShapeInfo();
            return tensor.GetElementType() == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT && tensor.GetShape() == expected;
        }
        return false;
    }

    Ort::Env environment;
    std::unique_ptr<Ort::Session> session;
    Manifest manifest;
    std::string inputNode, outputNode;
    std::vector<float> inputTensor;
};

} // namespace alien::stem_separation::model
#endif
