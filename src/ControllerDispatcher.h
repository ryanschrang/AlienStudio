#pragma once
#include "CommandEngine.h"
#include "ControllerMapping.h"
#include "MidiControllerMappings.h"
#include "ParameterAutomation.h"
#include <array>
#include <functional>

namespace alien {

// P0 WS-3: the message-thread half of MIDI controller mapping. `sync` tells the audio thread which controls the
// project maps whenever the table changes (an edit, Undo, a load). `drain` takes the moves the audio thread passed on
// and turns each into its edit: a fader or knob into SetTrackVolume, SetTrackPan or SetTrackSend (moves of one
// control within the history's coalescing time are one Undo step; a rack macro, by SetRackMacro, the same way, after
// which `macrosChanged` lets the mapped plugin parameters follow), a button into a mute or solo toggle (each its own
// step), or a scene or clip launch, Stop all, Play or Stop, which are performance actions and not undone. A plugin parameter
// (part 3) is set in the loaded plugin through `setPluginParameter`, as the plugin's own window sets it: its value
// lives in the plugin, not the project, so it is not an Undo step (recording its lane captures it). A mapping whose
// track, scene, return or plugin is gone moves nothing.
class ControllerDispatcher {
public:
    std::function<void(int scene)> launchScene;
    std::function<void(int track, int scene)> launchClip;   // one Session clip, by its track's row and its scene
    std::function<void()> stopAll;
    std::function<bool()> isPlaying;
    std::function<void()> togglePlay;
    std::function<void()> macrosChanged;   // a control moved a rack macro: set its mapped plugin parameters
    std::function<bool(const automation::ParameterTarget&, float)> setPluginParameter;   // false: not loaded

    void sync(const ProjectDocument& d, MidiControllerMappings& mappings) {
        if (published && d.controllerMappings == *published) return;
        mappings.publish(d.controllerMappings);
        published = d.controllerMappings;
    }

    // Returns how many moves reached a target.
    int drain(MidiControllerEventQueue& queue, ProjectController& controller) {
        // A fader can send many values between two ticks: only the last of each control is applied.
        std::array<MidiControllerEvent, 64> latest{};
        std::size_t latestCount = 0;
        int fired = 0;
        MidiControllerEvent event;
        while (queue.pop(event)) {
            if (event.code < 0 || event.code >= controller_map::codeCount) { down.fill(false); continue; }
            const auto* mapping = controller_map::mappingFor(controller.document().controllerMappings, event.code);
            if (mapping == nullptr) { down[static_cast<std::size_t>(event.code)] = false; continue; }   // a release of an unmapped control must not leave it held
            if (controller_map::continuous(mapping->target.kind)) {
                std::size_t i = 0;
                while (i < latestCount && latest[i].code != event.code) ++i;
                if (i == latestCount) {
                    if (latestCount == latest.size()) { fired += apply(*mapping, event.value, controller); continue; }
                    ++latestCount;
                }
                latest[i] = event;
                continue;
            }
            auto& held = down[static_cast<std::size_t>(event.code)];
            const bool now = controller_map::pressed(event.value);
            if (now && !held) fired += apply(*mapping, event.value, controller);
            held = now;
        }
        for (std::size_t i = 0; i < latestCount; ++i)
            if (const auto* mapping = controller_map::mappingFor(controller.document().controllerMappings, latest[i].code))
                fired += apply(*mapping, latest[i].value, controller);
        return fired;
    }

private:
    int apply(const controller_map::Mapping& mapping, int value, ProjectController& controller) {
        using controller_map::Kind;
        const auto& d = controller.document();
        const auto& target = mapping.target;
        switch (target.kind) {
        case Kind::scene:
            if (target.slot >= d.sceneCount() || !launchScene) return 0;
            launchScene(target.slot); return 1;
        case Kind::clip: {
            const int row = d.trackSlot(TrackId{target.track}, TrackRole::session);
            if (row < 0 || row >= d.trackCount() || target.slot < 0 || target.slot >= d.sceneCount() || !launchClip) return 0;
            launchClip(row, target.slot); return 1;
        }
        case Kind::stopAll: if (!stopAll) return 0; stopAll(); return 1;
        case Kind::play: if (!isPlaying || !togglePlay || isPlaying()) return 0; togglePlay(); return 1;
        case Kind::stop: if (!isPlaying || !togglePlay || !isPlaying()) return 0; togglePlay(); return 1;
        case Kind::pluginParameter:
            if (!setPluginParameter) return 0;
            return setPluginParameter(automation::ParameterTarget{target.instance, target.parameterId}, controller_map::parameterValue(value)) ? 1 : 0;
        default: break;
        }
        const int track = d.trackSlot(TrackId{target.track}, TrackRole::session);
        if (track < 0 || track >= d.trackCount()) return 0;
        const auto& settings = d.tracks[static_cast<std::size_t>(track)].settings;
        const auto key = "MIDI control " + juce::String(mapping.code());
        command::CommandEngine commands(controller);
        switch (target.kind) {
        case Kind::trackVolume: return commands.execute(command::SetTrackVolume{track, controller_map::volumeGain(value)}, key).ok ? 1 : 0;
        case Kind::trackPan: return commands.execute(command::SetTrackPan{track, controller_map::panValue(value)}, key).ok ? 1 : 0;
        case Kind::send:
            if (target.slot < 0 || target.slot >= maxReturns || !d.returns[static_cast<std::size_t>(target.slot)].used) return 0;
            return commands.execute(command::SetTrackSend{track, target.slot, controller_map::sendLevel(value)}, key).ok ? 1 : 0;
        case Kind::macro: {
            if (target.slot < 0 || target.slot >= controller_map::macroCount) return 0;
            if (!commands.execute(command::SetRackMacro{RackStage::track, track, target.slot, controller_map::macroValue(value)}, key).ok) return 0;
            if (macrosChanged) macrosChanged();
            return 1;
        }
        case Kind::trackMute: return commands.execute(command::SetTrackMute{track, !settings.mute}).ok ? 1 : 0;
        case Kind::trackSolo: return commands.execute(command::SetTrackSolo{track, !settings.solo}).ok ? 1 : 0;
        default: return 0;
        }
    }

    std::optional<std::vector<controller_map::Mapping>> published;
    std::array<bool, controller_map::codeCount> down{};   // buttons held, by control
};

} // namespace alien
