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

    // `passEnd`: where a note still held when the Song loops back is cut (the loop's end).
    void reset(std::int64_t passEnd) { *this = {}; end = passEnd; }
    void consume(const RecordEvent& event) {
        if (event.kind == RecordEventKind::noteOn) {
            close(event);
            open[key(event)] = {event.cycle, {event.pitch, event.tick, 0, event.velocity}};
        } else if (event.kind == RecordEventKind::noteOff) {
            close(event);
        } else if (event.kind == RecordEventKind::end) {
            for (const auto& [k, held] : open) keep(held, event.cycle == held.cycle ? event.tick : end);
            open.clear();
        }
    }
    const std::map<std::int32_t, std::vector<Note>>& passes() const noexcept { return done; }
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
        if (count >= maxHeldNotes) { overflow = true; return; }
        held.note.length = std::max(minimumTicks, until - held.note.start);
        done[held.cycle].push_back(held.note);
        ++count;
    }
    std::map<int, Held> open;
    std::map<std::int32_t, std::vector<Note>> done;
    std::int64_t end{};
    std::size_t count{};
    bool overflow{};
};
} // namespace alien
