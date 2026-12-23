#pragma once

// REQ-30: a project as another DAW describes it, and the one builder that turns it into a session.
// The importers (DawProjectImport.h and the others) fill a `Project` with what their file says, without knowing
// any of this app's limits; `build` fits it to them and says, in words for the person, everything it changed or
// left out. Times are in quarter-note beats from the start of the song, the unit all the formats share.

#include "SessionProject.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace alien::foreign {

// `start` counts from the start of the clip's content, not of the song.
struct Note {
    double start{}, length{0.25};
    int pitch{60};
    float velocity{0.8f};
    int channel{};   // 0: none given; 1-16
};
struct Controller {
    double beat{};
    int controller{};   // MidiControllerPoint's numbering
    int value{};
};
struct Warp {
    double beat{}, seconds{};   // beat of the clip's content, second of the audio file
};
struct Clip {
    juce::String name;
    double start{}, length{};   // arrangement position; a slot's clip uses length only
    double offset{};            // beats of content skipped at the clip's start
    bool loop{};
    double loopStart{}, loopLength{};   // in content beats; 0 length: the whole content
    std::vector<Note> notes;
    std::vector<Controller> controllers;
    juce::String audioFile;   // non-empty: an audio clip (absolute path)
    double audioOffsetSeconds{};
    std::vector<Warp> warps;
    double gain{1.0}, fadeIn{}, fadeOut{};
    bool muted{}, reversed{};
    int transpose{}, detune{};
    bool isAudio() const { return audioFile.isNotEmpty(); }
};
struct Slot {
    int scene{};
    Clip clip;
};
enum class Target { volume, pan, send };
struct Point {
    double beat{};
    double value{};   // volume: linear gain; pan: -1 to 1; send: 0 to 1
    bool hold{};      // stays at this value until the next point
};
struct Automation {
    Target target{Target::volume};
    int send{};
    std::vector<Point> points;
};
struct Send {
    int target{};   // index into Project::returns
    double level{};
    bool pre{};
};
struct Strip {
    double gain{1.0}, pan{};
    bool mute{}, solo{};
    std::vector<Send> sends;
};
enum class TrackKind { midi, audio, group };
struct Track {
    juce::String name;
    int colour{-1};   // palette index, -1: by position
    TrackKind kind{TrackKind::midi};
    int group{-1};    // index of the group track it feeds, -1: the master
    Strip strip;
    std::vector<Clip> clips;   // arrangement
    std::vector<Slot> slots;   // launcher
    std::vector<Automation> automation;
    PluginRackState devices;   // already resolved to plugins this computer has
};
struct Return {
    juce::String name;
    Strip strip;
    PluginRackState devices;
};
struct TempoPoint { double beat{}, bpm{120.0}; };
struct MeterPoint { double beat{}; int numerator{4}, denominator{4}; };
struct Marker { double beat{}; juce::String name; };

struct Project {
    double bpm{120.0};
    int numerator{4}, denominator{4};
    std::vector<TempoPoint> tempoChanges;
    std::vector<MeterPoint> meterChanges;
    std::vector<Marker> markers;
    std::vector<juce::String> scenes;
    std::vector<Track> tracks;
    std::vector<Return> returns;
    Strip master;
    PluginRackState masterDevices;
    std::vector<Automation> masterAutomation;
    juce::StringArray notes;   // what the importer itself could not read
};

struct Built {
    SessionProjectData project;
    juce::StringArray notes;   // for the person: what was changed or left out
    juce::String error;        // non-empty: nothing could be imported
};

namespace detail {
inline constexpr double clipBeats = PianoRollPattern::maxLoopSteps / 4.0;   // the longest one clip can be
inline constexpr std::size_t maxUnrolledNotes = 200000;

inline std::int64_t ticks(double beats) {
    if (!std::isfinite(beats)) return 0;
    return static_cast<std::int64_t>(std::llround(std::clamp(beats, 0.0,
        static_cast<double>(timeline::maxLength) / timeline::ticksPerBeat) * timeline::ticksPerBeat));
}
inline double finite(double v, double fallback) { return std::isfinite(v) ? v : fallback; }

struct Builder {
    const Project& source;
    Built out;
    double longest{};   // beats the song must cover
    std::uint64_t nextClip{1};   // placement clip ids: opening the project gives each a new one

