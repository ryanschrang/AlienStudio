#pragma once
#include "CommandEngine.h"
#include "UserSynthPatchControls.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace alien {

// P0 WS-5 part 4: records mixer, macro and plugin moves into the Song's automation lanes. Message thread only: it is
// called from the main timer with where the Song is playing, reads each armed lane's control from the document (a
// fader, a pan knob, a send or a rack macro, moved by the mouse or a mapped MIDI control alike) or, for a plugin
// parameter's lane, from the plugin host (PluginTouches), and commits what it heard as WriteAutomationLane edits. The
// audio thread is told, through `writingMask`, `macrosWriting` and `pluginsWriting`, which lanes are being written,
// so it plays the control instead of the lane while they are. A macro lane is followed by its rack's track identity
// and a plugin lane by its plugin's instance identity, so both keep recording when their track or device moves.
//
// - write: records from where the pass starts until the transport stops.
// - latch: records from the first move until the transport stops, holding the last value.
// - touch: records while the control moves, and lets go `releaseMs` after the last move.
// A mixer or macro control counts as moving while its value keeps changing; there is no press or release from a
// mouse or a MIDI fader to go by. When such a pass ends the control is put back where it was when the pass began, in
// the same Undo step, so writing automation never changes the track's static mix. A plugin parameter is touched while
// the person holds it in the plugin's own window (its change gesture), and only what they set there counts as a move;
// its value lives in the plugin, not the document, so it is not put back. A loop wrap ends a pass and starts the next.
class AutomationWriter {
public:
    static constexpr double releaseMs = 600.0;
    // What the host knows of a loaded plugin's parameter; nothing when it is not loaded (its lane is not watched).
    using PluginTouches = std::function<std::optional<automation::ParameterTouch>(const automation::ParameterTarget&)>;

    struct Transport {
        bool songPlaying{};       // the transport plays and the Song is the playing view
        std::int64_t tick{-1};    // where the Song is, in ticks; -1 when it is not known
    };

