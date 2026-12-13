#pragma once
#include "CommandEngine.h"
#include "ControllerMapping.h"
#include "MidiControllerMappings.h"
#include "MidiInputEngine.h"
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
    std::function<void(int track, int scene)> releaseClip;   // the pad of one Session clip let go (gate and repeat modes)
    std::function<void(int track, int scene)> launchClip;   // one Session clip, by its track's row and its scene
    std::function<void()> stopAll;
    std::function<bool()> isPlaying;
    std::function<void()> togglePlay;
    std::function<void()> macrosChanged;   // a control moved a rack macro: set its mapped plugin parameters
    std::function<bool(const automation::ParameterTarget&, float)> setPluginParameter;   // false: not loaded

    std::function<std::optional<float>(const automation::ParameterTarget&)> getPluginParameter;

    void sync(const ProjectDocument& d, MidiControllerMappings& mappings) {
        if (published && d.controllerMappings == *published) return;
        mappings.publish(d.controllerMappings);
        published = d.controllerMappings;
        highResolution = {};
    }

    // Returns how many moves reached a target.
    int drain(MidiControllerEventQueue& queue, ProjectController& controller) {
        // A fader can send many values between two ticks: only the last of each control is applied.
        std::array<MidiControllerEvent, 64> latest{};
        std::size_t latestCount = 0;
        int fired = 0;
        MidiControllerEvent event;
        while (queue.pop(event)) {
            if (event.code < 0 || event.code >= controller_map::codeCount) {
                down.fill(false);
                highResolution = {};
                continue;
            }
            const auto& table = controller.document().controllerMappings;
            const auto* mapping = controller_map::mappingFor(table, event.code);
            const int cc = event.code % 128;
            constexpr int lsb = controller_map::highResolutionOffset;
            if (mapping == nullptr && event.code < controller_map::noteCodeBase && cc >= lsb && cc < 2 * lsb) {
                const auto* paired = controller_map::mappingFor(table, event.code - lsb);
                if (paired != nullptr && paired->options.mode == controller_map::ControlMode::absolute14) mapping = paired;
            }
            if (mapping == nullptr) { down[static_cast<std::size_t>(event.code)] = false; continue; }   // a release of an unmapped control must not leave it held
            if (mapping->options.mode == controller_map::ControlMode::absolute14) {
                if (event.source >= highResolution.size()) continue;
                auto& source = highResolution[event.source];
                if (source.token != event.sourceToken) {
                    source.pairs = {};
                    source.token = event.sourceToken;
                }
                auto& pair = source.pairs[static_cast<std::size_t>(mapping->channel * lsb + mapping->controller)];
                const auto value = pair.update(cc >= lsb, event.value);
                if (!value) continue;
                event.code = static_cast<std::int16_t>(mapping->code());
                event.value = static_cast<std::int16_t>(*value);
            }
            // Encoder deltas are incremental and must all be applied in input order.
            if (controller_map::relative(mapping->options.mode)) {
                fired += apply(*mapping, event.value, controller);
                continue;
            }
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
            if (!now && held && mapping->target.kind == controller_map::Kind::clip && releaseClip) {
                const auto& d = controller.document();
                const int row = d.trackSlot(TrackId{mapping->target.track}, TrackRole::session);
                if (row >= 0 && row < d.trackCount() && mapping->target.slot >= 0 && mapping->target.slot < d.sceneCount())
                    releaseClip(row, mapping->target.slot);
            }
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
        case Kind::pluginParameter: {
            if (!setPluginParameter) return 0;
            const automation::ParameterTarget parameter{target.instance, target.parameterId};
            float current = 0.0f;
            if (controller_map::relative(mapping.options.mode)) {
                if (!getPluginParameter || controller_map::relativeDelta(mapping.options.mode, value) == 0) return 0;
                const auto read = getPluginParameter(parameter);
                if (!read || !std::isfinite(*read)) return 0;
                current = *read;
            }
            const float next = controller_map::parameterValue(mapping.options, value, current);
            if (controller_map::relative(mapping.options.mode) && next == current) return 0;
            return setPluginParameter(parameter, next) ? 1 : 0;
        }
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
    struct SourceCcState {
        std::array<controller_map::HighResolutionCc, 16 * controller_map::highResolutionOffset> pairs{};
        std::uint64_t token{};
    };
    std::array<SourceCcState, MidiInputPipe::maxSources> highResolution{};
    std::array<bool, controller_map::codeCount> down{};   // buttons held, by control
};

} // namespace alien