    // Not an aggregate: SessionProjectData's constructor is explicit, so MSVC cannot build `out` from {}.
    explicit Builder(const Project& project) : source(project) {}

    bool lengthen(std::int64_t end) {
        auto& t = out.project.timeline;
        const auto bars = t.meterMap().barsCovering(std::min(end, timeline::maxLength));
        t.lengthBars = std::max(t.lengthBars, static_cast<int>(std::min<std::int64_t>(bars, timeline::maxBars)));
        return end <= timeline::maxLength && bars <= timeline::maxBars;
    }

    void say(const juce::String& text) { out.notes.addIfNotAlreadyThere(text); }

    TrackSettings settings(const Strip& strip, const juce::String& name) {
        TrackSettings s;
        const double gain = finite(strip.gain, 1.0);
        if (gain > 2.0) say("Volume of \"" + name + "\" was lowered to +6 dB, the loudest a track can be.");
        s.gain = static_cast<float>(std::clamp(gain, 0.0, 2.0));
        s.pan = static_cast<float>(std::clamp(finite(strip.pan, 0.0), -1.0, 1.0));
        s.mute = strip.mute;
        s.solo = strip.solo;
        return s;
    }

    // Notes of `clip` as content, without positions past `span`.
    std::shared_ptr<const PianoRollPattern> pattern(const std::vector<Note>& notes, const std::vector<Controller>& controllers,
                                                    double from, double span) {
        auto p = std::make_shared<PianoRollPattern>();
        p->loopSteps = std::clamp(static_cast<int>(std::ceil(span * 4.0 - 1.0e-6)), 1, PianoRollPattern::maxLoopSteps);
        const double end = p->loopSteps / 4.0;
        for (const auto& n : notes) {
            const double start = n.start - from;
            if (!std::isfinite(start) || !std::isfinite(n.length) || start < -1.0e-9 || start >= end - 1.0e-9 || n.length <= 0) continue;
            if (n.pitch < 0 || n.pitch > 127) { say("Notes outside the MIDI range were left out."); continue; }
            const double length = std::min(n.length, end - std::max(0.0, start));
            const auto id = p->add(n.pitch, std::max(0.0, start) * 4.0, std::max(length * 4.0, PianoRollPattern::minLength),
                                   std::clamp(n.velocity, 1.0f / 127.0f, 1.0f));
            if (id == 0) say("A clip held more notes than " + juce::String(static_cast<int>(PianoRollPattern::maxNotes)) + "; the rest were left out.");
            else if (n.channel >= 1 && n.channel <= 16) p->notes.back().performance.channel = n.channel;
        }
        for (const auto& c : controllers) {
            const int tick = static_cast<int>(std::llround((c.beat - from) * 4.0 * PianoRollPattern::ticksPerStep));
            const MidiControllerPoint point{tick, c.controller, c.value};
            if (p->validControllerPoint(point)) p->setControllerPoint(point);
        }
        return p;
    }

