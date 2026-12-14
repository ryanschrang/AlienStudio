#pragma once
// MusicXML clip import/export (C1 first slice): reads and writes a Piano Roll
// clip's note data as a MusicXML 3.1 score-partwise document. Message thread
// only: parses XML and allocates. No notation view, no compressed .mxl, and no
// Song-level arrangement export yet — those stay follow-ups.
#include "MidiClipImport.h"
#include "PianoRollSequence.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace alien::musicxml {

inline constexpr int ticksPerQuarter = PianoRollPattern::ticksPerStep * 4; // 960 PPQ
inline constexpr const char* musicXmlVersion = "3.1";

struct ClipNote {
    int pitch{60};             // 0..127 MIDI
    std::int64_t startTicks{}; // non-negative, project ticks (240 per sixteenth)
    std::int64_t lengthTicks{1};
    int velocity{100};         // 1..127
};

struct ClipOptions {
    juce::String partName{"Clip"};
    double bpm{120.0};
    int numerator{4}, denominator{4};
};

struct ExportResult {
    bool ok{};
    int noteCount{};
    int measureCount{};
    std::int64_t lengthTicks{};
    juce::String error;
};

struct ImportedClip {
    std::vector<ClipNote> notes; // sorted by start, then pitch
    int lengthTicks{};
    double fileTempo{};          // first <sound tempo="..."> or 0; never applied
    int beatsPerBar{4}, beatUnit{4};
    int barTicks{ticksPerQuarter * 4};
    int divisions{ticksPerQuarter};
    juce::String error;
    bool ok() const noexcept { return error.isEmpty(); }
};

inline juce::File ensureMusicXmlExtension(const juce::File& file) {
    if (file == juce::File{} || file.hasFileExtension("musicxml;xml")) return file;
    return juce::File(file.getFullPathName() + ".musicxml");
}

inline int velocityToMidi(float velocity) noexcept {
    const float v = std::isfinite(velocity) ? std::clamp(velocity, 0.0f, 1.0f) : 0.8f;
    return std::clamp(static_cast<int>(std::lround(v * 127.0f)), 1, 127);
}

inline float velocityFromMidi(int velocity) noexcept {
    return static_cast<float>(std::clamp(velocity, 1, 127)) / 127.0f;
}

inline int barTicksOf(int beats, int unit) noexcept {
    if (beats < 1 || beats > 255 || unit < 1 || unit > 64 || (unit & (unit - 1)) != 0) return 0;
    return beats * ticksPerQuarter * 4 / unit;
}

inline void sanitizeNotes(std::vector<ClipNote>& notes) {
    std::erase_if(notes, [](const ClipNote& n) { return n.lengthTicks <= 0; });
    for (auto& n : notes) {
        n.pitch = std::clamp(n.pitch, 0, 127);
        n.velocity = std::clamp(n.velocity, 1, 127);
        n.startTicks = std::max<std::int64_t>(0, n.startTicks);
        n.lengthTicks = std::max<std::int64_t>(1, n.lengthTicks);
    }
    std::sort(notes.begin(), notes.end(), [](const ClipNote& a, const ClipNote& b) {
        if (a.startTicks != b.startTicks) return a.startTicks < b.startTicks;
        if (a.pitch != b.pitch) return a.pitch < b.pitch;
        return a.lengthTicks > b.lengthTicks;
    });
    notes.erase(std::unique(notes.begin(), notes.end(), [](const ClipNote& a, const ClipNote& b) {
        return a.startTicks == b.startTicks && a.pitch == b.pitch;
    }), notes.end());
}

