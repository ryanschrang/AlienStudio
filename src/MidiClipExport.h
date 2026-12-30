#pragma once
#include "ChordFollow.h"
// Standard MIDI File export (PARITY-22): writes a single Piano Roll clip, a
// Channel Rack pattern, or a multi-track Song arrangement (including tempo map,
// time-signature changes, markers, and looped/trimmed regions) as a Type 0/1 .mid
// file at 960 PPQ. Message thread only: reads the document/rack and allocates.
#include "PianoRollSequence.h"
#include "ProjectDocument.h"
#include "RackGrooveImport.h"
#include "Timeline.h"
#include "TrackMixer.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace alien::midi_export {

inline constexpr int ticksPerQuarter = PianoRollPattern::ticksPerStep * 4;   // 960 PPQ
inline constexpr int gmDrumChannel = 10;                                     // 1-based General MIDI percussion channel
inline constexpr int trackNameMetaType = 0x03;
inline constexpr int markerMetaType = 0x06;

struct ExportNote {
    int channel{1};            // 1..16
    int pitch{60};             // 0..127
    std::int64_t startTicks{}; // non-negative, 960 PPQ
    std::int64_t lengthTicks{1};
    int velocity{100};         // 1..127
};

struct ExportResult {
    bool ok{};
    int format{};       // SMF Type 0 or 1
    int trackCount{};   // total SMF tracks written (including Type 1 conductor track)
    int noteCount{};    // musical notes written
    std::int64_t lengthTicks{};
    juce::String error;
};

struct ClipExportOptions {
    juce::String trackName;
    double bpm{120.0};
    int numerator{4}, denominator{4};
    int channel{1};
    int midiFileType{0};   // 0 (single-track SMF) or 1
};

struct SongExportOptions {
    std::int64_t fromTick{0};
    std::int64_t toTick{-1};          // < 0: through doc.timeline.length()
    bool includeMutedTracks{false};
    bool includeRackPatterns{true};
    bool includeMarkers{true};
    bool allowEmpty{false};
    juce::String sequenceName;
};

// Appends ".mid" unless the file already ends with .mid or .midi (case-insensitive),
// preserving dots in the filename stem (e.g. "Lead 128.5" -> "Lead 128.5.mid").
inline juce::File ensureMidiExtension(const juce::File& file) {
    if (file == juce::File{} || file.hasFileExtension("mid;midi")) return file;
    return juce::File(file.getFullPathName() + ".mid");
}

inline int velocityToMidi(float velocity) noexcept {
    const float v = std::isfinite(velocity) ? std::clamp(velocity, 0.0f, 1.0f) : 0.8f;
    return std::clamp(static_cast<int>(std::lround(v * 127.0f)), 1, 127);
}

inline int tempoMicroseconds(double bpm) noexcept {
    const double safeBpm = std::isfinite(bpm) && bpm > 0.0 ? std::clamp(bpm, 1.0, 1000.0) : 120.0;
    return std::max(1, static_cast<int>(std::llround(60.0e6 / safeBpm)));
}

// Clamps ranges, drops invalid/zero-length notes, deduplicates identical starts on the same
// key (keeping the longer note), and trims overlaps so no NoteOn precedes the prior NoteOff
// on the same (channel, pitch). Matches MidiClipImport's pairing invariants.
inline void sanitizeNotes(std::vector<ExportNote>& notes) {
    std::erase_if(notes, [](const ExportNote& n) { return n.lengthTicks <= 0; });
    for (auto& n : notes) {
        n.channel = std::clamp(n.channel, 1, 16);
        n.pitch = std::clamp(n.pitch, 0, 127);
        n.velocity = std::clamp(n.velocity, 1, 127);
        n.startTicks = std::max<std::int64_t>(0, n.startTicks);
    }
    std::sort(notes.begin(), notes.end(), [](const ExportNote& a, const ExportNote& b) {
        if (a.startTicks != b.startTicks) return a.startTicks < b.startTicks;
        if (a.pitch != b.pitch) return a.pitch < b.pitch;
        if (a.channel != b.channel) return a.channel < b.channel;
        return a.lengthTicks > b.lengthTicks;
    });
    notes.erase(std::unique(notes.begin(), notes.end(), [](const ExportNote& a, const ExportNote& b) {
        return a.startTicks == b.startTicks && a.pitch == b.pitch && a.channel == b.channel;
    }), notes.end());

    std::map<int, std::int64_t> nextStart;
    for (std::size_t i = notes.size(); i-- > 0;) {
        auto& n = notes[i];
        const int key = n.channel * 128 + n.pitch;
        if (const auto found = nextStart.find(key); found != nextStart.end() && n.startTicks + n.lengthTicks > found->second)
            n.lengthTicks = std::max<std::int64_t>(1, found->second - n.startTicks);
        nextStart[key] = n.startTicks;
    }
}