    // A MIDI clip on the Song. A short loop stays a loop; anything else is written out and cut into clips that fit.
    void placeMidi(const Clip& clip, int row) {
        auto& data = out.project;
        const double start = std::max(0.0, finite(clip.start, 0.0));
        const double skipped = start - finite(clip.start, 0.0);
        const double length = finite(clip.length, 0.0) - skipped;
        if (length <= 0) return;
        const double offset = std::max(0.0, finite(clip.offset, 0.0) + skipped);
        const double loopLength = clip.loop && clip.loopLength > 0 ? clip.loopLength : 0.0;

        const auto add = [&](std::shared_ptr<const PianoRollPattern> notes, double at, double span, double inside) {
            const auto id = nextClip++;
            SessionProjectClip content;
            content.pattern = std::move(notes);
            content.name = clip.name.substring(0, 64);
            data.placementClips[id] = std::move(content);
            timeline::Region r;
            r.row = row;
            r.source = -1;
            r.clip = id;
            r.start = ticks(at);
            r.length = std::max<std::int64_t>(1, ticks(at + span) - r.start);
            r.offset = ticks(inside);
            r.muted = clip.muted;
            if (!data.timeline.place(r)) {
                data.placementClips.erase(id);
                say("Some clips did not fit on the Song and were left out.");
            } else longest = std::max(longest, at + span);
        };

        const double steps = loopLength * 4.0;
        if (loopLength > 0 && loopLength <= clipBeats && std::abs(steps - std::round(steps)) < 1.0e-6 && offset >= clip.loopStart - 1.0e-9) {
            add(pattern(clip.notes, clip.controllers, clip.loopStart, loopLength), start, length, std::fmod(offset - clip.loopStart, loopLength));
            return;
        }

        std::vector<Note> flat;   // in beats from the clip's start on the Song
        std::vector<Controller> flatControllers;
        double cursor = 0.0, from = offset;
        while (cursor < length - 1.0e-9 && flat.size() < maxUnrolledNotes) {
            const double to = loopLength > 0 ? clip.loopStart + loopLength : offset + length;
            const double pass = std::min(length - cursor, to - from);
            if (pass <= 1.0e-9) break;
            for (auto n : clip.notes)
                if (n.start >= from - 1.0e-9 && n.start < from + pass - 1.0e-9) {
                    n.length = std::min(n.length, from + pass - n.start);
                    n.start = cursor + (n.start - from);
                    flat.push_back(n);
                }
            for (auto c : clip.controllers)
                if (c.beat >= from - 1.0e-9 && c.beat < from + pass - 1.0e-9) {
                    c.beat = cursor + (c.beat - from);
                    flatControllers.push_back(c);
                }
            cursor += pass;
            if (loopLength <= 0) break;
            from = clip.loopStart;
        }
        const int pieces = static_cast<int>(std::ceil(length / clipBeats - 1.0e-9));
        if (pieces > 1) say("Clips longer than 16 bars were split.");
        for (int i = 0; i < pieces && i < static_cast<int>(timeline::maxRegions); ++i) {
            const double at = i * clipBeats, span = std::min(clipBeats, length - at);
            add(pattern(flat, flatControllers, at, span), start + at, span, 0.0);
        }
    }

    // The Session cell that holds `file` for this track, made on first use.
    int audioScene(int row, const Clip& clip, std::map<juce::String, int>& cells) {
        if (const auto found = cells.find(clip.audioFile); found != cells.end()) return found->second;
        auto& data = out.project;
        for (int s = 0; s < data.sceneCount(); ++s) {
            auto& cell = data.clips[static_cast<std::size_t>(s)][static_cast<std::size_t>(row)];
            if (cell.audioFilePath.isNotEmpty() || !cell.pattern->empty()) continue;
            cell.audioFilePath = clip.audioFile;
            cells[clip.audioFile] = s;
            return s;
        }
        return -1;
    }

    void placeAudio(const Clip& clip, int row, std::map<juce::String, int>& cells) {
        auto& data = out.project;
        const int scene = audioScene(row, clip, cells);
        if (scene < 0) { say("A track used more audio files than there are scenes; the rest were left out."); return; }
        const double start = std::max(0.0, finite(clip.start, 0.0));
        const double length = finite(clip.length, 0.0) - (start - finite(clip.start, 0.0));
        if (length <= 0) return;
        timeline::Region r;
        r.row = row;
        r.source = scene;
        r.start = ticks(start);
        r.length = std::max<std::int64_t>(1, ticks(start + length) - r.start);
        r.offset = ticks(clip.offset);
        r.audioOffset = std::max(0.0, finite(clip.audioOffsetSeconds, 0.0));
        r.gain = std::clamp(finite(clip.gain, 1.0), 0.0, 64.0);
        r.fadeIn = std::min(r.length, ticks(clip.fadeIn));
        r.fadeOut = std::min(r.length, ticks(clip.fadeOut));
        r.muted = clip.muted;
        r.reversed = clip.reversed;
        r.loopSource = clip.loop;
        if (timeline::validClipPitch(clip.transpose, clip.detune)) { r.transpose = clip.transpose; r.detune = clip.detune; }
        else say("A clip was transposed further than two octaves; its pitch was left as recorded.");
        for (const auto& w : clip.warps) {
            const timeline::WarpMarker marker{ticks(w.beat), w.seconds};
            if (!std::isfinite(w.seconds) || w.seconds < 0 || w.beat < 0 || r.warp.size() >= timeline::maxWarpMarkers) continue;
            if (!r.warp.empty() && (marker.tick <= r.warp.back().tick || marker.seconds <= r.warp.back().seconds)) continue;
            r.warp.push_back(marker);
        }
        if (r.warp.size() < 2) r.warp.clear();
        if (!r.warp.empty()) r.audioOffset = std::max(0.0, timeline::warpSeconds(r.warp, static_cast<double>(r.offset)));
        if (!data.timeline.place(r)) say("Some audio clips did not fit on the Song and were left out.");
        else longest = std::max(longest, start + length);
    }

