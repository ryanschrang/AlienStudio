#pragma once

#include "CommandEngine.h"

namespace alien::script {

// Version 1 scripts are data-only batches of explicitly supported project commands.
inline constexpr int maxBytes = 64 * 1024;
inline constexpr int maxCommands = 64;

// Public Script Console allowlist. Keep alphabetical for the Commands panel.
// Commands that need decoded audio, clipboard payloads, or prepared plugin state stay out.
inline constexpr std::string_view supportedCommands[]{
    "AddRackChannel",
    "ClearControllerMapping",
    "ClearRackPattern",
    "ClearRackSteps",
    "CloneRackPattern",
    "ColorTrack",
    "CreateBus",
    "CreateClip",
    "CreateRackPattern",
    "CreateReturn",
    "CreateScene",
    "CreateTrack",
    "DeleteBus",
    "DeleteClip",
    "DeleteReturn",
    "DeleteScene",
    "DeleteTrack",
    "DuplicateClip",
    "DuplicateScene",
    "FillRackSteps",
    "InstallMidiDevice",
    "MakeClipUnique",
    "MapController",
    "MoveClip",
    "MoveScene",
    "MoveTrack",
    "RemoveRackChannel",
    "RenameRackChannel",
    "RenameRackPattern",
    "RenameReturn",
    "RenameScene",
    "RenameTrack",
    "SetBusMute",
    "SetBusPan",
    "SetBusSolo",
    "SetBusVolume",
    "SetLaunchQuantization",
    "SetLivePreset",
    "SetLiveUserPatch",
    "SetMasterVolume",
    "SetProjectScale",
    "SetRackChannelMute",
    "SetRackChannelPan",
    "SetRackChannelSolo",
    "SetRackChannelVolume",
    "SetRackPatternLength",
    "SetRackStep",
    "SetRackStepValue",
    "SetRackSwing",
    "SetReturnMute",
    "SetReturnPan",
    "SetReturnVolume",
    "SetTempo",
    "SetTrackArmed",
    "SetTrackMonitor",
    "SetTrackMute",
    "SetTrackOutput",
    "SetTrackPan",
    "SetTrackSend",
    "SetTrackSendMode",
    "SetTrackSolo",
    "SetTrackUserPatch",
    "SetTrackVolume",
};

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
juce::Result writeScriptFile(const juce::File& file, const juce::String& text);

juce::String commandError(const command::Result& result);
juce::String describeSupportedCommands();

} // namespace alien::script
