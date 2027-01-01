#pragma once
#include "MidiRecording.h"
#include "PianoRollSequence.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <vector>

// REQ-01: turns the note events of a MIDI take on the Song timeline into notes, pass by pass. An event's `cycle` is
// the loop pass it was played in and its `tick` is a position in the Song. No UI or engine code.
namespace alien {
class SongMidiAssembler {
public:
    static constexpr std::int64_t minimumTicks = 24;
    static constexpr std::size_t maxHeldNotes = 32768;   // across all passes
    struct Note { int pitch{}; std::int64_t start{}, length{}; float velocity{}; };
    // A controller, pitch bend (128) or channel pressure (129) move, as in a clip's controller lanes.
    struct Control { std::int64_t tick{}; int controller{}; int value{}; };
    static constexpr std::size_t maxControls = 65536;   // across all passes

    // `passEnd`: where a note still held when the Song loops back is cut (the loop's end).
    // With a punch range only what is heard inside it is kept: a note is cut to the range, and a controller keeps at
    // the punch-in the value it had reached before it.
    void reset(std::int64_t passEnd, std::int64_t punchIn = 0, std::int64_t punchOut = -1) {
        *this = {}; end = passEnd; in = punchIn; out = punchOut;
    }
    void consume(const RecordEvent& event) {
        if (event.kind == RecordEventKind::noteOn) {
            close(event);
            open[key(event)] = {event.cycle, {event.pitch, event.tick, 0, event.velocity}};
        } else if (event.kind == RecordEventKind::noteOff) {
            close(event);
        } else if (event.kind == RecordEventKind::controller) {
            control(event.cycle, {event.tick, event.pitch, event.bendCents});
        } else if (event.kind == RecordEventKind::end) {
            for (const auto& [k, held] : open) keep(held, event.cycle == held.cycle ? event.tick : end);
            open.clear();
        }
    }
    const std::map<std::int32_t, std::vector<Note>>& passes() const noexcept { return done; }
    const std::map<std::int32_t, std::vector<Control>>& controls() const noexcept { return moved; }
    std::size_t noteCount() const noexcept { return count; }
    bool noteLimitReached() const noexcept { return overflow; }

private:
    struct Held { std::int32_t cycle{}; Note note; };
    static int key(const RecordEvent& e) noexcept { return e.channel * 128 + e.pitch; }
    void close(const RecordEvent& event) {
        const auto found = open.find(key(event));
        if (found == open.end()) return;   // a note-off without its note-on
        keep(found->second, event.cycle == found->second.cycle ? event.tick : end);
        open.erase(found);
    }
    void keep(Held held, std::int64_t until) {
        if (out >= 0) {
            const auto from = std::max(held.note.start, in), to = std::min(until, out);
            if (to <= from) return;   // played wholly before the punch-in or after the punch-out
            held.note.start = from; until = to;
        }
        if (count >= maxHeldNotes) { overflow = true; return; }
        held.note.length = std::max(minimumTicks, until - held.note.start);
        if (out >= 0) held.note.length = std::min(held.note.length, out - held.note.start);
        done[held.cycle].push_back(held.note);
        ++count;
    }
    void control(std::int32_t cycle, Control value) {
        if (out >= 0) {
            if (value.tick >= out) return;
            if (value.tick < in) value.tick = in;   // what it had reached when the punch began
        }
        auto& pass = moved[cycle];
        if (!pass.empty() && pass.back().tick == value.tick && pass.back().controller == value.controller) { pass.back().value = value.value; return; }
        if (controlCount >= maxControls) { overflow = true; return; }
        pass.push_back(value);
        ++controlCount;
    }
    std::map<int, Held> open;
    std::map<std::int32_t, std::vector<Control>> moved;
    std::int64_t in{}, out{-1};
    std::size_t controlCount{};
    std::map<std::int32_t, std::vector<Note>> done;
    std::int64_t end{};
    std::size_t count{};
    bool overflow{};
};
} // namespace alien
