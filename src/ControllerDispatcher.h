#pragma once
#include "CommandEngine.h"
#include "UserSynthPatchControls.h"
#include "ControllerMapping.h"
#include "MidiControllerMappings.h"
#include "MidiInputEngine.h"
#include "ParameterAutomation.h"
#include <array>
#include <functional>
#include <map>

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
    // Session crossfader blend (-1 A .. +1 B). Live only on the engine until project persistence lands; not an Undo step.
    std::function<float()> getCrossfadePosition;
    std::function<bool(float)> setCrossfadePosition;

    void sync(const ProjectDocument& d, MidiControllerMappings& mappings) {
        if (published && d.identityScope == publishedScope && d.controllerMappings == *published) return;
        mappings.publish(d.controllerMappings);
        published = d.controllerMappings;
        publishedScope = d.identityScope;
        highResolution = {};
        pickup.clear();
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
                pickup.clear();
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
            // Encoder deltas and pickup crossings need the full sequence of control positions.
            if (controller_map::relative(mapping->options.mode) || mapping->options.pickup) {
                fired += apply(*mapping, event, controller);
                continue;
            }
            if (controller_map::continuous(mapping->target.kind)) {
                std::size_t i = 0;
                while (i < latestCount && latest[i].code != event.code) ++i;
                if (i == latestCount) {
                    if (latestCount == latest.size()) { fired += apply(*mapping, event, controller); continue; }
                    ++latestCount;
                } else if (mapping->target.kind == controller_map::Kind::pluginParameter
                           && controller_map::pressed(latest[i].value) != controller_map::pressed(event.value)) {
                    // A plug-in control may be a button: a tap's press must not be lost to its release.
                    fired += apply(*mapping, latest[i], controller);
                }
                latest[i] = event;
                continue;
            }
            auto& held = down[static_cast<std::size_t>(event.code)];
            const bool now = controller_map::pressed(event.value);
            if (now && !held) fired += apply(*mapping, event, controller);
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
                fired += apply(*mapping, latest[i], controller);
        return fired;
    }