namespace detail {

struct TimedEvent {
    std::int64_t tick{};
    // Lower priority sorts earlier at identical ticks:
    // 0: TrackName, 1: TimeSig, 2: Tempo, 3: Marker, 4: NoteOff, 5: Controller, 6: NoteOn, 7: EndOfTrack
    int priority{};
    int tieBreak{};
    juce::MidiMessage message;
};

inline juce::MidiMessageSequence buildSequence(const juce::String& trackName,
                                               const std::vector<ExportNote>& notes,
                                               std::vector<TimedEvent> events,
                                               std::int64_t endTick) {
    if (trackName.isNotEmpty())
        events.push_back({0, 0, 0, juce::MidiMessage::textMetaEvent(trackNameMetaType, trackName)});

    std::int64_t maxEnd = std::max<std::int64_t>(0, endTick);
    for (const auto& n : notes) {
        const auto offTick = n.startTicks + n.lengthTicks;
        const int key = n.channel * 128 + n.pitch;
        maxEnd = std::max(maxEnd, offTick);
        events.push_back({offTick, 4, key, juce::MidiMessage::noteOff(n.channel, n.pitch)});
        events.push_back({n.startTicks, 6, key,
                          juce::MidiMessage::noteOn(n.channel, n.pitch, static_cast<juce::uint8>(n.velocity))});
    }
    events.push_back({maxEnd, 7, 0, juce::MidiMessage::endOfTrack()});

    std::stable_sort(events.begin(), events.end(), [](const TimedEvent& a, const TimedEvent& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        if (a.priority != b.priority) return a.priority < b.priority;
        return a.tieBreak < b.tieBreak;
    });

    juce::MidiMessageSequence seq;
    for (const auto& ev : events)
        seq.addEvent(ev.message, static_cast<double>(ev.tick));
    return seq;
}

inline int gmDrumPitchForRole(rack_groove::Role role) noexcept {
    switch (role) {
    case rack_groove::Role::kick: return 36;
    case rack_groove::Role::snare: return 38;
    case rack_groove::Role::rim: return 37;
    case rack_groove::Role::clap: return 39;
    case rack_groove::Role::closedHat: return 42;
    case rack_groove::Role::openHat: return 46;
    case rack_groove::Role::tom: return 45;
    case rack_groove::Role::cymbal: return 49;
    case rack_groove::Role::cowbell: return 56;
    case rack_groove::Role::percussion: return 75;
    }
    return 36;
}

// String-safe variant of rack_groove::classify that avoids calling juce::File(path) on
// non-absolute sample strings in Debug builds.
inline int classifyRackRole(const rack::Project& p, int channel) {
    if (!p.validChannel(channel)) return -1;
    const auto idx = static_cast<std::size_t>(channel);
    if (p.channels[idx].isInstrument() || p.info[idx].sample.empty()) return -1;
    if (p.info[idx].isBuiltin()) {
        const auto name = rack_groove::lower(p.info[idx].name);
        if (name.find("cymbal") != std::string::npos) return static_cast<int>(rack_groove::Role::cymbal);
        if (name.find("percussion") != std::string::npos) return static_cast<int>(rack_groove::Role::percussion);
        const auto id = p.info[idx].builtinId();
        for (int role = 0; role < rack_groove::roleCount; ++role)
            if (id == rack_groove::soundOf(static_cast<rack_groove::Role>(role)).builtin) return role;
        return -1;
    }
    const auto& raw = p.info[idx].sample;
    if (juce::File::isAbsolutePath(juce::String::fromUTF8(raw.c_str(), static_cast<int>(raw.size()))))
        return rack_groove::classify(p, channel);

    auto lowerStr = rack_groove::lower(raw);
    std::replace(lowerStr.begin(), lowerStr.end(), '\\', '/');
    const auto slash = lowerStr.rfind('/');
    const auto fileName = slash == std::string::npos ? lowerStr : lowerStr.substr(slash + 1);
    const auto dot = fileName.rfind('.');
    const auto stem = dot == std::string::npos ? fileName : fileName.substr(0, dot);
    std::string folder;
    if (slash != std::string::npos && slash > 0) {
        const auto prevSlash = lowerStr.rfind('/', slash - 1);
        folder = prevSlash == std::string::npos ? lowerStr.substr(0, slash) : lowerStr.substr(prevSlash + 1, slash - prevSlash - 1);
    }
    using Role = rack_groove::Role;
    if (folder == "kicks") return static_cast<int>(Role::kick);
    if (folder == "snares") return static_cast<int>(Role::snare);
    if (folder == "claps") return static_cast<int>(Role::clap);
    if (folder == "hats") return stem.find("open") != std::string::npos ? static_cast<int>(Role::openHat) : static_cast<int>(Role::closedHat);
    if (folder == "toms") return static_cast<int>(Role::tom);
    if (folder == "cymbals") return static_cast<int>(Role::cymbal);
    if (folder == "percussion") return stem.find("cowbell") != std::string::npos ? static_cast<int>(Role::cowbell) : static_cast<int>(Role::percussion);
    const auto name = rack_groove::lower(p.info[idx].name);
    const auto has = [](const std::string& text, const char* word) { return text.find(word) != std::string::npos; };
    for (const auto& text : {name, stem}) {
        if (has(text, "kick")) return static_cast<int>(Role::kick);
        if (has(text, "clap")) return static_cast<int>(Role::clap);
        if (has(text, "hat") || has(text, "hh")) return has(text, "open") ? static_cast<int>(Role::openHat) : static_cast<int>(Role::closedHat);
        if (has(text, "snare")) return static_cast<int>(Role::snare);
        if (has(text, "rim") || has(text, "stick")) return static_cast<int>(Role::rim);
        if (has(text, "tom")) return static_cast<int>(Role::tom);
        if (has(text, "cymbal") || has(text, "crash") || has(text, "ride") || has(text, "splash")) return static_cast<int>(Role::cymbal);
        if (has(text, "cowbell")) return static_cast<int>(Role::cowbell);
        if (has(text, "perc") || has(text, "conga") || has(text, "bongo") || has(text, "shaker")) return static_cast<int>(Role::percussion);
    }
    return -1;
}

inline int nextMelodicChannel(int& index) noexcept {
    const int slot = (index++) % 15;   // 1..9, 11..16 (skips GM channel 10)
    return slot >= 9 ? slot + 2 : slot + 1;
}

inline double rackStepTick(std::int64_t n, float swing) noexcept {
    const double s = std::isfinite(swing) ? std::clamp(static_cast<double>(swing), 0.0, 1.0) : 0.0;
    return static_cast<double>(n) * PianoRollPattern::ticksPerStep
        + ((n & 1) != 0 ? s * 0.5 * PianoRollPattern::ticksPerStep : 0.0);
}

inline TimedEvent controllerEvent(MidiControllerPoint point, std::int64_t tick, int channel) {
    const auto message = point.controller == MidiControllerPoint::pitchBend
            ? juce::MidiMessage::pitchWheel(channel, point.value)
        : point.controller == MidiControllerPoint::channelPressure
            ? juce::MidiMessage::channelPressureChange(channel, point.value)
        : point.controller == MidiControllerPoint::programChange
            ? juce::MidiMessage::programChange(channel, point.value)
        : MidiControllerPoint::isPolyPressure(point.controller)
            ? juce::MidiMessage::aftertouchChange(channel, MidiControllerPoint::polyKey(point.controller), point.value)
            : juce::MidiMessage::controllerEvent(channel, point.controller, point.value);
    return {tick, 5, point.controller, message};
}

inline void collectPianoRollControllers(const PianoRollPattern& pattern,
                                       std::int64_t cStart, std::int64_t cEnd, std::int64_t tickShift,
                                       std::vector<TimedEvent>& out) {
    if (cEnd <= cStart || pattern.controllers.empty() || pattern.loopSteps < 1
        || pattern.loopSteps > PianoRollPattern::maxLoopSteps) return;
    const auto cycle = static_cast<std::int64_t>(pattern.loopSteps) * PianoRollPattern::ticksPerStep;
    for (auto offset = cStart / cycle * cycle; offset < cEnd; offset += cycle) {
        const auto first = std::lower_bound(pattern.controllers.begin(), pattern.controllers.end(), cStart - offset,
            [](const MidiControllerPoint& point, auto tick) { return point.tick < tick; });
        for (auto point = first; point != pattern.controllers.end() && point->tick + offset < cEnd; ++point)
            if (pattern.validControllerPoint(*point))
                out.push_back(controllerEvent(*point, point->tick + offset - cStart + tickShift, 1));
    }
}

// REQ-10: a one-tick key switch, a tick ahead of the first note that asks for a different articulation.
struct SwitchedNote { std::int64_t tick{}; int channel{}, key{}; };
inline void addKeySwitches(std::vector<SwitchedNote>& notes, std::vector<ExportNote>& out) {
    std::stable_sort(notes.begin(), notes.end(), [](const SwitchedNote& a, const SwitchedNote& b) { return a.tick < b.tick; });
    int last = -1;
    for (const auto& n : notes) {
        if (n.key == last) continue;
        last = n.key;
        out.push_back({n.channel, n.key, std::max<std::int64_t>(0, n.tick - 1), 1, 100});
    }
}

inline void collectPianoRollNotes(const PianoRollPattern& pattern,
                                  std::int64_t cStart, std::int64_t cEnd, std::int64_t tickShift,
                                  int channel, std::vector<ExportNote>& out) {
    if (cEnd <= cStart || pattern.notes.empty()) return;
    const std::int64_t loopTicks = static_cast<std::int64_t>(std::max(1, pattern.loopSteps)) * PianoRollPattern::ticksPerStep;
    const std::int64_t firstPass = std::max<std::int64_t>(0, cStart / loopTicks);
    const std::int64_t lastPass = std::max(firstPass, (cEnd - 1) / loopTicks);
    std::vector<SwitchedNote> switched;
    for (std::int64_t pass = firstPass; pass <= lastPass; ++pass) {
        const std::int64_t passOffset = pass * loopTicks;
        for (const auto& written : pattern.notes) {
            const auto note = pattern.groove.shape(written, pattern.loopSteps);   // PARITY-29: the file has the notes as they play
            if (note.performance.portamento || note.probability <= 0.0f) continue;
            const std::int64_t rawStart = passOffset + PianoRollPattern::toTicks(note.startStep);
            const std::int64_t rawEnd = rawStart + std::max<std::int64_t>(1, PianoRollPattern::toTicks(note.lengthSteps));
            if (rawEnd <= cStart || rawStart >= cEnd) continue;
            const std::int64_t start = std::max(rawStart, cStart);
            const std::int64_t end = std::min(rawEnd, cEnd);
            if (end <= start) continue;
            out.push_back({note.performance.channel != 0 ? note.performance.channel : channel, std::clamp(note.pitch, 0, 127), start - cStart + tickShift,
                           end - start, velocityToMidi(note.velocity)});
            if (note.performance.keySwitch >= 0) switched.push_back({start - cStart + tickShift, out.back().channel, note.performance.keySwitch});
        }
    }
    addKeySwitches(switched, out);
}

inline void collectRackPatternNotes(const rack::Project& rack, int patternIndex,
                                    std::int64_t cStart, std::int64_t cEnd, std::int64_t tickShift,
                                    bool includeMutedChannels,
                                    std::vector<ExportNote>& drumNotes,
                                    std::map<int, std::vector<ExportNote>>& melodicNotes) {
    if (!rack.validPattern(patternIndex) || cEnd <= cStart) return;
    const auto& pat = rack.pattern(patternIndex);
    const int patLen = std::max(1, pat.length);
    const std::int64_t patTicks = static_cast<std::int64_t>(patLen) * PianoRollPattern::ticksPerStep;

    for (int c = 0; c < rack.channelCount; ++c) {
        if (!includeMutedChannels && !rack.audible(c)) continue;
        const auto ci = static_cast<std::size_t>(c);
        if (pat.notes[ci] != nullptr) {
            // Unfold the channel's Piano Roll sequence at the pattern period, clamped to [cStart, cEnd).
            const auto& seq = *pat.notes[ci];
            if (seq.notes.empty()) continue;
            const std::int64_t firstPass = std::max<std::int64_t>(0, cStart / patTicks);
            const std::int64_t lastPass = std::max(firstPass, (cEnd - 1) / patTicks);
            auto& dest = melodicNotes[c];
            for (std::int64_t pass = firstPass; pass <= lastPass; ++pass) {
                const std::int64_t passOffset = pass * patTicks;
                for (const auto& note : seq.notes) {
                    if (note.performance.portamento || note.probability <= 0.0f) continue;
                    const std::int64_t rawStart = passOffset + PianoRollPattern::toTicks(note.startStep);
                    const std::int64_t rawEnd = rawStart + std::max<std::int64_t>(1, PianoRollPattern::toTicks(note.lengthSteps));
                    if (rawEnd <= cStart || rawStart >= cEnd) continue;
                    const std::int64_t start = std::max(rawStart, cStart);
                    const std::int64_t end = std::min(rawEnd, cEnd);
                    if (end <= start) continue;
                    dest.push_back({note.performance.channel, std::clamp(note.pitch, 0, 127), start - cStart + tickShift,
                                    end - start, velocityToMidi(note.velocity)});
                }
            }
            continue;
        }

        const bool isInstrument = rack.channels[ci].isInstrument();
        if (!isInstrument && rack.info[ci].sample.empty()) continue;
        const int role = isInstrument ? -1 : classifyRackRole(rack, c);
        const int basePitch = isInstrument ? rack::stepPitchBaseNote
            : (role >= 0 ? gmDrumPitchForRole(static_cast<rack_groove::Role>(role)) : (36 + (c % 46)));

        const int rate = pat.rowRate(c);
        const int up = rack::rowRateUp[static_cast<std::size_t>(rate)];
        const int down = rack::rowRateDown[static_cast<std::size_t>(rate)];
        const int own = std::max(1, pat.rowLength(c));
        const double rowTicks = static_cast<double>(PianoRollPattern::ticksPerStep) * static_cast<double>(down) / static_cast<double>(up);

        const std::int64_t firstStep = std::max<std::int64_t>(0, cStart / PianoRollPattern::ticksPerStep - 2);
        const std::int64_t lastStep = cEnd / PianoRollPattern::ticksPerStep + 1;
        for (std::int64_t n = firstStep; n <= lastStep; ++n) {
            const int step = static_cast<int>(n % patLen);
            if (step % down != 0) continue;
            const std::int64_t pass = n / patLen;
            const double stepTick = rackStepTick(n, rack.swing);
            for (int sub = 0; sub < up; ++sub) {
                const auto rowStepIdx = static_cast<std::size_t>(((step / down) * up + sub) % own);
                const rack::Step& s = pat.steps[ci][rowStepIdx];
                if (!s.on || s.probability == 0 || !rack::conditionMet(s.condition, pass)) continue;
                const int hits = std::clamp(static_cast<int>(s.ratchet), 1, rack::maxRatchet);
                const double spacing = rowTicks / static_cast<double>(hits);
                const double gateFrac = static_cast<double>(std::clamp(static_cast<int>(s.gate), 1, rack::fullGate)) / 100.0;
                const std::int64_t gateTicks = std::max<std::int64_t>(1, std::llround(spacing * gateFrac));
                const double rowOffset = rowTicks * static_cast<double>(sub)
                    + rowTicks * static_cast<double>(std::min<int>(s.nudge, rack::maxNudge)) / 100.0;
                const int pitch = std::clamp(basePitch + static_cast<int>(s.pitch), 0, 127);
                const int vel = std::clamp(static_cast<int>(s.velocity), 1, 127);

                for (int k = 0; k < hits; ++k) {
                    const std::int64_t hStart = std::llround(stepTick + rowOffset + spacing * static_cast<double>(k));
                    if (hStart < cStart || hStart >= cEnd) continue;
                    const std::int64_t hEnd = std::min(cEnd, hStart + gateTicks);
                    if (hEnd <= hStart) continue;
                    const ExportNote note{isInstrument ? 0 : gmDrumChannel, pitch, hStart - cStart + tickShift, hEnd - hStart, vel};
                    if (isInstrument) melodicNotes[c].push_back(note);
                    else drumNotes.push_back(note);
                }
            }
        }
    }
}

inline ExportResult writeMidiFile(const juce::File& target,
                                  const juce::MidiFile& midi,
                                  int format,
                                  int noteCount,
                                  std::int64_t lengthTicks) {
    ExportResult res;
    res.format = format;
    res.trackCount = midi.getNumTracks();
    res.noteCount = noteCount;
    res.lengthTicks = lengthTicks;
    if (target == juce::File{}) {
        res.error = "No output file chosen.";
        return res;
    }
    if (!target.getParentDirectory().createDirectory().wasOk()) {
        res.error = "Could not create folder for " + target.getFileName() + ".";
        return res;
    }
    juce::TemporaryFile temp(target);
    {
        auto out = temp.getFile().createOutputStream();
        if (out == nullptr || !out->openedOk()) {
            res.error = "Could not open " + target.getFileName() + " for writing.";
            return res;
        }
        out->setPosition(0);
        out->truncate();
        if (!midi.writeTo(*out, format)) {
            res.error = "Could not encode MIDI data for " + target.getFileName() + ".";
            return res;
        }
        out->flush();
    }
    if (!temp.overwriteTargetFileWithTemporary()) {
        res.error = "Could not save " + target.getFileName() + ".";
        return res;
    }
    res.ok = true;
    return res;
}

} // namespace detail

