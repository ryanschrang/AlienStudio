#pragma once

#include "CommandEngine.h"

namespace alien::script {

// Version 1 scripts are data-only batches of explicitly supported project commands.
inline constexpr int maxBytes = 64 * 1024;
inline constexpr int maxCommands = 64;

struct Review {
    bool canApply{};
    juce::String text;
};

class UserScript {
public:
    Review preview(ProjectController& controller, const juce::String& source);
    command::Result apply(ProjectController& controller);
    void clear();

private:
    std::unique_ptr<ProjectDocument> baseline;
    std::vector<command::Command> commands;
};

juce::Result readScriptFile(const juce::File& file, juce::String& text);

juce::String commandError(const command::Result& result);

} // namespace alien::script