    // Returns the number of passes committed (each lane's pass is one WriteAutomationLane; a call's passes are one
    // Undo step together).
    int update(ProjectController& controller, Transport transport, double nowMs, const PluginTouches& plugins = {}) {
        const auto& d = controller.document();
        touches.clear();
        if (plugins)
            for (const auto& lane : d.timeline.parameterLanes)
                if (lane.mode != automation::WriteMode::read && lane.target.valid())
                    if (auto touch = plugins(lane.target)) touches.emplace_back(lane.target, *touch);
        const bool playing = transport.songPlaying && transport.tick >= 0;
        const bool wrapped = playing && lastTick >= 0 && transport.tick < lastTick;
        std::vector<Pass> ended;
        // Lanes armed in the document; a lane gone from the list or set back to read ends its pass.
        std::vector<Watch> next;
        const auto watch = [&](Key key, automation::WriteMode mode) {
            Watch w{key, mode};
            const float now = valueOf(d, key);
            if (auto* old = find(key); old != nullptr && old->mode == mode) { w = std::move(*old); }
            else {
                if (old != nullptr) end(*old, true, ended);
                w.last = now; w.before = now;
                if (const auto* touch = touchOf(key)) w.moves = touch->moves;   // what was done before it was armed is not a move
            }
            next.push_back(std::move(w));
        };
        for (const auto& lane : d.timeline.automationLanes) {
            if (lane.mode == automation::WriteMode::read || lane.track < 0 || lane.track >= d.trackCount()) continue;
            if (const int send = automation::sendIndex(lane.parameter); send >= 0 && !d.returns[static_cast<std::size_t>(send)].used) continue;
            watch(Key{lane.track, lane.parameter}, lane.mode);
        }
        for (const auto& lane : d.timeline.mixLanes) {
            if (lane.mode == automation::WriteMode::read) continue;
            Key key{-1, lane.parameter, lane.channel, -1, {}, static_cast<int>(lane.stage), lane.index};
            // The master has no mute control to record from, so its mute lane is only drawn.
            if (lane.stage == automation::MixStage::master && lane.parameter == automation::Parameter::mute) continue;
            if (key.isChannel() ? channelRow(d, key) >= 0 : mixStripUsed(d, lane.stage, lane.index)) watch(key, lane.mode);
        }
        for (auto& w : next) if (w.key.isChannel()) w.row = channelRow(d, w.key);
        for (const auto& lane : d.timeline.macroLanes)
            if (lane.mode != automation::WriteMode::read && automation_edit::macroLaneOf(d, lane.track, lane.macro))
                watch(Key{-1, {}, lane.track, lane.macro}, lane.mode);
        for (const auto& lane : d.timeline.parameterLanes)
            if (const Key key{-1, {}, 0, -1, lane.target}; lane.mode != automation::WriteMode::read && touchOf(key) != nullptr) watch(key, lane.mode);
        for (auto& w : watches)
            if (std::none_of(next.begin(), next.end(), [&](const Watch& n) { return n.key == w.key; }))
                end(w, true, ended);
        watches = std::move(next);

        for (auto& w : watches) {
            float value{};
            bool moved{};
            if (const auto* touch = touchOf(w.key)) {
                // A plugin's parameter: moved when the person set it inside a gesture, touched while they hold it.
                // Once they have set it in this pass it is their value that is written (the lane may still have moved
                // the parameter before the engine heard it was being written); before that, the parameter's own.
                moved = touch->moves != w.moves;
                w.moves = touch->moves;
                if (moved) w.edited = true;
                value = w.edited ? touch->edited : touch->current;
                w.touched = touch->held;
            } else {
                value = valueOf(d, w.key);
                moved = value != w.last;
                if (moved) { w.touched = true; w.lastMoveMs = nowMs; }
                else if (w.touched && nowMs - w.lastMoveMs >= releaseMs) w.touched = false;
            }
            w.last = value;
            if (!playing) {
                if (w.pass) end(w, true, ended);
                w.passStarted = false; w.touched = false; w.edited = false; w.before = value;
                continue;
            }
            const auto mode = w.mode;
            const bool wants = mode == automation::WriteMode::write || (mode == automation::WriteMode::latch && w.passStarted) || w.touched;
            // A loop wrap commits what was written and goes on writing from the loop start, keeping the value to put
            // back at the end; a pass that does not go on puts the control back now.
            std::optional<float> carried;
            if (wrapped && w.pass) { if (wants) carried = w.pass->restore; end(w, !wants, ended); }
            if (w.pass && !wants) end(w, true, ended);
            if (!w.pass && wants) {
                // A move that starts a pass begins from the value before it, at the tick before it.
                const bool fromBefore = moved && !carried && lastTick >= 0 && lastTick < transport.tick;
                const auto start = fromBefore ? lastTick : transport.tick;
                w.passStarted = true;
                w.pass = Pass{w.key, start, start, carried.value_or(moved ? w.before : value), true, {}};
                if (fromBefore) w.pass->points.push_back({start, clampTo(w.key, w.before)});
            }
            if (w.pass) add(*w.pass, transport.tick, value);
            w.before = value;
        }
        lastTick = playing ? transport.tick : -1;
        return commit(controller, std::move(ended));
    }