inline juce::MidiFile buildClipMidiFile(const PianoRollPattern& pattern,
                                        const ClipExportOptions& options = {},
                                        ExportResult* result = nullptr) {
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(ticksPerQuarter);

    const int ch = std::clamp(options.channel, 1, 16);
    std::vector<ExportNote> notes;
    notes.reserve(pattern.notes.size());
    for (const auto& n : pattern.notes) {
        if (n.performance.portamento || n.probability <= 0.0f) continue;
        notes.push_back({n.performance.channel != 0 ? n.performance.channel : ch, n.pitch,
                         std::max<std::int64_t>(0, PianoRollPattern::toTicks(n.startStep)),
                         std::max<std::int64_t>(1, PianoRollPattern::toTicks(n.lengthSteps)),
                         velocityToMidi(n.velocity)});
    }
    std::vector<detail::SwitchedNote> switched;
    for (const auto& n : pattern.notes)
        if (n.performance.keySwitch >= 0 && !n.performance.portamento && n.probability > 0.0f)
            switched.push_back({std::max<std::int64_t>(0, PianoRollPattern::toTicks(n.startStep)),
                                n.performance.channel != 0 ? n.performance.channel : ch, n.performance.keySwitch});
    detail::addKeySwitches(switched, notes);
    sanitizeNotes(notes);

    std::int64_t clipEnd = static_cast<std::int64_t>(std::max(1, pattern.loopSteps)) * PianoRollPattern::ticksPerStep;
    for (const auto& n : notes) clipEnd = std::max(clipEnd, n.startTicks + n.lengthTicks);

    const int num = timeline::validMeter(options.numerator, options.denominator) ? options.numerator : 4;
    const int den = timeline::validMeter(options.numerator, options.denominator) ? options.denominator : 4;
    std::vector<detail::TimedEvent> meta{
        {0, 1, 0, juce::MidiMessage::timeSignatureMetaEvent(num, den)},
        {0, 2, 0, juce::MidiMessage::tempoMetaEvent(tempoMicroseconds(options.bpm))},
    };
    const int format = options.midiFileType == 1 ? 1 : 0;
    for (const auto point : pattern.controllers) {
        if (!pattern.validControllerPoint(point)) continue;
        meta.push_back(detail::controllerEvent(point, point.tick, ch));
    }
    midi.addTrack(detail::buildSequence(options.trackName, notes, std::move(meta), clipEnd));

    if (result != nullptr) {
        result->ok = true;
        result->format = format;
        result->trackCount = midi.getNumTracks();
        result->noteCount = static_cast<int>(notes.size());
        result->lengthTicks = clipEnd;
        result->error = {};
    }
    return midi;
}

