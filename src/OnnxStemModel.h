#pragma once
// PARITY-35: ONNX Runtime sessions for the four Spleeter stem networks. Used only on a worker thread, never from the
// audio callback. Runs on the graphics card through DirectML where the runtime has it and it works, otherwise on the CPU.
#include "StemModelStore.h"
#include <onnxruntime_cxx_api.h>
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace alien::stem_separation::model {

class SpleeterModel {
public:
    SpleeterModel() : environment(ORT_LOGGING_LEVEL_WARNING, "AlienStudio.StemSeparation") {}

    // `folder` holds the four files of StemModelStore.h.
    bool open(const juce::File& folder, juce::String& error) {
        error = verify(folder);
        if (error.isNotEmpty()) return false;
        modelFolder = folder;
        if (load(true, error) || load(false, error)) { error.clear(); return true; }
        return false;
    }

    bool usingGpu() const noexcept { return gpu; }

    bool infer(const Magnitude& mix, Estimates& estimates, juce::String& error) {
        if (run(mix, estimates, error)) return true;
        // A graphics driver can fail part way through: finish the song on the CPU.
        if (gpu && load(false, error) && run(mix, estimates, error)) return true;
        return false;
    }

private:
    bool load(bool useGpu, juce::String& error) {
        for (auto& session : sessions) session.reset();
        gpu = false;
        try {
            Ort::SessionOptions options;
            options.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
            options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
            // Half the cores, so playback and the interface keep theirs.
            options.SetIntraOpNumThreads(static_cast<int>(std::max(1u, std::thread::hardware_concurrency() / 2)));
            options.SetInterOpNumThreads(1);
            if (useGpu) {
                options.DisableMemPattern();   // DirectML requires this
                options.AppendExecutionProvider("DML");   // throws in a runtime without DirectML
            }
            for (std::size_t stem = 0; stem < stemCount; ++stem) {
                const auto path = modelFolder.getChildFile(files[stem].name).getFullPathName();
#if JUCE_WINDOWS
                sessions[stem] = std::make_unique<Ort::Session>(environment, path.toWideCharPointer(), options);
#else
                sessions[stem] = std::make_unique<Ort::Session>(environment, path.toRawUTF8(), options);
#endif
            }
            gpu = useGpu;
            return true;
        } catch (const std::exception& exception) {
            error = "Could not open the stem model: " + juce::String(exception.what());
        }
        for (auto& session : sessions) session.reset();
        return false;
    }

    bool run(const Magnitude& mix, Estimates& estimates, juce::String& error) {
        const std::array<std::int64_t, 4> shape{static_cast<std::int64_t>(channelCount), 1,
                                                static_cast<std::int64_t>(blockFrames), static_cast<std::int64_t>(modelBins)};
        try {
            const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            // The runtime does not write to an input tensor.
            auto input = Ort::Value::CreateTensor<float>(memory, const_cast<float*>(mix.data()), mix.size(), shape.data(), shape.size());
            const char* inputNames[] = {"x"};
            const char* outputNames[] = {"y"};
            for (std::size_t stem = 0; stem < stemCount; ++stem) {
                if (sessions[stem] == nullptr) { error = "The stem model is not open."; return false; }
                auto values = sessions[stem]->Run(Ort::RunOptions{}, inputNames, &input, 1, outputNames, 1);
                if (values.size() != 1 || !values[0].IsTensor()
                    || values[0].GetTensorTypeAndShapeInfo().GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
                    || values[0].GetTensorTypeAndShapeInfo().GetElementCount() != modelTensorSize) {
                    error = "The stem model returned an unexpected result.";
                    return false;
                }
                const float* data = values[0].GetTensorData<float>();
                estimates[stem].assign(data, data + modelTensorSize);
            }
            return true;
        } catch (const std::exception& exception) {
            error = "Stem separation failed: " + juce::String(exception.what());
            return false;
        }
    }

    Ort::Env environment;
    std::array<std::unique_ptr<Ort::Session>, stemCount> sessions;
    juce::File modelFolder;
    bool gpu{};
};

} // namespace alien::stem_separation::model