    // The lanes of a track being written now: bit `parameter` set (volume 0, pan 1, sends from 2).
    std::uint32_t writingMask(int track) const noexcept {
        std::uint32_t mask = 0;
        for (const auto& w : watches) if (w.key.isTrack() && w.key.track == track && w.pass) mask |= 1u << static_cast<unsigned>(w.key.parameter);
        return mask;
    }
    // The mixer lanes (the master's, a return's, a bus's) being written now: bit automation::mixSlot set for each.
    std::uint64_t mixWriting() const noexcept {
        std::uint64_t mask = 0;
        for (const auto& w : watches)
            if (w.key.isMix() && !w.key.isChannel() && w.pass) mask |= std::uint64_t{1} << static_cast<unsigned>(automation::mixSlot(static_cast<automation::MixStage>(w.key.mixStage), w.key.mixIndex, w.key.parameter));
        return mask;
    }
    // The Channel Rack lanes being written now: for volume, pan and mute, bit `row` set.
    std::array<std::uint64_t, automation::channelParameters> channelsWriting() const noexcept {
        std::array<std::uint64_t, automation::channelParameters> masks{};
        for (const auto& w : watches)
            if (w.key.isChannel() && w.pass && w.row >= 0)
                masks[static_cast<std::size_t>(automation::channelParameter(w.key.parameter))] |= std::uint64_t{1} << static_cast<unsigned>(w.row);
        return masks;
    }
    // The macro lanes being written now: each rack's track identity with bit `macro` set for each of its lanes.
    std::vector<std::pair<std::uint64_t, std::uint32_t>> macrosWriting() const {
        std::vector<std::pair<std::uint64_t, std::uint32_t>> result;
        for (const auto& w : watches) {
            if (!w.key.isMacro() || !w.pass) continue;
            const auto bit = 1u << static_cast<unsigned>(w.key.macro);
            if (auto at = std::find_if(result.begin(), result.end(), [&](const auto& r) { return r.first == w.key.rack; }); at != result.end()) at->second |= bit;
            else result.push_back({w.key.rack, bit});
        }
        return result;
    }
    // The plugin parameter lanes being written now, by their plugin's instance identity and parameter ID.
    std::vector<automation::ParameterTarget> pluginsWriting() const {
        std::vector<automation::ParameterTarget> result;
        for (const auto& w : watches) if (w.key.isPlugin() && w.pass) result.push_back(w.key.plugin);
        return result;
    }
    bool writing() const noexcept { return std::any_of(watches.begin(), watches.end(), [](const Watch& w) { return w.pass.has_value(); }); }

private:
    // A track lane (track, parameter), a macro lane (its rack's track identity, macro 0 to 7) or a plugin parameter's
    // lane (its plugin's instance identity and the parameter's ID).
    struct Key {
        int track{-1};
        automation::Parameter parameter{};
        std::uint64_t rack{};
        int macro{-1};
        automation::ParameterTarget plugin{};
        int mixStage{-1}, mixIndex{0};   // PARITY-33 part 6: the master's, a return's or a bus's volume or pan lane
        bool isMix() const noexcept { return mixStage >= 0; }
        bool isChannel() const noexcept { return mixStage == static_cast<int>(automation::MixStage::channel); }   // `rack` is its TrackId
        bool isMacro() const noexcept { return macro >= 0; }
        bool isPlugin() const noexcept { return plugin.instance != 0; }
        bool isTrack() const noexcept { return !isMacro() && !isPlugin() && !isMix(); }
        bool operator==(const Key&) const = default;
    };
    struct Pass {
        Key key;
        std::int64_t from{}, to{};
        float restore{};
        bool restoring{true};   // put the control back when this pass is committed
        std::vector<automation::Point> points;
    };
    struct Watch {
        Key key;
        automation::WriteMode mode{};
        float last{}, before{};
        bool touched{}, passStarted{};
        double lastMoveMs{};
        std::uint64_t moves{};   // a plugin lane: the host's count of the person's changes, as last seen
        bool edited{};           // a plugin lane: the person has set the parameter in this pass
        std::optional<Pass> pass;
        int row{-1};             // a channel lane: the row its channel is on
    };