inline juce::MidiFile buildRackPatternMidiFile(const rack::Project& rack,
                                               int patternIndex,
                                               double bpm = 120.0,
                                               int numerator = 4,
                                               int denominator = 4,
                                               ExportResult* result = nullptr) {
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(ticksPerQuarter);
    if (!rack.validPattern(patternIndex)) {
        if (result != nullptr) *result = {false, 0, 0, 0, 0, "Invalid Channel Rack pattern."};
        return midi;
    }

    const int patLen = std::max(1, rack.pattern(patternIndex).length);
    const std::int64_t patTicks = static_cast<std::int64_t>(patLen) * PianoRollPattern::ticksPerStep;
    std::vector<ExportNote> drumNotes;
    std::map<int, std::vector<ExportNote>> melodicNotes;
    detail::collectRackPatternNotes(rack, patternIndex, 0, patTicks, 0, false, drumNotes, melodicNotes);
    sanitizeNotes(drumNotes);
    std::erase_if(melodicNotes, [](const auto& kv) { return kv.second.empty(); });

    const auto& rawName = rack.patternNames[static_cast<std::size_t>(patternIndex)];
    const juce::String patName = rawName.empty()
        ? "Pattern " + juce::String(patternIndex + 1)
        : juce::String::fromUTF8(rawName.c_str(), static_cast<int>(rawName.size()));
    const int num = timeline::validMeter(numerator, denominator) ? numerator : 4;
    const int den = timeline::validMeter(numerator, denominator) ? denominator : 4;

    int totalNotes = static_cast<int>(drumNotes.size());
    std::int64_t totalEnd = patTicks;
    for (const auto& n : drumNotes) totalEnd = std::max(totalEnd, n.startTicks + n.lengthTicks);
    for (const auto& [chIdx, list] : melodicNotes) {
        totalNotes += static_cast<int>(list.size());
        for (const auto& n : list) totalEnd = std::max(totalEnd, n.startTicks + n.lengthTicks);
    }

    std::vector<detail::TimedEvent> conductorMeta{
        {0, 1, 0, juce::MidiMessage::timeSignatureMetaEvent(num, den)},
        {0, 2, 0, juce::MidiMessage::tempoMetaEvent(tempoMicroseconds(bpm))},
    };

    int format = 0;
    if (melodicNotes.empty()) {
        format = 0;
        midi.addTrack(detail::buildSequence(patName, drumNotes, std::move(conductorMeta), totalEnd));
    } else {
        format = 1;
        midi.addTrack(detail::buildSequence(patName, {}, std::move(conductorMeta), totalEnd));
        if (!drumNotes.empty())
            midi.addTrack(detail::buildSequence("Drums", drumNotes, {}, totalEnd));
        int nextCh = 0;
        for (auto& [chIdx, list] : melodicNotes) {
            const int midiCh = detail::nextMelodicChannel(nextCh);
            for (auto& n : list) if (n.channel == 0) n.channel = midiCh;
            sanitizeNotes(list);
            const auto& chName = rack.info[static_cast<std::size_t>(chIdx)].name;
            const juce::String label = chName.empty()
                ? "Channel " + juce::String(chIdx + 1)
                : juce::String::fromUTF8(chName.c_str(), static_cast<int>(chName.size()));
            midi.addTrack(detail::buildSequence(label, list, {}, totalEnd));
        }
    }

    if (result != nullptr) {
        result->ok = true;
        result->format = format;
        result->trackCount = midi.getNumTracks();
        result->noteCount = totalNotes;
        result->lengthTicks = totalEnd;
        result->error = {};
    }
    return midi;
}

