#pragma once
// PARITY-35: ONNX Runtime sessions for the two Stem Fission networks (an audio encoder and a separator, 16-bit).
// Used only on a worker thread, never from the audio callback. Runs on the graphics card through DirectML where that
// works, otherwise on the CPU. The DirectML used is the copy that comes with Windows.
#include "StemModelStore.h"
#include <onnxruntime_cxx_api.h>
#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace alien::stem_separation::model {

class StemFissionModel {
public:
    StemFissionModel() : environment(ORT_LOGGING_LEVEL_WARNING, "AlienStudio.StemSeparation") {}

    // `folder` holds the files of StemModelStore.h.
    bool open(const juce::File& folder, juce::String& error) {
        error = verify(folder);
        if (error.isNotEmpty()) return false;
        modelFolder = folder;
        if (load(true, error) || load(false, error)) { error.clear(); return true; }
        return false;
    }

    bool usingGpu() const noexcept { return gpu; }

    bool infer(const std::vector<float>& mel, const std::vector<float>& spectrum, std::vector<float>& masks, juce::String& error) {
        if (run(mel, spectrum, masks, error)) return true;
        // A graphics driver can fail part way through: finish the song on the CPU.
        if (!gpu) return false;
        juce::Logger::writeToLog("The graphics card failed part way: " + error);
        if (load(false, error) && run(mel, spectrum, masks, error)) return true;
        return false;
    }

private:
    std::unique_ptr<Ort::Session> openSession(const char* name, const Ort::SessionOptions& options) {
        const auto path = modelFolder.getChildFile(name).getFullPathName();
#if JUCE_WINDOWS
        return std::make_unique<Ort::Session>(environment, path.toWideCharPointer(), options);
#else
        return std::make_unique<Ort::Session>(environment, path.toRawUTF8(), options);
#endif
    }

    bool load(bool useGpu, juce::String& error) {
        encoder.reset();
        separator.reset();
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
                options.AppendExecutionProvider("DML");   // throws where DirectML cannot be used
            }
            encoder = openSession("encoder.onnx", options);
            // DirectML computes the separator wrongly when ONNX Runtime rewrites its graph (about 3 dB from Meta's
            // output; 43 dB without the rewrite), so it is run as written there. The encoder is not affected.
            if (useGpu) options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_DISABLE_ALL);
            separator = openSession("separator.onnx", options);
            gpu = useGpu;
            juce::Logger::writeToLog(juce::String("Stem separation runs on the ") + (gpu ? "graphics card (DirectML)." : "processor."));
            return true;
        } catch (const std::exception& exception) {
            error = "Could not open the stem model: " + juce::String(exception.what());
            juce::Logger::writeToLog(error);
        }
        encoder.reset();
        separator.reset();
        return false;
    }

    static std::vector<Ort::Float16_t> half(const std::vector<float>& values) {
        std::vector<Ort::Float16_t> out;
        out.reserve(values.size());
        for (const float value : values) out.emplace_back(value);
        return out;
    }

    bool run(const std::vector<float>& mel, const std::vector<float>& spectrum, std::vector<float>& masks, juce::String& error) {
        if (!encoder || !separator) { error = "The stem model is not open."; return false; }
        const std::array<std::int64_t, 4> melShape{1, 1, static_cast<std::int64_t>(melFrames), static_cast<std::int64_t>(melBands)};
        const std::array<std::int64_t, 4> spectrumShape{1, static_cast<std::int64_t>(2 * channelCount),
                                                        static_cast<std::int64_t>(chunkFrames), static_cast<std::int64_t>(spectrumBins)};
        try {
            const auto memory = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            auto melHalf = half(mel);
            auto spectrumHalf = half(spectrum);
            auto melInput = Ort::Value::CreateTensor<Ort::Float16_t>(memory, melHalf.data(), melHalf.size(), melShape.data(), melShape.size());
            const char* encoderInputs[] = {"mel"};
            const char* encoderOutputs[] = {"features"};
            auto features = encoder->Run(Ort::RunOptions{}, encoderInputs, &melInput, 1, encoderOutputs, 1);
            if (features.size() != 1 || !features[0].IsTensor()) { error = "The stem model returned an unexpected result."; return false; }

            std::array<Ort::Value, 2> inputs{
                Ort::Value::CreateTensor<Ort::Float16_t>(memory, spectrumHalf.data(), spectrumHalf.size(), spectrumShape.data(), spectrumShape.size()),
                std::move(features[0])};
            const char* separatorInputs[] = {"spec_in", "features"};
            const char* separatorOutputs[] = {"masks"};
            auto result = separator->Run(Ort::RunOptions{}, separatorInputs, inputs.data(), inputs.size(), separatorOutputs, 1);
            if (result.size() != 1 || !result[0].IsTensor()
                || result[0].GetTensorTypeAndShapeInfo().GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16
                || result[0].GetTensorTypeAndShapeInfo().GetElementCount() != maskValues) {
                error = "The stem model returned an unexpected result.";
                return false;
            }
            const auto* data = result[0].GetTensorData<Ort::Float16_t>();
            masks.resize(maskValues);
            for (std::size_t i = 0; i < maskValues; ++i) masks[i] = data[i].ToFloat();
            return true;
        } catch (const std::exception& exception) {
            error = "Stem separation failed: " + juce::String(exception.what());
            return false;
        }
    }

    Ort::Env environment;
    std::unique_ptr<Ort::Session> encoder, separator;
    juce::File modelFolder;
    bool gpu{};
};

} // namespace alien::stem_separation::model