namespace detail {

inline constexpr const char* stepNames[12] = {
    "C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B"
};
inline constexpr int stepAlters[12] = {
    0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0
};

inline bool pitchFromMidi(int midi, juce::String& step, int& alter, int& octave) noexcept {
    if (midi < 0 || midi > 127) return false;
    const int pc = midi % 12;
    step = stepNames[pc];
    alter = stepAlters[pc];
    octave = midi / 12 - 1;
    return true;
}

inline int midiFromPitch(const juce::String& step, int alter, int octave) noexcept {
    int pc = -1;
    if (step.equalsIgnoreCase("C")) pc = 0;
    else if (step.equalsIgnoreCase("D")) pc = 2;
    else if (step.equalsIgnoreCase("E")) pc = 4;
    else if (step.equalsIgnoreCase("F")) pc = 5;
    else if (step.equalsIgnoreCase("G")) pc = 7;
    else if (step.equalsIgnoreCase("A")) pc = 9;
    else if (step.equalsIgnoreCase("B")) pc = 11;
    if (pc < 0) return -1;
    const int midi = (octave + 1) * 12 + pc + alter;
    return (midi >= 0 && midi <= 127) ? midi : -1;
}

inline std::vector<ClipNote> notesFromPattern(const PianoRollPattern& pattern) {
    std::vector<ClipNote> notes;
    notes.reserve(pattern.notes.size());
    for (const auto& n : pattern.notes) {
        if (n.performance.portamento || n.probability <= 0.0f) continue;
        notes.push_back({std::clamp(n.pitch, 0, 127),
                         std::max<std::int64_t>(0, PianoRollPattern::toTicks(n.startStep)),
                         std::max<std::int64_t>(1, PianoRollPattern::toTicks(n.lengthSteps)),
                         velocityToMidi(n.velocity)});
    }
    sanitizeNotes(notes);
    return notes;
}

// Lowest voice index with no overlap; grows the voice list as needed.
inline std::vector<int> assignVoices(const std::vector<ClipNote>& notes) {
    std::vector<std::int64_t> ends;
    std::vector<int> voices(notes.size(), 1);
    for (std::size_t i = 0; i < notes.size(); ++i) {
        int chosen = -1;
        for (std::size_t v = 0; v < ends.size(); ++v) {
            if (ends[v] <= notes[i].startTicks) { chosen = static_cast<int>(v); break; }
        }
        if (chosen < 0) {
            chosen = static_cast<int>(ends.size());
            ends.push_back(0);
        }
        ends[static_cast<std::size_t>(chosen)] = notes[i].startTicks + notes[i].lengthTicks;
        voices[i] = chosen + 1;
    }
    return voices;
}

inline juce::XmlElement* textElement(const char* tag, const juce::String& text) {
    auto* el = new juce::XmlElement(tag);
    el->addTextElement(text);
    return el;
}

inline juce::XmlElement* makePitch(int midi) {
    juce::String step;
    int alter = 0, octave = 4;
    if (!pitchFromMidi(midi, step, alter, octave)) return nullptr;
    auto* pitch = new juce::XmlElement("pitch");
    pitch->addChildElement(textElement("step", step));
    if (alter != 0) pitch->addChildElement(textElement("alter", juce::String(alter)));
    pitch->addChildElement(textElement("octave", juce::String(octave)));
    return pitch;
}

inline void appendRestOrGap(juce::XmlElement& measure, std::int64_t duration, int voice, int divisions) {
    if (duration <= 0) return;
    // MusicXML durations must be positive integers in division units. Split long
    // rests so a single rest never exceeds one measure's worth of ticks when
    // callers already clamp; here we just emit one rest of `duration`.
    auto* note = measure.createNewChildElement("note");
    note->createNewChildElement("rest");
    note->addChildElement(textElement("duration", juce::String(static_cast<juce::int64>(duration))));
    note->addChildElement(textElement("voice", juce::String(voice)));
    juce::ignoreUnused(divisions);
}

inline void appendNote(juce::XmlElement& measure, const ClipNote& n, int voice, bool chord) {
    auto* note = measure.createNewChildElement("note");
    if (chord) note->createNewChildElement("chord");
    if (auto* pitch = makePitch(n.pitch)) note->addChildElement(pitch);
    note->addChildElement(textElement("duration", juce::String(static_cast<juce::int64>(n.lengthTicks))));
    note->addChildElement(textElement("voice", juce::String(voice)));
    // MusicXML note dynamics attribute is a percent of forte; map MIDI 1..127 onto 1..100.
    note->setAttribute("dynamics", juce::String(velocityFromMidi(n.velocity) * 100.0, 2));
}

inline void writeVoiceIntoMeasure(juce::XmlElement& measure,
                                  const std::vector<ClipNote>& notes,
                                  const std::vector<int>& voices,
                                  int voice,
                                  std::int64_t mStart,
                                  std::int64_t mEnd,
                                  int divisions) {
    // Voices are assigned with no overlap, so each voice is a monophonic stream of
    // rests and notes (no <chord/>). Simultaneous pitches become separate voices.
    struct Slice { std::int64_t start{}, length{}; int pitch{}, velocity{}; };
    std::vector<Slice> slices;
    for (std::size_t i = 0; i < notes.size(); ++i) {
        if (voices[i] != voice) continue;
        const auto& n = notes[i];
        const auto rawEnd = n.startTicks + n.lengthTicks;
        if (rawEnd <= mStart || n.startTicks >= mEnd) continue;
        const auto start = std::max(n.startTicks, mStart);
        const auto end = std::min(rawEnd, mEnd);
        if (end <= start) continue;
        slices.push_back({start, end - start, n.pitch, n.velocity});
    }
    std::sort(slices.begin(), slices.end(), [](const Slice& a, const Slice& b) {
        if (a.start != b.start) return a.start < b.start;
        return a.pitch < b.pitch;
    });

    std::int64_t cursor = mStart;
    for (const auto& slice : slices) {
        if (slice.start > cursor) {
            appendRestOrGap(measure, slice.start - cursor, voice, divisions);
            cursor = slice.start;
        }
        appendNote(measure, {slice.pitch, slice.start, slice.length, slice.velocity}, voice, false);
        cursor = slice.start + slice.length;
    }
    if (cursor < mEnd) appendRestOrGap(measure, mEnd - cursor, voice, divisions);
}

inline juce::XmlElement::TextFormat musicXmlFormat() {
    // Omit a DOCTYPE line: JUCE's TextFormat.dtd writes a bare declaration that
    // juce::XmlDocument refuses to parse. The partwise root is enough for our reader
    // and for notation apps that accept MusicXML without a DTD.
    juce::XmlElement::TextFormat format;
    format.newLineChars = "\n";
    return format;
}

inline std::unique_ptr<juce::XmlElement> buildScore(const std::vector<ClipNote>& notes,
                                                    const ClipOptions& options,
                                                    std::int64_t lengthTicks,
                                                    ExportResult* result) {
    const int num = options.numerator >= 1 && options.numerator <= 64 ? options.numerator : 4;
    const int den = (options.denominator >= 1 && options.denominator <= 64
                     && (options.denominator & (options.denominator - 1)) == 0)
                        ? options.denominator : 4;
    const int barTicks = std::max(1, barTicksOf(num, den));
    // Pad to whole bars of the declared meter so import loop-growth matches MIDI import.
    const std::int64_t end = std::max(lengthTicks, static_cast<std::int64_t>(barTicks));
    const int measureCount = static_cast<int>((end + barTicks - 1) / barTicks);
    const std::int64_t paddedEnd = static_cast<std::int64_t>(measureCount) * barTicks;
    const auto voices = assignVoices(notes);
    int maxVoice = 1;
    for (int v : voices) maxVoice = std::max(maxVoice, v);

    auto score = std::make_unique<juce::XmlElement>("score-partwise");
    score->setAttribute("version", musicXmlVersion);
    auto* partList = score->createNewChildElement("part-list");
    auto* scorePart = partList->createNewChildElement("score-part");
    scorePart->setAttribute("id", "P1");
    const auto name = options.partName.isNotEmpty() ? options.partName : juce::String("Clip");
    scorePart->addChildElement(textElement("part-name", name));

    auto* part = score->createNewChildElement("part");
    part->setAttribute("id", "P1");

    // One measure spanning the whole clip keeps note onsets/lengths exact without
    // barline ties. A later notation view can reflow into engraved bars.
    auto* measure = part->createNewChildElement("measure");
    measure->setAttribute("number", "1");
    auto* attributes = measure->createNewChildElement("attributes");
    attributes->addChildElement(textElement("divisions", juce::String(ticksPerQuarter)));
    auto* key = attributes->createNewChildElement("key");
    key->addChildElement(textElement("fifths", "0"));
    auto* time = attributes->createNewChildElement("time");
    time->addChildElement(textElement("beats", juce::String(num)));
    time->addChildElement(textElement("beat-type", juce::String(den)));
    auto* clef = attributes->createNewChildElement("clef");
    clef->addChildElement(textElement("sign", "G"));
    clef->addChildElement(textElement("line", "2"));
    if (std::isfinite(options.bpm) && options.bpm > 0.0) {
        auto* direction = measure->createNewChildElement("direction");
        direction->setAttribute("placement", "above");
        auto* directionType = direction->createNewChildElement("direction-type");
        directionType->createNewChildElement("metronome");
        auto* sound = direction->createNewChildElement("sound");
        sound->setAttribute("tempo", juce::String(options.bpm, 2));
    }
    for (int voice = 1; voice <= maxVoice; ++voice) {
        if (voice > 1) {
            auto* backup = measure->createNewChildElement("backup");
            backup->addChildElement(textElement("duration", juce::String(static_cast<juce::int64>(paddedEnd))));
        }
        writeVoiceIntoMeasure(*measure, notes, voices, voice, 0, paddedEnd, ticksPerQuarter);
    }

    if (result != nullptr) {
        result->ok = true;
        result->noteCount = static_cast<int>(notes.size());
        result->measureCount = measureCount; // musical bars covered (time signature)
        result->lengthTicks = paddedEnd;
        result->error = {};
    }
    return score;
}

inline int readIntChild(const juce::XmlElement& el, const char* tag, int fallback = 0) {
    if (const auto* child = el.getChildByName(tag)) return child->getAllSubText().trim().getIntValue();
    return fallback;
}

inline double readDoubleAttr(const juce::XmlElement& el, const char* attr, double fallback = 0.0) {
    if (!el.hasAttribute(attr)) return fallback;
    return el.getDoubleAttribute(attr, fallback);
}

inline int noteVelocity(const juce::XmlElement& note) {
    if (note.hasAttribute("dynamics")) {
        const double pct = note.getDoubleAttribute("dynamics", 80.0);
        if (std::isfinite(pct) && pct > 0.0)
            return std::clamp(static_cast<int>(std::lround(pct / 100.0 * 127.0)), 1, 127);
    }
    return 100;
}

inline int parsePitch(const juce::XmlElement& note) {
    const auto* pitch = note.getChildByName("pitch");
    if (pitch == nullptr) return -1;
    const auto step = pitch->getChildElementAllSubText("step", {});
    const int alter = readIntChild(*pitch, "alter", 0);
    const int octave = readIntChild(*pitch, "octave", 4);
    return midiFromPitch(step, alter, octave);
}

inline void parseMeasure(const juce::XmlElement& measure,
                         ImportedClip& clip,
                         int& divisions,
                         std::map<int, std::int64_t>& voiceCursor,
                         std::map<int, std::int64_t>& voiceOnset,
                         std::int64_t& measureTick) {
    // Each measure restarts voice clocks at the measure origin; backup/forward move them.
    voiceCursor.clear();
    voiceOnset.clear();
    std::int64_t position = measureTick;
    std::int64_t farthest = measureTick;
    int lastVoice = 1;
    for (auto* el = measure.getFirstChildElement(); el != nullptr; el = el->getNextElement()) {
        const auto tag = el->getTagName();
        if (tag.equalsIgnoreCase("attributes")) {
            const int d = readIntChild(*el, "divisions", divisions);
            if (d > 0) divisions = d;
            if (const auto* time = el->getChildByName("time")) {
                const int beats = readIntChild(*time, "beats", clip.beatsPerBar);
                const int unit = readIntChild(*time, "beat-type", clip.beatUnit);
                if (const int bar = barTicksOf(beats, unit); bar > 0) {
                    clip.beatsPerBar = beats;
                    clip.beatUnit = unit;
                    clip.barTicks = bar;
                }
            }
            continue;
        }
        if (tag.equalsIgnoreCase("direction")) {
            if (const auto* sound = el->getChildByName("sound"); sound != nullptr && clip.fileTempo <= 0.0) {
                const double tempo = readDoubleAttr(*sound, "tempo", 0.0);
                if (std::isfinite(tempo) && tempo > 0.0) clip.fileTempo = tempo;
            }
            continue;
        }
        if (tag.equalsIgnoreCase("backup")) {
            const int dur = readIntChild(*el, "duration", 0);
            if (dur > 0 && divisions > 0) {
                const auto ticks = static_cast<std::int64_t>(std::llround(
                    static_cast<double>(dur) * ticksPerQuarter / static_cast<double>(divisions)));
                position = std::max<std::int64_t>(measureTick, position - ticks);
            }
            continue;
        }
        if (tag.equalsIgnoreCase("forward")) {
            const int dur = readIntChild(*el, "duration", 0);
            if (dur > 0 && divisions > 0) {
                const auto ticks = static_cast<std::int64_t>(std::llround(
                    static_cast<double>(dur) * ticksPerQuarter / static_cast<double>(divisions)));
                position += ticks;
                farthest = std::max(farthest, position);
            }
            continue;
        }
        if (!tag.equalsIgnoreCase("note")) continue;

        const int voice = std::max(1, readIntChild(*el, "voice", lastVoice));
        lastVoice = voice;
        const bool chord = el->getChildByName("chord") != nullptr;
        const int durDiv = std::max(0, readIntChild(*el, "duration", 0));
        const auto durTicks = divisions > 0
            ? static_cast<std::int64_t>(std::llround(
                  static_cast<double>(durDiv) * ticksPerQuarter / static_cast<double>(divisions)))
            : 0;

        if (chord) {
            if (const auto found = voiceOnset.find(voice); found != voiceOnset.end())
                position = found->second;
        } else if (const auto found = voiceCursor.find(voice); found != voiceCursor.end()) {
            // Continue after the previous primary note/rest in this voice. Chord
            // siblings leave `position` at the shared onset; this restores the advance.
            position = found->second;
        }

        if (el->getChildByName("rest") != nullptr) {
            if (!chord) {
                position += std::max<std::int64_t>(0, durTicks);
                voiceCursor[voice] = position;
                farthest = std::max(farthest, position);
            }
            continue;
        }

        const int pitch = parsePitch(*el);
        if (pitch < 0 || durTicks <= 0) {
            if (!chord) {
                position += std::max<std::int64_t>(0, durTicks);
                voiceCursor[voice] = position;
                farthest = std::max(farthest, position);
            }
            continue;
        }

        const auto onset = position;
        ClipNote note{pitch, onset, std::max<std::int64_t>(1, durTicks), noteVelocity(*el)};
        clip.notes.push_back(note);
        if (!chord) {
            voiceOnset[voice] = onset;
            position = onset + note.lengthTicks;
            voiceCursor[voice] = position;
            farthest = std::max(farthest, position);
        }
    }
    // Prefer the written musical bar length; allow a longer single clip measure.
    measureTick = std::max(measureTick + clip.barTicks, farthest);
}

} // namespace detail