inline juce::MidiFile buildSongMidiFile(const ProjectDocument& doc,
                                        const SongExportOptions& options = {},
                                        ExportResult* result = nullptr) {
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(ticksPerQuarter);

    const std::int64_t songEnd = doc.timeline.length();
    const std::int64_t rangeStart = std::clamp<std::int64_t>(options.fromTick, 0, songEnd);
    const std::int64_t rangeEnd = options.toTick < 0 ? songEnd : std::clamp<std::int64_t>(options.toTick, rangeStart, songEnd);
    const std::int64_t spanTicks = std::max<std::int64_t>(0, rangeEnd - rangeStart);

    const timeline::TempoMap tempoMap{doc.timeline.tempoChanges, static_cast<double>(doc.bpm)};
    const auto meterMap = doc.timeline.meterMap();

    // Track 0 conductor: sequence name, tempo map, meter changes, and markers.
    std::vector<detail::TimedEvent> conductorMeta;
    const auto startMeter = meterMap.barAt(static_cast<double>(rangeStart)).meter;
    conductorMeta.push_back({0, 1, 0, juce::MidiMessage::timeSignatureMetaEvent(startMeter.numerator, startMeter.denominator)});
    for (const auto& mc : doc.timeline.meterChanges) {
        const auto mcTick = meterMap.tickOfBar(mc.bar);
        if (mcTick > rangeStart && mcTick < rangeEnd && timeline::validMeter(mc.numerator, mc.denominator))
            conductorMeta.push_back({mcTick - rangeStart, 1, 0,
                                     juce::MidiMessage::timeSignatureMetaEvent(mc.numerator, mc.denominator)});
    }
    conductorMeta.push_back({0, 2, 0, juce::MidiMessage::tempoMetaEvent(tempoMicroseconds(tempoMap.tempoAt(static_cast<double>(rangeStart))))});
    for (const auto& tc : doc.timeline.tempoChanges) {
        if (tc.tick > rangeStart && tc.tick < rangeEnd && std::isfinite(tc.bpm) && tc.bpm > 0.0)
            conductorMeta.push_back({tc.tick - rangeStart, 2, 0, juce::MidiMessage::tempoMetaEvent(tempoMicroseconds(tc.bpm))});
    }
    if (options.includeMarkers) {
        for (const auto& m : doc.timeline.markers) {
            const bool atWholeSongEnd = options.toTick < 0 && m.tick == rangeEnd;
            if (m.tick < rangeStart || (m.tick >= rangeEnd && !atWholeSongEnd) || m.name.empty()) continue;
            const auto name = juce::String::fromUTF8(m.name.c_str(), static_cast<int>(m.name.size()));
            conductorMeta.push_back({m.tick - rangeStart, 3, 0, juce::MidiMessage::textMetaEvent(markerMetaType, name)});
        }
    }

    const int tracks = doc.trackCount();
    SoloState soloState;
    std::vector<int> resolvedOutput(static_cast<std::size_t>(tracks), -1);
    for (int t = 0; t < tracks; ++t) {
        const auto& settings = doc.tracks[static_cast<std::size_t>(t)].settings;
        const int out = settings.output >= 0 && settings.output < maxBuses && doc.buses[static_cast<std::size_t>(settings.output)].used
            ? settings.output : -1;
        resolvedOutput[static_cast<std::size_t>(t)] = out;
        soloState.addTrack(out, settings.solo);
    }
    for (int b = 0; b < maxBuses; ++b)
        if (doc.buses[static_cast<std::size_t>(b)].used) soloState.addBus(b, doc.buses[static_cast<std::size_t>(b)].settings.solo);

    auto trackAudible = [&](int t) {
        if (options.includeMutedTracks) return true;
        const auto& settings = doc.tracks[static_cast<std::size_t>(t)].settings;
        const int out = resolvedOutput[static_cast<std::size_t>(t)];
        if (settings.mute) return false;
        if (out >= 0 && doc.buses[static_cast<std::size_t>(out)].settings.mute) return false;
        return soloState.trackHeard(out, settings.solo);
    };

    std::vector<ExportNote> rackDrumNotes;
    std::map<int, std::vector<ExportNote>> rackMelodicNotes;
    struct TrackBucket {
        juce::String name;
        std::vector<ExportNote> notes;
        std::vector<detail::TimedEvent> controllers;
    };
    std::vector<TrackBucket> exportedTracks;
    int nextCh = 0;
    int totalNotes = 0;
    std::int64_t songMaxEnd = spanTicks;

    for (int t = 0; t < tracks; ++t) {
        if (!trackAudible(t)) continue;
        const bool trackDrums = doc.tracks[static_cast<std::size_t>(t)].settings.instrument == 1;
        std::vector<ExportNote> trackNotes;
        std::vector<detail::TimedEvent> controllers;

        for (const auto& r : doc.timeline.regions) {
            if (r.isPattern() || r.row != t || r.muted) continue;
            const std::int64_t overlapStart = std::max(r.start, rangeStart);
            const std::int64_t overlapEnd = std::min(r.end(), rangeEnd);
            if (overlapEnd <= overlapStart) continue;
            const std::int64_t cStart = r.offset + (overlapStart - r.start);
            const std::int64_t cEnd = r.offset + (overlapEnd - r.start);
            const std::int64_t tickShift = overlapStart - rangeStart;
            const auto clip = doc.placementContent(r);
            if (clip.isAudioClip()) continue;
            if (clip.rackClip != 0) {
                if (!options.includeRackPatterns) continue;
                const int patIdx = doc.rackPatternForClip(clip.rackClip);
                if (patIdx >= 0)
                    detail::collectRackPatternNotes(doc.channelRack, patIdx, cStart, cEnd, tickShift,
                                                    options.includeMutedTracks, rackDrumNotes, rackMelodicNotes);
                continue;
            }
            if (clip.pattern != nullptr) {
                const auto first = trackNotes.size();
                detail::collectPianoRollNotes(*clip.pattern, cStart, cEnd, tickShift, 0, trackNotes);
                // REQ-41: a following track is written as it is heard.
                const auto& settings = doc.tracks[static_cast<std::size_t>(t)].settings;
                if (settings.follow != nullptr && !trackDrums)
                    for (auto n = first; n < trackNotes.size(); ++n) {
                        const auto tick = rangeStart + trackNotes[n].startTicks;
                        const auto* written = chord_follow::chordAt(*settings.follow, tick);
                        const auto* now = doc.timeline.chordAt(tick);
                        if (written != nullptr && now != nullptr) trackNotes[n].pitch = chord_follow::followPitch(trackNotes[n].pitch, *written, *now);
                    }
                detail::collectPianoRollControllers(*clip.pattern, cStart, cEnd, tickShift, controllers);
            }
        }

        if (!trackNotes.empty() || !controllers.empty()) {
            const int trackChannel = trackDrums ? gmDrumChannel : detail::nextMelodicChannel(nextCh);
            for (auto& n : trackNotes) if (n.channel == 0) n.channel = trackChannel;
            for (auto& event : controllers) event.message.setChannel(trackChannel);
            sanitizeNotes(trackNotes);
            totalNotes += static_cast<int>(trackNotes.size());
            for (const auto& n : trackNotes) songMaxEnd = std::max(songMaxEnd, n.startTicks + n.lengthTicks);
            const auto trackName = doc.tracks[static_cast<std::size_t>(t)].name.isNotEmpty()
                ? doc.tracks[static_cast<std::size_t>(t)].name : ProjectDocument::defaultTrackName(t);
            exportedTracks.push_back({trackName, std::move(trackNotes), std::move(controllers)});
        }
    }

    if (options.includeRackPatterns) {
        for (const auto& r : doc.timeline.regions) {
            if (!r.isPattern() || r.muted) continue;
            const std::int64_t overlapStart = std::max(r.start, rangeStart);
            const std::int64_t overlapEnd = std::min(r.end(), rangeEnd);
            if (overlapEnd <= overlapStart) continue;
            const int patIdx = r.rackClip != 0 ? doc.rackPatternForClip(r.rackClip) : r.source;
            if (patIdx < 0) continue;
            const std::int64_t cStart = r.offset + (overlapStart - r.start);
            const std::int64_t cEnd = r.offset + (overlapEnd - r.start);
            const std::int64_t tickShift = overlapStart - rangeStart;
            detail::collectRackPatternNotes(doc.channelRack, patIdx, cStart, cEnd, tickShift,
                                            options.includeMutedTracks, rackDrumNotes, rackMelodicNotes);
        }
    }

    sanitizeNotes(rackDrumNotes);
    if (!rackDrumNotes.empty()) {
        totalNotes += static_cast<int>(rackDrumNotes.size());
        for (const auto& n : rackDrumNotes) songMaxEnd = std::max(songMaxEnd, n.startTicks + n.lengthTicks);
        exportedTracks.push_back({"Channel Rack Drums", std::move(rackDrumNotes), {}});
    }
    for (auto& [chIdx, notes] : rackMelodicNotes) {
        if (notes.empty()) continue;
        const int midiCh = detail::nextMelodicChannel(nextCh);
        for (auto& n : notes) if (n.channel == 0) n.channel = midiCh;
        sanitizeNotes(notes);
        totalNotes += static_cast<int>(notes.size());
        for (const auto& n : notes) songMaxEnd = std::max(songMaxEnd, n.startTicks + n.lengthTicks);
        const auto& chName = doc.channelRack.info[static_cast<std::size_t>(chIdx)].name;
        const juce::String label = chName.empty()
            ? "Rack " + juce::String(chIdx + 1)
            : juce::String::fromUTF8(chName.c_str(), static_cast<int>(chName.size()));
        exportedTracks.push_back({label, std::move(notes), {}});
    }

    const juce::String seqName = options.sequenceName.isNotEmpty() ? options.sequenceName : juce::String("Alien Studio Song");
    midi.addTrack(detail::buildSequence(seqName, {}, std::move(conductorMeta), songMaxEnd));
    for (auto& bucket : exportedTracks)
        midi.addTrack(detail::buildSequence(bucket.name, bucket.notes, std::move(bucket.controllers), songMaxEnd));

    if (result != nullptr) {
        result->ok = true;
        result->format = 1;
        result->trackCount = midi.getNumTracks();
        result->noteCount = totalNotes;
        result->lengthTicks = songMaxEnd;
        result->error = {};
    }
    return midi;
}