    static std::vector<automation::Point> points(const std::vector<Point>& source, float low, float high) {
        std::vector<Point> sorted = source;
        std::stable_sort(sorted.begin(), sorted.end(), [](const Point& a, const Point& b) { return a.beat < b.beat; });
        std::vector<automation::Point> result;
        for (const auto& p : sorted) {
            if (!std::isfinite(p.beat) || !std::isfinite(p.value) || p.beat < 0) continue;
            automation::Point point;
            point.tick = ticks(p.beat);
            point.value = std::clamp(static_cast<float>(p.value), low, high);
            point.curve = p.hold ? automation::Curve::hold : automation::Curve::linear;
            // Two points at one time are a jump: the first moves one tick earlier.
            if (!result.empty() && result.back().tick >= point.tick) {
                const bool room = point.tick > 0 && (result.size() < 2 || result[result.size() - 2].tick < point.tick - 1);
                if (room) result.back().tick = point.tick - 1; else result.pop_back();
            }
            if (result.size() >= automation::maxPoints) break;
            result.push_back(point);
        }
        return result;
    }

    void cover(const std::vector<Automation>& lanes) {
        for (const auto& lane : lanes)
            for (const auto& p : lane.points) longest = std::max(longest, finite(p.beat, 0.0));
    }

    Built run() {
        std::vector<const Track*> audible, groups;
        for (const auto& t : source.tracks) (t.kind == TrackKind::group ? groups : audible).push_back(&t);
        if (audible.empty() && groups.empty()) { out.error = "The file has no tracks to import."; return std::move(out); }
        if (audible.size() > static_cast<std::size_t>(maxSessionTracks)) {
            say("Only the first " + juce::String(maxSessionTracks) + " of " + juce::String(static_cast<int>(audible.size())) + " tracks were imported.");
            audible.resize(static_cast<std::size_t>(maxSessionTracks));
        }
        if (groups.size() > static_cast<std::size_t>(maxBuses)) {
            say("Only " + juce::String(maxBuses) + " group tracks fit; the others' tracks go straight to the master.");
            groups.resize(static_cast<std::size_t>(maxBuses));
        }
        out.notes.addArray(source.notes);

        int scenesWanted = std::max(sessionProjectSceneCount, static_cast<int>(source.scenes.size()));
        for (const auto* t : audible) {
            juce::StringArray files;
            int slots = 0;
            for (const auto& c : t->clips) if (c.isAudio()) files.addIfNotAlreadyThere(c.audioFile);
            for (const auto& s : t->slots) slots = std::max(slots, s.scene + 1);
            scenesWanted = std::max({scenesWanted, slots, slots + files.size()});
        }
        if (scenesWanted > maxSessionScenes) say("Only " + juce::String(maxSessionScenes) + " scenes fit; later ones were left out.");
        const int scenes = std::min(scenesWanted, maxSessionScenes);
        const int tracks = std::max(1, static_cast<int>(audible.size()));
        auto& data = out.project;
        data = SessionProjectData(tracks, scenes);

        const double bpm = finite(source.bpm, 120.0);
        data.bpm = std::clamp(bpm, timeline::minTempo, timeline::maxTempo);
        if (data.bpm != bpm) say("The tempo was outside 20-999 BPM and was limited.");
        data.timeline.tempo = data.bpm;
        for (int s = 0; s < scenes && s < static_cast<int>(source.scenes.size()); ++s)
            data.sceneNames[static_cast<std::size_t>(s)] = source.scenes[static_cast<std::size_t>(s)].substring(0, 64);

        // Returns first: sends name their slots.
        for (auto& r : data.returns) r = {};
        if (source.returns.size() > static_cast<std::size_t>(maxReturns)) say("Only " + juce::String(maxReturns) + " return tracks fit; sends to the others were dropped.");
        const int returns = static_cast<int>(std::min<std::size_t>(source.returns.size(), maxReturns));
        for (int r = 0; r < returns; ++r) {
            const auto& from = source.returns[static_cast<std::size_t>(r)];
            auto& to = data.returns[static_cast<std::size_t>(r)];
            to.used = true;
            to.name = from.name.isEmpty() ? defaultReturnName(r) : from.name.substring(0, 64);
            to.settings.gain = static_cast<float>(std::clamp(finite(from.strip.gain, 1.0), 0.0, 2.0));
            to.settings.pan = static_cast<float>(std::clamp(finite(from.strip.pan, 0.0), -1.0, 1.0));
            to.settings.mute = from.strip.mute;
            data.returnPlugins[static_cast<std::size_t>(r)] = from.devices;
        }
        // Group tracks become buses, indexed by their place among all source tracks.
        std::map<int, int> busOf;
        for (std::size_t b = 0; b < groups.size(); ++b) {
            auto& bus = data.buses[b];
            bus.used = true;
            bus.name = groups[b]->name.isEmpty() ? "Group " + juce::String(static_cast<int>(b) + 1) : groups[b]->name.substring(0, 64);
            const auto strip = settings(groups[b]->strip, bus.name);
            bus.settings.gain = strip.gain;
            bus.settings.pan = strip.pan;
            bus.settings.mute = strip.mute;
            data.busPlugins[b] = groups[b]->devices;
            busOf[static_cast<int>(groups[b] - source.tracks.data())] = static_cast<int>(b);
        }
        for (std::size_t b = 0; b < groups.size(); ++b)
            if (const auto parent = busOf.find(groups[b]->group); parent != busOf.end() && parent->second != static_cast<int>(b))
                data.buses[b].settings.output = parent->second;

        data.masterGain = static_cast<float>(std::clamp(finite(source.master.gain, 1.0), 0.0, 4.0));
        data.masterPlugins = source.masterDevices;

        for (int row = 0; row < static_cast<int>(audible.size()); ++row) {
            const auto& from = *audible[static_cast<std::size_t>(row)];
            const auto at = static_cast<std::size_t>(row);
            data.trackNames[at] = from.name.substring(0, 64);
            if (from.colour >= 0) data.trackColours[at] = from.colour;
            auto& s = data.trackSettings[at];
            s = settings(from.strip, from.name);
            if (const auto bus = busOf.find(from.group); bus != busOf.end()) s.output = bus->second;
            for (const auto& send : from.strip.sends) {
                if (send.target < 0 || send.target >= returns) { say("A send to a return that was not imported was dropped."); continue; }
                const double level = finite(send.level, 0.0);
                if (level > 1.0) say("Send levels above 0 dB were lowered to 0 dB.");
                s.send[static_cast<std::size_t>(send.target)] = static_cast<float>(std::clamp(level, 0.0, 1.0));
                s.sendPre[static_cast<std::size_t>(send.target)] = send.pre;
            }
            data.plugins[at] = from.devices;

            // Launcher slots before arrangement audio, so a slot keeps its own scene.
            std::map<juce::String, int> cells;
            for (const auto& slot : from.slots) {
                if (slot.scene < 0 || slot.scene >= scenes) continue;
                auto& cell = data.clips[static_cast<std::size_t>(slot.scene)][at];
                if (slot.clip.isAudio()) {
                    cell.audioFilePath = slot.clip.audioFile;
                    cell.audioLoop = slot.clip.loop;
                    cells.try_emplace(slot.clip.audioFile, slot.scene);
                } else {
                    const double span = slot.clip.loop && slot.clip.loopLength > 0 ? slot.clip.loopLength : slot.clip.length;
                    const double start = slot.clip.loop && slot.clip.loopLength > 0 ? slot.clip.loopStart : slot.clip.offset;
                    if (span > clipBeats) say("Launcher clips longer than 16 bars were shortened.");
                    cell.pattern = pattern(slot.clip.notes, slot.clip.controllers, start, std::min(span, clipBeats));
                }
            }
            for (const auto& clip : from.clips)
                if (clip.isAudio()) placeAudio(clip, row, cells);
                else placeMidi(clip, row);
            cover(from.automation);
        }
        cover(source.masterAutomation);
        for (const auto& m : source.markers) longest = std::max(longest, finite(m.beat, 0.0));
        for (const auto& t : source.tempoChanges) longest = std::max(longest, finite(t.beat, 0.0));
        song();
        lanes(audible, returns);
        data.selectedTrack = 0;
        data.selectedScene = 0;
        if (!data.valid()) out.error = "The imported project could not be made to fit Alien Studio.";
        return std::move(out);
    }