    static void end(Watch& w, bool restoring, std::vector<Pass>& ended) {
        w.edited = false;
        if (!w.pass) return;
        w.pass->restoring = restoring;
        ended.push_back(std::move(*w.pass));
        w.pass.reset();
    }
    Watch* find(const Key& key) {
        for (auto& w : watches) if (w.key == key) return &w;
        return nullptr;
    }
    const automation::ParameterTouch* touchOf(const Key& key) const {
        if (!key.isPlugin()) return nullptr;
        for (const auto& [target, touch] : touches) if (target == key.plugin) return &touch;
        return nullptr;
    }
    static int channelRow(const ProjectDocument& d, const Key& key) { return d.trackSlot(TrackId{key.rack}, TrackRole::rack); }
    static bool mixStripUsed(const ProjectDocument& d, automation::MixStage stage, int index) {
        if (!automation::validMixTarget(stage, index, automation::Parameter::volume)) return false;
        return stage == automation::MixStage::master || (stage == automation::MixStage::returnTrack ? d.returns[static_cast<std::size_t>(index)].used : d.buses[static_cast<std::size_t>(index)].used);
    }
    static float clampTo(const Key& key, float value) {
        if (automation::stepped(key.parameter) && !key.isMacro() && !key.isPlugin()) return value >= 0.5f ? 1.0f : 0.0f;
        if (key.isMix()) {
            if (!std::isfinite(value)) return automation::mixMinimum(key.parameter);
            return std::clamp(value, automation::mixMinimum(key.parameter), automation::mixMaximum(static_cast<automation::MixStage>(key.mixStage), key.parameter));
        }
        const float low = key.isTrack() ? automation::minimum(key.parameter) : 0.0f;
        const float high = key.isTrack() ? automation::maximum(key.parameter) : 1.0f;
        return std::isfinite(value) ? std::clamp(value, low, high) : low;
    }
    float valueOf(const ProjectDocument& d, const Key& key) const {
        if (key.isPlugin()) { const auto* touch = touchOf(key); return touch != nullptr ? touch->current : 0.0f; }
        if (key.isMix()) {
            const auto stage = static_cast<automation::MixStage>(key.mixStage);
            const bool pan = key.parameter == automation::Parameter::pan;
            const bool mute = key.parameter == automation::Parameter::mute;
            if (key.isChannel()) {
                const int row = channelRow(d, key);
                if (row < 0) return 0.0f;
                const auto& channel = d.channelRack.channels[static_cast<std::size_t>(row)];
                return mute ? (channel.mute ? 1.0f : 0.0f) : pan ? channel.pan : channel.volume;
            }
            if (!mixStripUsed(d, stage, key.mixIndex)) return 0.0f;
            if (stage == automation::MixStage::master) return d.masterGain;
            const auto i = static_cast<std::size_t>(key.mixIndex);
            if (mute) return (stage == automation::MixStage::returnTrack ? d.returns[i].settings.mute : d.buses[i].settings.mute) ? 1.0f : 0.0f;
            if (stage == automation::MixStage::returnTrack) return pan ? d.returns[i].settings.pan : d.returns[i].settings.gain;
            return pan ? d.buses[i].settings.pan : d.buses[i].settings.gain;
        }
        if (key.isMacro()) {
            const auto ref = automation_edit::macroLaneOf(d, key.rack, key.macro);
            const auto* rack = ref ? sidechain_edit::rackOf(d, ref->stage, ref->rack) : nullptr;
            return rack != nullptr ? rack->macros[static_cast<std::size_t>(key.macro)].value : 0.0f;
        }
        if (key.track < 0 || key.track >= d.trackCount()) return 0.0f;
        const auto& s = d.tracks[static_cast<std::size_t>(key.track)].settings;
        if (const int send = automation::sendIndex(key.parameter); send >= 0) return static_cast<float>(s.send[static_cast<std::size_t>(send)]);
        if (const auto* control = user_synth::controlFor(automation::synthKey(key.parameter))) {
            const auto patch = user_synth::synthPatchOf(s);
            return patch ? user_synth::controlPosition(*control, *patch) : 0.0f;
        }
        if (key.parameter == automation::Parameter::mute) return s.mute ? 1.0f : 0.0f;
        return static_cast<float>(key.parameter == automation::Parameter::pan ? s.pan : s.gain);
    }
    // One point per tick; a run of equal values keeps only its ends, so a held fader costs two points.
    static void add(Pass& pass, std::int64_t tick, float raw) {
        const float value = clampTo(pass.key, raw);
        pass.to = std::max(pass.to, tick);
        auto& points = pass.points;
        if (!points.empty() && points.back().tick >= tick) { if (points.back().tick == tick) points.back().value = value; return; }
        if (points.size() >= 2 && points.back().value == value && points[points.size() - 2].value == value) { points.back().tick = tick; return; }
        if (points.size() >= automation::maxPoints) return;
        points.push_back({tick, value});
    }