inline bool songHasExportableMidi(const ProjectDocument& doc,
                                  std::int64_t fromTick = 0,
                                  std::int64_t toTick = -1,
                                  bool includeMutedTracks = false) {
    SongExportOptions opts;
    opts.fromTick = fromTick;
    opts.toTick = toTick;
    opts.includeMutedTracks = includeMutedTracks;
    ExportResult res;
    buildSongMidiFile(doc, opts, &res);
    return res.trackCount > 1;
}

inline ExportResult exportClipToFile(const juce::File& target,
                                     const PianoRollPattern& pattern,
                                     const ClipExportOptions& options = {}) {
    if (pattern.empty())
        return {false, 0, 0, 0, 0, "This clip has no notes or controller points to export."};
    ExportResult built;
    const auto midi = buildClipMidiFile(pattern, options, &built);
    if (built.noteCount == 0 && pattern.controllers.empty())
        return {false, 0, 0, 0, 0, "This clip has no notes to export."};
    return detail::writeMidiFile(ensureMidiExtension(target), midi, built.format, built.noteCount, built.lengthTicks);
}

inline ExportResult exportRackPatternToFile(const juce::File& target,
                                            const rack::Project& rack,
                                            int patternIndex,
                                            double bpm = 120.0,
                                            int numerator = 4,
                                            int denominator = 4) {
    ExportResult built;
    const auto midi = buildRackPatternMidiFile(rack, patternIndex, bpm, numerator, denominator, &built);
    if (!built.ok) return built;
    if (built.noteCount == 0)
        return {false, 0, 0, 0, 0, "This pattern has no notes to export."};
    return detail::writeMidiFile(ensureMidiExtension(target), midi, built.format, built.noteCount, built.lengthTicks);
}