inline std::unique_ptr<juce::XmlElement> buildClipXml(const PianoRollPattern& pattern,
                                                      const ClipOptions& options = {},
                                                      ExportResult* result = nullptr) {
    auto notes = detail::notesFromPattern(pattern);
    std::int64_t clipEnd = static_cast<std::int64_t>(std::max(1, pattern.loopSteps)) * PianoRollPattern::ticksPerStep;
    for (const auto& n : notes) clipEnd = std::max(clipEnd, n.startTicks + n.lengthTicks);
    if (notes.empty()) {
        if (result != nullptr) *result = {false, 0, 0, 0, "This clip has no notes to export."};
        return nullptr;
    }
    return detail::buildScore(notes, options, clipEnd, result);
}

inline ExportResult exportClipToFile(const juce::File& file,
                                     const PianoRollPattern& pattern,
                                     const ClipOptions& options = {}) {
    ExportResult result;
    const auto target = ensureMusicXmlExtension(file);
    auto score = buildClipXml(pattern, options, &result);
    if (score == nullptr) return result;
    if (target == juce::File{}) {
        result.ok = false;
        result.error = "No output file chosen.";
        return result;
    }
    if (!target.getParentDirectory().createDirectory().wasOk()) {
        result.ok = false;
        result.error = "Could not create folder for " + target.getFileName() + ".";
        return result;
    }
    juce::TemporaryFile temp(target);
    {
        auto out = temp.getFile().createOutputStream();
        if (out == nullptr || !out->openedOk()) {
            result.ok = false;
            result.error = "Could not open " + target.getFileName() + " for writing.";
            return result;
        }
        out->setPosition(0);
        out->truncate();
        score->writeTo(*out, detail::musicXmlFormat());
        out->flush();
    }
    if (!temp.overwriteTargetFileWithTemporary()) {
        result.ok = false;
        result.error = "Could not save " + target.getFileName() + ".";
        return result;
    }
    result.ok = true;
    result.error = {};
    return result;
}

