#pragma once
#include "CommandEngine.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace alien {

// P0 WS-5 part 4: records mixer moves into the Song's track automation lanes. Message thread only: it is called
// from the main timer with where the Song is playing, reads each armed lane's control from the document (a fader,
// a pan knob, a send, moved by the mouse or a mapped MIDI control alike), and commits what it heard as
// WriteAutomationLane edits. The audio thread is told, through `writingMask`, which lanes are being written, so it
// plays the control instead of the lane while they are.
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
        for (const auto& lane : d.timeline.automationLanes) {
            if (lane.mode == automation::WriteMode::read || lane.track < 0 || lane.track >= d.trackCount()) continue;
            if (const int send = automation::sendIndex(lane.parameter); send >= 0 && !d.returns[static_cast<std::size_t>(send)].used) continue;
            Watch w{lane.track, lane.parameter, lane.mode};
            const float now = valueOf(d, w);
            if (auto* old = find(lane.track, lane.parameter); old != nullptr && old->mode == lane.mode) { w = std::move(*old); }
            else { if (old != nullptr) end(*old, true, ended); w.last = now; w.before = now; }
            next.push_back(std::move(w));
        }
        for (auto& w : watches)
            if (std::none_of(next.begin(), next.end(), [&](const Watch& n) { return n.track == w.track && n.parameter == w.parameter; }))
                end(w, true, ended);
        watches = std::move(next);

        for (auto& w : watches) {
            const float value = valueOf(d, w);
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
                w.pass = Pass{w.track, w.parameter, start, start, carried.value_or(moved ? w.before : value), true, {}};
                if (fromBefore) w.pass->points.push_back({start, clampTo(w.parameter, w.before)});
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
        for (const auto& w : watches) if (w.track == track && w.pass) mask |= 1u << static_cast<unsigned>(w.parameter);
        return mask;
    }
    bool writing() const noexcept { return std::any_of(watches.begin(), watches.end(), [](const Watch& w) { return w.pass.has_value(); }); }

private:
    struct Pass {
        int track{};
        automation::Parameter parameter{};
        std::int64_t from{}, to{};
        float restore{};
        bool restoring{true};   // put the control back when this pass is committed
        std::vector<automation::Point> points;
    };
    struct Watch {
        int track{};
        automation::Parameter parameter{};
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
    Watch* find(int track, automation::Parameter parameter) {
        for (auto& w : watches) if (w.track == track && w.parameter == parameter) return &w;
        return nullptr;
    }
    static float clampTo(automation::Parameter p, float value) {
        return std::isfinite(value) ? std::clamp(value, automation::minimum(p), automation::maximum(p)) : automation::minimum(p);
    }
    static float valueOf(const ProjectDocument& d, const Watch& w) {
        if (w.track < 0 || w.track >= d.trackCount()) return 0.0f;
        const auto& s = d.tracks[static_cast<std::size_t>(w.track)].settings;
        if (const int send = automation::sendIndex(w.parameter); send >= 0) return static_cast<float>(s.send[static_cast<std::size_t>(send)]);
        return static_cast<float>(w.parameter == automation::Parameter::pan ? s.pan : s.gain);
    }
    // One point per tick; a run of equal values keeps only its ends, so a held fader costs two points.
    static void add(Pass& pass, std::int64_t tick, float raw) {
        const float value = clampTo(pass.parameter, raw);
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
            if (pass.points.empty() || pass.track >= d.trackCount()) continue;
            const auto length = d.timeline.length();
            if (pass.from > length) continue;
            pass.to = std::min(pass.to, length);
            std::erase_if(pass.points, [&](const automation::Point& p) { return p.tick > pass.to; });
            if (pass.points.empty()) continue;
            automation_edit::LaneRef lane;
            lane.track = pass.track;
            lane.parameter = pass.parameter;
            commands.push_back(command::WriteAutomationLane{lane, pass.from, pass.to,
                std::make_shared<const std::vector<automation::Point>>(std::move(pass.points))});
            ++committed;
            Watch probe{pass.track, pass.parameter};
            if (!pass.restoring || valueOf(d, probe) == pass.restore) continue;
            if (const int send = automation::sendIndex(pass.parameter); send >= 0) commands.push_back(command::SetTrackSend{pass.track, send, pass.restore});
            else if (pass.parameter == automation::Parameter::pan) commands.push_back(command::SetTrackPan{pass.track, pass.restore});
            else commands.push_back(command::SetTrackVolume{pass.track, pass.restore});
        }
        if (commands.empty()) return 0;
        command::CommandEngine engine(controller);
        if (!engine.batch(commands, "Record automation").ok) return 0;
        // Putting a control back is not a move.
        const auto& after = controller.document();
        for (auto& w : watches) { w.last = valueOf(after, w); w.before = w.last; }
        return committed;
    }

    std::vector<Watch> watches;
    std::int64_t lastTick{-1};
};

} // namespace alien