inline ExportResult exportSongToFile(const juce::File& target,
                                     const ProjectDocument& doc,
                                     const SongExportOptions& options = {}) {
    ExportResult built;
    const auto midi = buildSongMidiFile(doc, options, &built);
    if (built.trackCount <= 1 && !options.allowEmpty)
        return {false, 1, 0, 0, built.lengthTicks, "No MIDI notes or controller points in the selected Song range."};
    return detail::writeMidiFile(ensureMidiExtension(target), midi, built.format, built.noteCount, built.lengthTicks);
}

inline juce::String describeExport(const ExportResult& result, const juce::File& target) {
    if (!result.ok) return "MIDI export failed: " + result.error;
    const auto fileName = ensureMidiExtension(target).getFileName();
    const int musicalTracks = result.format == 1 && result.trackCount > 1 ? result.trackCount - 1 : result.trackCount;
    if (result.noteCount == 0)
        return "Exported MIDI to " + fileName + " (960 PPQ).";
    if (musicalTracks <= 1)
        return "Exported " + juce::String(result.noteCount) + " notes to " + fileName + " (960 PPQ).";
    return "Exported " + juce::String(musicalTracks) + " MIDI tracks (" + juce::String(result.noteCount)
        + " notes) to " + fileName + " (960 PPQ).";
}

} // namespace alien::midi_export