inline juce::String describeExport(const ExportResult& result, const juce::File& file) {
    if (!result.ok) return "No changes: " + (result.error.isNotEmpty() ? result.error : juce::String("MusicXML export failed."));
    return "Exported " + juce::String(result.noteCount) + " notes to " + ensureMusicXmlExtension(file).getFileName()
         + " (" + juce::String(result.measureCount) + " measures).";
}

inline ImportedClip fromXml(const juce::XmlElement& root) {
    ImportedClip clip;
    if (!root.hasTagName("score-partwise")) {
        if (root.hasTagName("score-timewise"))
            clip.error = "This MusicXML file is score-timewise; Alien Studio reads score-partwise only.";
        else
            clip.error = "This is not a MusicXML score-partwise document Alien Studio can read.";
        return clip;
    }

    int divisions = ticksPerQuarter;
    std::int64_t measureTick = 0;
    std::map<int, std::int64_t> voiceCursor, voiceOnset;
    bool sawPart = false;
    for (auto* el = root.getFirstChildElement(); el != nullptr; el = el->getNextElement()) {
        if (!el->hasTagName("part")) continue;
        sawPart = true;
        measureTick = 0;
        voiceCursor.clear();
        voiceOnset.clear();
        for (auto* measure = el->getFirstChildElement(); measure != nullptr; measure = measure->getNextElement()) {
            if (!measure->hasTagName("measure")) continue;
            detail::parseMeasure(*measure, clip, divisions, voiceCursor, voiceOnset, measureTick);
        }
        break; // first part only in this slice
    }
    if (!sawPart) {
        clip.error = "This MusicXML file has no parts.";
        return clip;
    }

    clip.divisions = divisions;
    sanitizeNotes(clip.notes);
    if (clip.notes.empty()) {
        clip.error = "This MusicXML file has no notes.";
        return clip;
    }

    const int bar = std::max(1, clip.barTicks);
    int bars = 1;
    for (const auto& note : clip.notes)
        bars = std::max({bars, static_cast<int>(note.startTicks / bar) + 1,
                         static_cast<int>((note.startTicks + note.lengthTicks + bar - 1) / bar)});
    clip.lengthTicks = bars * bar;
    return clip;
}

