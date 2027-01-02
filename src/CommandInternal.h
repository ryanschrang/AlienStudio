// Helpers that more than one of the Command Engine's files use. Not part of its interface: include CommandEngine.h instead.
#pragma once
#include "CommandEngine.h"
#include "presets/FactoryPresetCommand.h"

namespace alien::command::internal {

// PARITY-19: a new port or channel keeps the output's clock, timecode, program change and offset. Turning the output
// off drops them, as the project only saves them with a port.
inline MidiOutputTarget retargetedMidiOutput(MidiOutputTarget current, const SetTrackMidiOutput& c) {
    if (c.device.isEmpty()) return {{}, {}, c.channel};
    current.deviceIdentifier = c.device; current.deviceName = c.deviceName; current.channel = c.channel;
    return current;
}
// SetTrackDrum and SetTrackStrings as the settings they give a track.
template <typename C> DrumSettings drumOf(const C& c) {
    return {static_cast<float>(c.tune), static_cast<float>(c.decay), static_cast<float>(c.punch), static_cast<float>(c.noise), static_cast<float>(c.tone)};
}
template <typename C> StringSettings stringsOf(const C& c) {
    return {static_cast<float>(c.position), static_cast<float>(c.brightness), static_cast<float>(c.ring),
            static_cast<float>(c.stiffness), static_cast<float>(c.pressure), static_cast<float>(c.speed)};
}
// P0 WS-3: a MapController's target as the table keeps it (a track by its identity). Only for a command refusal accepts.
inline controller_map::Target controllerTarget(const ProjectDocument& d, const MapController& c) {
    using controller_map::Kind;
    controller_map::Target t{c.target, 0, -1};
    if (controller_map::needsTrack(c.target)) t.track = d.trackId(TrackRole::session, c.track).value;
    if (controller_map::takesSlot(c.target)) t.slot = c.slot;
    if (c.target == Kind::pluginParameter) { t.instance = c.instance; t.parameterId = c.parameterId; }
    if (c.target == Kind::synth) t.parameterId = c.parameterId;
    return t;
}
inline juce::String controlName(int channel, int controller, controller_map::Source source = controller_map::Source::cc) {
    return "channel " + juce::String(channel + 1) + (source == controller_map::Source::note ? " note " : " CC ") + juce::String(controller);
}
inline std::vector<controller_map::Mapping> mappingsAfter(const ProjectDocument& d, const Command& command) {
    auto table = d.controllerMappings;
    if (const auto* c = std::get_if<MapController>(&command)) controller_map::bind(table, {c->channel, c->controller, controllerTarget(d, *c), c->source, c->options});
    if (const auto* c = std::get_if<ClearControllerMapping>(&command))
        std::erase_if(table, [&](const controller_map::Mapping& m) { return m.channel == c->channel && m.controller == c->controller && m.source == c->source; });
    return table;
}

} // namespace alien::command::internal
