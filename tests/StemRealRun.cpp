// PARITY-35: separates one audio file with the downloaded model, without the app.
//   AlienStemRun <model folder> <audio file> <output folder>
#include "OnnxStemExport.h"
#include <iostream>

namespace {
struct ConsoleLogger final : juce::Logger {
    void logMessage(const juce::String& message) override { std::cout << message << std::endl; }
};
}

int main(int argc, char** argv) {
    if (argc != 4) {
        std::cerr << "usage: AlienStemRun <model folder> <audio file> <output folder>\n";
        return 2;
    }
    ConsoleLogger logger;
    juce::Logger::setCurrentLogger(&logger);
    const auto folder = juce::File::getCurrentWorkingDirectory();
    const std::atomic<bool> cancelled{false};
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const auto result = alien::stem_separation::separateWithModel(
        folder.getChildFile(argv[2]), folder.getChildFile(argv[1]), folder.getChildFile(argv[3]), cancelled, {},
        [](double done) { std::cout << "progress " << juce::roundToInt(done * 100.0) << "%" << std::endl; });
    juce::Logger::setCurrentLogger(nullptr);
    if (result.error.isNotEmpty() || result.cancelled) {
        std::cerr << result.error << "\n";
        return 1;
    }
    std::cout << result.directory.getFullPathName() << "\nseconds " << (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0 << "\n";
    return 0;
}