inline ImportedClip read(const juce::String& xmlText) {
    ImportedClip clip;
    if (auto parsed = juce::XmlDocument::parse(xmlText)) return fromXml(*parsed);
    clip.error = "This is not MusicXML Alien Studio can read.";
    return clip;
}

inline ImportedClip read(const juce::File& path) {
    ImportedClip clip;
    if (!path.existsAsFile()) {
        clip.error = "Could not open " + path.getFileName() + ".";
        return clip;
    }
    const auto text = path.loadFileAsString();
    if (text.isEmpty()) {
        clip.error = "Could not open " + path.getFileName() + ".";
        return clip;
    }
    return read(text);
}

inline std::vector<PianoRollNote> pianoRollNotes(const ImportedClip& clip) {
    std::vector<PianoRollNote> notes;
    notes.reserve(clip.notes.size());
    for (const auto& n : clip.notes)
        notes.push_back({0, n.pitch, PianoRollPattern::fromTicks(static_cast<int>(n.startTicks)),
                         PianoRollPattern::fromTicks(static_cast<int>(n.lengthTicks)),
                         velocityFromMidi(n.velocity), 1.0f, {}, {}});
    return notes;
}

inline LoopGrowth loopGrowth(const ImportedClip& clip) noexcept {
    return {PianoRollPattern::fromTicks(clip.lengthTicks), clip.barTicks};
}

inline juce::String describe(const ImportedClip& clip, const NoteInsertResult& result, const juce::String& name) {
    if (!clip.ok()) return "No changes: " + clip.error;
    if (!result.changed()) return "No changes from " + name + ". Check the cursor and clip length.";
    juce::String text = "Imported " + juce::String(result.added) + " notes from " + name;
    if (result.grewLoop()) text << "; the clip was lengthened to hold them";
    if (result.skipped != 0) text << "; " << result.skipped << " past the clip's end were left out";
    if (result.trimmed != 0) text << "; " << result.trimmed << " were cut at the clip's end";
    if (clip.fileTempo > 0.0)
        text << ". The file's " << juce::roundToInt(clip.fileTempo) << " BPM is not applied; notes follow the project tempo";
    return text + ".";
}

} // namespace alien::musicxml
