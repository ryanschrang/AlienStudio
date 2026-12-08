#pragma once
#include "CommandEngine.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace alien {

// P0 WS-5 part 4: records mixer and macro moves into the Song's automation lanes. Message thread only: it is called
// from the main timer with where the Song is playing, reads each armed lane's control from the document (a fader,
// a pan knob, a send or a rack macro, moved by the mouse or a mapped MIDI control alike), and commits what it heard
// as WriteAutomationLane edits. The audio thread is told, through `writingMask` and `macrosWriting`, which lanes are
// being written, so it plays the control instead of the lane while they are. A macro lane is followed by its rack's
// track identity, so it keeps recording when its track moves. Plugin parameter lanes do not record yet.
//
// - write: records from where the pass starts until the transport stops.
// - latch: records from the first move until the transport stops, holding the last value.
// - touch: records while the control moves, and lets go `releaseMs` after the last move.
// A control counts as moving while its value keeps changing; there is no press or release from a mouse or a MIDI
// fader to go by. When a pass ends the control is put back where it was when the pass began, in the same Undo step,
// so writing automation never changes the track's static mix. A loop wrap ends a pass and starts the next one.
class AutomationWriter {
public:
    static constexpr double releaseMs = 600.0;

    struct Transport {
        bool songPlaying{};       // the transport plays and the Song is the playing view
        std::int64_t tick{-1};    // where the Song is, in ticks; -1 when it is not known
    };

    // Returns the number of passes committed (each lane's pass is one WriteAutomationLane; a call's passes are one
    // Undo step together).
    int update(ProjectController& controller, Transport transport, double nowMs) {
        const auto& d = controller.document();
        const bool playing = transport.songPlaying && transport.tick >= 0;
        const bool wrapped = playing && lastTick >= 0 && transport.tick < lastTick;
        std::vector<Pass> ended;
        // Lanes armed in the document; a lane gone from the list or set back to read ends its pass.
        std::vector<Watch> next;
        const auto watch = [&](Key key, automation::WriteMode mode) {
            Watch w{key, mode};
            const float now = valueOf(d, key);
            if (auto* old = find(key); old != nullptr && old->mode == mode) { w = std::move(*old); }
            else { if (old != nullptr) end(*old, true, ended); w.last = now; w.before = now; }
            next.push_back(std::move(w));
        };
        for (const auto& lane : d.timeline.automationLanes) {
            if (lane.mode == automation::WriteMode::read || lane.track < 0 || lane.track >= d.trackCount()) continue;
            if (const int send = automation::sendIndex(lane.parameter); send >= 0 && !d.returns[static_cast<std::size_t>(send)].used) continue;
            watch(Key{lane.track, lane.parameter}, lane.mode);
        }
        for (const auto& lane : d.timeline.macroLanes)
            if (lane.mode != automation::WriteMode::read && automation_edit::macroLaneOf(d, lane.track, lane.macro))
                watch(Key{-1, {}, lane.track, lane.macro}, lane.mode);
        for (auto& w : watches)
            if (std::none_of(next.begin(), next.end(), [&](const Watch& n) { return n.key == w.key; }))
                end(w, true, ended);
        watches = std::move(next);

        for (auto& w : watches) {
            const float value = valueOf(d, w.key);
            const bool moved = value != w.last;
            w.last = value;
            if (moved) { w.touched = true; w.lastMoveMs = nowMs; }
            else if (w.touched && nowMs - w.lastMoveMs >= releaseMs) w.touched = false;
            if (!playing) {
                if (w.pass) end(w, true, ended);
                w.passStarted = false; w.touched = false; w.before = value;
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
        for (const auto& w : watches) if (!w.key.isMacro() && w.key.track == track && w.pass) mask |= 1u << static_cast<unsigned>(w.key.parameter);
        return mask;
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
    bool writing() const noexcept { return std::any_of(watches.begin(), watches.end(), [](const Watch& w) { return w.pass.has_value(); }); }

private:
    // A track lane (track, parameter) or a macro lane (its rack's track identity, macro 0 to 7).
    struct Key {
        int track{-1};
        automation::Parameter parameter{};
        std::uint64_t rack{};
        int macro{-1};
        bool isMacro() const noexcept { return macro >= 0; }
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
        std::optional<Pass> pass;
    };

    static void end(Watch& w, bool restoring, std::vector<Pass>& ended) {
        if (!w.pass) return;
        w.pass->restoring = restoring;
        ended.push_back(std::move(*w.pass));
        w.pass.reset();
    }
    Watch* find(const Key& key) {
        for (auto& w : watches) if (w.key == key) return &w;
        return nullptr;
    }
    static float clampTo(const Key& key, float value) {
        const float low = key.isMacro() ? 0.0f : automation::minimum(key.parameter);
        const float high = key.isMacro() ? 1.0f : automation::maximum(key.parameter);
        return std::isfinite(value) ? std::clamp(value, low, high) : low;
    }
    static float valueOf(const ProjectDocument& d, const Key& key) {
        if (key.isMacro()) {
            const auto ref = automation_edit::macroLaneOf(d, key.rack, key.macro);
            const auto* rack = ref ? sidechain_edit::rackOf(d, ref->stage, ref->rack) : nullptr;
            return rack != nullptr ? rack->macros[static_cast<std::size_t>(key.macro)].value : 0.0f;
        }
        if (key.track < 0 || key.track >= d.trackCount()) return 0.0f;
        const auto& s = d.tracks[static_cast<std::size_t>(key.track)].settings;
        if (const int send = automation::sendIndex(key.parameter); send >= 0) return static_cast<float>(s.send[static_cast<std::size_t>(send)]);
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
        int committed = 0;
        for (auto& pass : passes) {
            // The lane as the commands name it; a track lane past the last track, or a macro lane whose rack is
            // gone, is dropped.
            automation_edit::LaneRef lane;
            if (pass.key.isMacro()) {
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
            if (!pass.restoring || valueOf(d, pass.key) == pass.restore) continue;
            if (pass.key.isMacro()) commands.push_back(command::SetRackMacro{lane.stage, lane.rack, lane.macro, pass.restore});
            else if (const int send = automation::sendIndex(pass.key.parameter); send >= 0) commands.push_back(command::SetTrackSend{pass.key.track, send, pass.restore});
            else if (pass.key.parameter == automation::Parameter::pan) commands.push_back(command::SetTrackPan{pass.key.track, pass.restore});
            else commands.push_back(command::SetTrackVolume{pass.key.track, pass.restore});
        }
        if (commands.empty()) return 0;
        command::CommandEngine engine(controller);
        if (!engine.batch(commands, "Record automation").ok) return 0;
        // Putting a control back is not a move.
        const auto& after = controller.document();
        for (auto& w : watches) { w.last = valueOf(after, w.key); w.before = w.last; }
        return committed;
    }

    std::vector<Watch> watches;
    std::int64_t lastTick{-1};
};

} // namespace alien