private:
    template<class Set>
    int applyContinuous(const controller_map::Mapping& mapping, const MidiControllerEvent& event,
                        float current, Set&& set) {
        const auto options = mapping.options;
        const auto kind = mapping.target.kind;
        const auto control = [=](int value) { return controller_map::continuousValue(kind, options, value, current); };
        const float next = control(event.value);
        if (controller_map::relative(options.mode) && next == current) return 0;
        const auto input = std::pair{mapping.code(), event.source};
        if (options.pickup) {
            // Half of one hardware step lets a fader with discrete values reach an in-between software value.
            const int low = std::max(0, event.value - 1);
            const int maximum = options.mode == controller_map::ControlMode::absolute14 ? 16383 : 127;
            const int high = std::min(maximum, event.value + 1);
            const float tolerance = 0.5f * std::max(std::abs(next - control(low)), std::abs(control(high) - next)) + 1.0e-6f;
            if (!pickup[input].accepts(event.sourceToken, next, current, tolerance)) return 0;
        }
        const auto applied = set(next);
        if (!applied) return 0;
        if (options.pickup) pickup[input].applied = *applied;
        return 1;
    }

    int apply(const controller_map::Mapping& mapping, const MidiControllerEvent& event, ProjectController& controller) {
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
            const bool pickupEnabled = mapping.options.pickup;
            if (pickupEnabled || controller_map::relative(mapping.options.mode)) {
                const auto read = getPluginParameter ? getPluginParameter(parameter) : std::nullopt;
                if (!read || !std::isfinite(*read)) return 0;
                current = *read;
            }
            return applyContinuous(mapping, event, current, [&](float next) -> std::optional<float> {
                if (!setPluginParameter(parameter, next)) return {};
                return pickupEnabled ? getPluginParameter(parameter).value_or(next) : next;
            });
        }
        case Kind::crossfader: {
            if (!setCrossfadePosition) return 0;
            const float current = getCrossfadePosition ? getCrossfadePosition() : 0.0f;
            return applyContinuous(mapping, event, (current + 1.0f) * 0.5f, [&](float next) -> std::optional<float> {
                const float position = next * 2.0f - 1.0f;
                if (!setCrossfadePosition(position)) return {};
                return getCrossfadePosition ? (getCrossfadePosition() + 1.0f) * 0.5f : next;
            });
        }
        default: break;
        }
        const int track = d.trackSlot(TrackId{target.track}, TrackRole::session);
        if (track < 0 || track >= d.trackCount()) return 0;
        const auto& settings = d.tracks[static_cast<std::size_t>(track)].settings;
        const auto key = "MIDI control " + juce::String(mapping.code());
        command::CommandEngine commands(controller);
        switch (target.kind) {
        case Kind::trackVolume:
            return applyContinuous(mapping, event, settings.gain * 0.5f, [&](float next) -> std::optional<float> {
                return commands.execute(command::SetTrackVolume{track, next * 2.0}, key).ok ? std::optional{next} : std::nullopt;
            });
        case Kind::trackPan:
            return applyContinuous(mapping, event, (settings.pan + 1.0f) * 0.5f, [&](float next) -> std::optional<float> {
                return commands.execute(command::SetTrackPan{track, next * 2.0 - 1.0}, key).ok ? std::optional{next} : std::nullopt;
            });
        case Kind::send: {
            const int slot = target.slot;
            if (slot < 0 || slot >= maxReturns || !d.returns[static_cast<std::size_t>(slot)].used) return 0;
            return applyContinuous(mapping, event, settings.send[static_cast<std::size_t>(slot)], [&](float next) -> std::optional<float> {
                return commands.execute(command::SetTrackSend{track, slot, next}, key).ok ? std::optional{next} : std::nullopt;
            });
        }
        case Kind::macro: {
            const int slot = target.slot;
            if (slot < 0 || slot >= controller_map::macroCount) return 0;
            const float current = d.tracks[static_cast<std::size_t>(track)].plugins.macros[static_cast<std::size_t>(slot)].value;
            return applyContinuous(mapping, event, current, [&](float next) -> std::optional<float> {
                if (!commands.execute(command::SetRackMacro{RackStage::track, track, slot, next}, key).ok) return {};
                if (macrosChanged) macrosChanged();
                return next;
            });
        }
        case Kind::synth: {
            // PARITY-15: the move edits the track's patch, starting from its factory sound if it has no user patch yet.
            if (settings.instrument != 0 || settings.preset < 0 || settings.preset >= presetCount) return 0;
            const auto* control = user_synth::controlFor(target.parameterId);
            auto patch = settings.usesCustomPatch ? settings.customPatch : presets[static_cast<std::size_t>(settings.preset)];
            if (!control || !control->appliesTo(patch)) return 0;
            const int base = settings.preset;
            return applyContinuous(mapping, event, user_synth::controlPosition(*control, patch), [&](float next) -> std::optional<float> {
                user_synth::setControlPosition(*control, patch, next);
                return commands.execute(command::SetTrackUserPatch{track, base, patch}, key).ok ? std::optional{next} : std::nullopt;
            });
        }
        case Kind::trackMute: return commands.execute(command::SetTrackMute{track, !settings.mute}).ok ? 1 : 0;
        case Kind::trackSolo: return commands.execute(command::SetTrackSolo{track, !settings.solo}).ok ? 1 : 0;
        default: return 0;
        }
    }

    std::optional<std::vector<controller_map::Mapping>> published;
    std::uint32_t publishedScope{};
    std::map<std::pair<int, std::uint8_t>, controller_map::PickupState> pickup;
    struct SourceCcState {
        std::array<controller_map::HighResolutionCc, 16 * controller_map::highResolutionOffset> pairs{};
        std::uint64_t token{};
    };
    std::array<SourceCcState, MidiInputPipe::maxSources> highResolution{};
    std::array<bool, controller_map::codeCount> down{};   // buttons held, by control
};

} // namespace alien