    // Time signatures, length, tempo and markers. Meter goes first: it decides where the bars fall.
    void song() {
        auto& t = out.project.timeline;
        if (timeline::validMeter(source.numerator, source.denominator)) {
            if (source.numerator != 4 || source.denominator != 4) t.setMeterChange(0, source.numerator, source.denominator);
        } else say("The time signature is not one Alien Studio has; 4/4 was used.");
        if (!lengthen(ticks(longest))) say("The song is longer than Alien Studio's limit and was cut off.");
        auto meters = source.meterChanges;
        std::stable_sort(meters.begin(), meters.end(), [](const MeterPoint& a, const MeterPoint& b) { return a.beat < b.beat; });
        for (const auto& m : meters) {
            const auto at = ticks(m.beat);
            const auto bar = t.meterMap().barsCovering(at);
            lengthen(at + timeline::ticksPerBar);
            if (timeline::validMeter(m.numerator, m.denominator)) t.setMeterChange(static_cast<int>(bar), m.numerator, m.denominator);
        }
        lengthen(ticks(longest));
        for (const auto& c : source.tempoChanges) {
            const auto at = ticks(c.beat);
            const double bpm = std::clamp(finite(c.bpm, out.project.bpm), timeline::minTempo, timeline::maxTempo);
            if (at == 0) { out.project.bpm = t.tempo = bpm; continue; }
            if (t.tempoChanges.size() >= timeline::maxTempoChanges) { say("Too many tempo changes; the later ones were left out."); break; }
            t.setTempoChange(at, bpm);
        }
        std::uint32_t id = 1;
        for (const auto& m : source.markers) {
            if (t.markers.size() >= timeline::maxMarkers) { say("Only " + juce::String(static_cast<int>(timeline::maxMarkers)) + " markers fit."); break; }
            while (t.findMarker(id) != nullptr) ++id;
            t.addMarkerWithId(id++, ticks(m.beat), timeline::Timeline::markerName(m.name.toStdString()));
        }
    }