    int commit(ProjectController& controller, std::vector<Pass> passes) {
        const auto& d = controller.document();
        std::vector<command::Command> commands;
        std::vector<std::pair<int, Patch>> synths;   // PARITY-15: each track's patch with its synth controls put back
        int committed = 0;
        for (auto& pass : passes) {
            // The lane as the commands name it; a track lane past the last track, or a macro lane whose rack is
            // gone, is dropped.
            automation_edit::LaneRef lane;
            if (pass.key.isChannel()) {
                const int row = channelRow(d, pass.key);
                if (row < 0) continue;
                lane.mixStage = pass.key.mixStage; lane.mixIndex = row; lane.parameter = pass.key.parameter;
            }
            else if (pass.key.isMix()) {
                if (!mixStripUsed(d, static_cast<automation::MixStage>(pass.key.mixStage), pass.key.mixIndex)) continue;
                lane.mixStage = pass.key.mixStage; lane.mixIndex = pass.key.mixIndex; lane.parameter = pass.key.parameter;
            }
            else if (pass.key.isPlugin()) lane.plugin = pass.key.plugin;
            else if (pass.key.isMacro()) {
                const auto ref = automation_edit::macroLaneOf(d, pass.key.rack, pass.key.macro);
                if (!ref) continue;
                lane = *ref;
            } else {
                if (pass.key.track >= d.trackCount()) continue;
                lane.track = pass.key.track;
                lane.parameter = pass.key.parameter;
            }
            if (pass.points.empty()) continue;
            const auto length = d.timeline.length();
            if (pass.from > length) continue;
            pass.to = std::min(pass.to, length);
            std::erase_if(pass.points, [&](const automation::Point& p) { return p.tick > pass.to; });
            if (pass.points.empty()) continue;
            commands.push_back(command::WriteAutomationLane{lane, pass.from, pass.to,
                std::make_shared<const std::vector<automation::Point>>(std::move(pass.points))});
            ++committed;
            if (pass.key.isPlugin() || !pass.restoring || valueOf(d, pass.key) == pass.restore) continue;
            const bool mute = pass.key.parameter == automation::Parameter::mute && !pass.key.isMacro();
            if (pass.key.isChannel()) {
                if (mute) commands.push_back(command::SetRackChannelMute{lane.mixIndex, pass.restore >= 0.5f});
                else if (pass.key.parameter == automation::Parameter::pan) commands.push_back(command::SetRackChannelPan{lane.mixIndex, pass.restore});
                else commands.push_back(command::SetRackChannelVolume{lane.mixIndex, pass.restore});
            }
            else if (pass.key.isMix() && mute) {
                if (pass.key.mixStage == static_cast<int>(automation::MixStage::returnTrack)) commands.push_back(command::SetReturnMute{pass.key.mixIndex, pass.restore >= 0.5f});
                else commands.push_back(command::SetBusMute{pass.key.mixIndex, pass.restore >= 0.5f});
            }
            else if (pass.key.isMix()) {
                const bool pan = pass.key.parameter == automation::Parameter::pan;
                const double v = pass.restore;
                if (pass.key.mixStage == static_cast<int>(automation::MixStage::master)) commands.push_back(command::SetMasterVolume{v});
                else if (pass.key.mixStage == static_cast<int>(automation::MixStage::returnTrack))
                    commands.push_back(pan ? command::Command{command::SetReturnPan{pass.key.mixIndex, v}} : command::Command{command::SetReturnVolume{pass.key.mixIndex, v}});
                else commands.push_back(pan ? command::Command{command::SetBusPan{pass.key.mixIndex, v}} : command::Command{command::SetBusVolume{pass.key.mixIndex, v}});
            }
            else if (pass.key.isMacro()) commands.push_back(command::SetRackMacro{lane.stage, lane.rack, lane.macro, pass.restore});
            else if (const int send = automation::sendIndex(pass.key.parameter); send >= 0) commands.push_back(command::SetTrackSend{pass.key.track, send, pass.restore});
            else if (const auto* control = user_synth::controlFor(automation::synthKey(pass.key.parameter))) {
                const auto patch = user_synth::synthPatchOf(d.tracks[static_cast<std::size_t>(pass.key.track)].settings);
                if (!patch) continue;
                auto at = std::find_if(synths.begin(), synths.end(), [&](const auto& s) { return s.first == pass.key.track; });
                if (at == synths.end()) at = synths.insert(synths.end(), {pass.key.track, *patch});
                user_synth::setControlPosition(*control, at->second, pass.restore);
            }
            else if (mute) commands.push_back(command::SetTrackMute{pass.key.track, pass.restore >= 0.5f});
            else if (pass.key.parameter == automation::Parameter::pan) commands.push_back(command::SetTrackPan{pass.key.track, pass.restore});
            else commands.push_back(command::SetTrackVolume{pass.key.track, pass.restore});
        }
        for (const auto& [track, patch] : synths)
            commands.push_back(command::SetTrackUserPatch{track, d.tracks[static_cast<std::size_t>(track)].settings.preset, patch});
        if (commands.empty()) return 0;
        command::CommandEngine engine(controller);
        if (!engine.batch(commands, "Record automation").ok) return 0;
        // Putting a control back is not a move.
        const auto& after = controller.document();
        for (auto& w : watches) if (!w.key.isPlugin()) { w.last = valueOf(after, w.key); w.before = w.last; }
        return committed;
    }

    std::vector<Watch> watches;
    std::vector<std::pair<automation::ParameterTarget, automation::ParameterTouch>> touches;   // this update's
    std::int64_t lastTick{-1};
};

} // namespace alien
