#pragma once

#include "CommandEngine.h"
#include <functional>

namespace alien::script {

// Version 1 scripts are data-only batches of explicitly supported project commands.
inline constexpr int maxBytes = 64 * 1024;
inline constexpr int maxCommands = 64;
// What a JavaScript program (EXT-01, see ScriptHost.h) may ask for in one run.
inline constexpr int maxProgramCommands = 256;
inline constexpr int maxProgramOutputBytes = 512 * 1024;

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
    "LoadFactoryPreset",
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
    // `capture` and `rebuild` are the host's: a script that loads an effect preset needs the live racks saved into the
    // project first and built again afterwards.
    command::Result apply(ProjectController& controller, const std::function<void()>& capture = {},
                          const std::function<void()>& rebuild = {});
    void clear();

private:
    std::unique_ptr<ProjectDocument> baseline;
    std::vector<command::Command> commands;
};

juce::Result readScriptFile(const juce::File& file, juce::String& text);
juce::Result writeScriptFile(const juce::File& file, const juce::String& text);

// A source that does not start with { is a JavaScript program. It is run first, and the commands it asks for are then
// checked, previewed and applied exactly like a JSON script.
bool isJavaScript(const juce::String& source);
// The read-only copy of the project a program sees as `project`, as JSON.
juce::String projectForPrograms(const ProjectDocument& project);
juce::String exampleDrumPatternProgram();
juce::String exampleTrackSetupProgram();

juce::String commandError(const command::Result& result);
juce::String describeSupportedCommands();

} // namespace alien::script