    void lanes(const std::vector<const Track*>& audible, int returns) {
        auto& t = out.project.timeline;
        for (int row = 0; row < static_cast<int>(audible.size()); ++row)
            for (const auto& a : audible[static_cast<std::size_t>(row)]->automation) {
                automation::Lane lane;
                lane.track = row;
                if (a.target == Target::send) {
                    if (a.send < 0 || a.send >= returns) continue;
                    lane.parameter = static_cast<automation::Parameter>(static_cast<int>(automation::Parameter::sendA) + a.send);
                } else lane.parameter = a.target == Target::pan ? automation::Parameter::pan : automation::Parameter::volume;
                if (std::any_of(t.automationLanes.begin(), t.automationLanes.end(), [&](const automation::Lane& other) {
                        return other.track == lane.track && other.parameter == lane.parameter; })) continue;
                lane.points = points(a.points, automation::minimum(lane.parameter), automation::maximum(lane.parameter));
                if (!lane.points.empty()) t.automationLanes.push_back(std::move(lane));
            }
        for (const auto& a : source.masterAutomation) {
            if (a.target != Target::volume) { say("Master pan automation was left out."); continue; }
            automation::MixLane lane;
            lane.points = points(a.points, 0.0f, automation::maxMasterVolume);
            if (!lane.points.empty() && t.mixLanes.empty()) t.mixLanes.push_back(std::move(lane));
        }
    }
};
} // namespace detail

inline Built build(const Project& project) { return detail::Builder(project).run(); }

} // namespace alien::foreign
