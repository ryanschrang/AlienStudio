// EXPORT-FLP: writing FL Studio projects. The file must be a well-formed event stream, and what this app exports
// it must read back: channels, patterns, the playlist, audio clips, the mixer, tempo and markers.
#include "FlStudioExport.h"
#include "FlStudioImport.h"
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien;
namespace fp = alien::foreign;
namespace dp = alien::dawproject;
namespace fl = alien::flstudio;

struct Counts { int channels{}, patterns{}, items{}, notes{}, inserts{}, outputs{}, headerChannels{}, ticks{}; };

// Walks the stream the way FL Studio does: every event must end exactly where the next begins.
static Counts wellFormed(const juce::MemoryBlock& block) {
    const auto* d = static_cast<const unsigned char*>(block.getData());
    const auto size = block.getSize();
    const auto u16 = [&](std::size_t at) { return static_cast<int>(d[at] | (d[at + 1] << 8)); };
    const auto u32 = [&](std::size_t at) { return static_cast<std::size_t>(d[at]) | (static_cast<std::size_t>(d[at + 1]) << 8)
                                                  | (static_cast<std::size_t>(d[at + 2]) << 16) | (static_cast<std::size_t>(d[at + 3]) << 24); };
    require(size > 22 && std::memcmp(d, "FLhd", 4) == 0 && u32(4) == 6 && std::memcmp(d + 14, "FLdt", 4) == 0, "header");
    require(u32(18) == size - 22, "the data length covers the rest of the file");
    Counts c;
    c.headerChannels = u16(10);
    c.ticks = u16(12);
    std::set<int> channels, patterns;
    int tracks = 0, early = 0;
    std::size_t at = 22;
    bool first = true;
    while (at < size) {
        const int id = d[at++];
        require(!first || id == 199, "the version comes first");
        first = false;
        if (id < 64) {
            if (id == 28 && d[at] == 1) ++early;
            at += 1;
            continue;
        }
        if (id < 128) {
            require(at + 2 <= size, "a word event fits");
            if (id == 64) channels.insert(u16(at));
            if (id == 65) patterns.insert(u16(at));
            at += 2;
            continue;
        }
        if (id < 192) {
            if (id == 147) ++c.outputs;
            if (id == 169 && u32(at) == 15) ++early;
            at += 4;
            continue;
        }
        std::size_t length = 0;
        for (int shift = 0;; shift += 7) {
            require(at < size && shift < 35, "a block's length fits");
            const auto part = d[at++];
            length |= static_cast<std::size_t>(part & 0x7f) << shift;
            if ((part & 0x80) == 0) break;
        }
        require(length <= size - at, "a block fits");
        if (id == 224) { require(length % 24 == 0, "notes are 24 bytes each"); c.notes += static_cast<int>(length / 24); }
        if (id == 233) {
            require(length % 88 == 0, "playlist clips are 88 bytes each");
            for (std::size_t item = at; item < at + length; item += 88) {
                require(u16(item + 4) == 0x5000, "a playlist clip's marker");
                require(u16(item + 12) < 500, "a playlist clip sits on one of the 500 tracks");
            }
            c.items = static_cast<int>(length / 88);
        }
        if (id == 225) {
            require(length % 12 == 0, "mixer settings are 12 bytes each");
            for (std::size_t record = at; record < at + length; record += 12) require(d[record + 5] == 0x1f, "FL Studio takes a mixer setting");
        }
        if (id == 238) {
            require(length == 70 && u32(at) == static_cast<std::size_t>(++tracks), "the playlist tracks in order");
            require(at + length + 2 <= size && d[at + length] == 43 && d[at + length + 1] == 0, "each track record is closed");
        }
        if (id == 235) ++c.inserts;
        if (id == 193 || id == 203 || id == 204 || id == 205 || id == 196 || id == 241)
            require(length >= 2 && length % 2 == 0 && d[at + length - 1] == 0 && d[at + length - 2] == 0, "text is UTF-16 with its closing zero");
        at += length;
    }
    require(at == size, "the last event ends the file");
    // FL Studio 2026 crashes drawing an audio clip without these.
    require(early == 2 && tracks == 500, "the early events and all 500 playlist tracks");
    c.channels = static_cast<int>(channels.size());
    c.patterns = static_cast<int>(patterns.size());
    require(c.headerChannels == c.channels, "the header counts the channels");
    // FL Studio 2026 hangs on a project with an audio channel when an insert has no output event.
    require(c.outputs == c.inserts, "every insert says where its output goes");
    return c;
}

static const fp::Track* named(const fp::Project& p, const char* name) {
    for (const auto& t : p.tracks) if (t.name == name) return &t;
    return nullptr;
}
static bool near(double a, double b, double by = 1.0e-3) { return std::abs(a - b) <= by; }

static void readsBackWhatItWrote(const juce::File& root, const juce::File& keep) {
    const auto wav = root.getChildFile("take.wav");
    require(wav.replaceWithText("RIFFpretend"), "audio");

    fp::Project source;
    source.bpm = 96;
    source.numerator = 3;
    source.tempoChanges.push_back({12.0, 140.0});
    source.markers.push_back({3.0, juce::String::fromUTF8("Verse \xc3\xa9")});
    source.scenes = {"Intro"};
    fp::Track group; group.name = "Band"; group.kind = fp::TrackKind::group; group.strip.gain = 0.5;
    fp::Track bass; bass.name = "Bass"; bass.group = 0;
    bass.strip = {0.8, -0.5, true, false, {{0, 0.25, false}}};
    fp::Clip riff; riff.name = "Riff"; riff.start = 3; riff.length = 12; riff.loop = true; riff.loopLength = 3;
    riff.notes = {{0.0, 1.0, 40, 0.5f}, {1.5, 0.5, 43, 1.0f}, {2.0, 0.5, 40, 0.8f}};
    riff.controllers = {{0.0, 1, 64}};
    bass.clips.push_back(riff);
    fp::Clip slot; slot.name = "Slot"; slot.length = 3; slot.notes = {{0.0, 3.0, 36, 0.8f}};
    bass.slots.push_back({0, slot});
    bass.automation.push_back({fp::Target::volume, 0, {{0.0, 1.0}, {6.0, 0.25}}});
    fp::Track vox; vox.name = "Vox";
    fp::Clip audio; audio.start = 6; audio.length = 6; audio.audioFile = wav.getFullPathName();
    vox.clips.push_back(audio);
    fp::Clip late; late.start = 15; late.length = 3; late.audioFile = wav.getFullPathName(); late.audioOffsetSeconds = 0.5;
    vox.clips.push_back(late);
    source.tracks = {group, bass, vox};
    source.returns.push_back({"Hall", {}});
    source.master.gain = 0.9;
    const auto built = fp::build(source);
    require(built.error.isEmpty(), "source builds");

    juce::StringArray notes;
    juce::String error;
    const auto file = root.getChildFile("Out.flp");
    require(fl::write(built.project, file, {}, notes, error), "export");
    if (keep != juce::File{}) file.copyFileTo(keep);
    const auto said = notes.joinIntoString(" ");
    require(said.containsIgnoreCase("controller") && said.contains("Automation was not exported") && said.contains("Tempo changes")
            && said.contains("Instruments are not part"), "what was left out is named");

    juce::MemoryBlock block;
    require(file.loadFileAsData(block), "file");
    const auto counts = wellFormed(block);
    // Bass has notes (one channel); Vox has none of its own, only its audio file's channel.
    require(counts.channels == 2 && counts.patterns == 2 && counts.notes == 4, "channels, patterns and notes");
    require(counts.items == 6, "four passes of the looped clip and two audio clips");
    require(counts.inserts == 5, "the master and one insert for each track, group and return");
    require(counts.ticks == 960, "ticks per beat");

    fl::Context reader;
    reader.media = [](const juce::String& path) { return juce::File(path).existsAsFile() ? path : juce::String{}; };
    fp::Project again;
    require(fl::open(file, reader, again, error), "export reads back");
    require(again.bpm == 96.0 && again.numerator == 3 && again.denominator == 4, "tempo and time signature");
    require(again.markers.size() == 1 && again.markers[0].beat == 3.0 && again.markers[0].name == source.markers[0].name, "markers");
    require(near(again.master.gain, 0.9), "master volume");

    const auto* b = named(again, "Bass");
    require(b != nullptr && b->kind == fp::TrackKind::midi, "the notes' track");
    require(near(b->strip.gain, 0.8) && near(b->strip.pan, -0.5) && b->strip.mute, "its level, pan and mute");
    require(b->clips.size() == 4, "a looped clip is one playlist clip for each pass");
    for (std::size_t i = 0; i < b->clips.size(); ++i) {
        const auto& c = b->clips[i];
        require(c.start == 3.0 + 3.0 * static_cast<double>(i) && c.length == 3.0 && c.offset == 0.0 && c.name == "Riff", "where each pass plays");
        require(c.notes.size() == 3, "its notes");
        for (std::size_t n = 0; n < c.notes.size(); ++n) {
            const auto &x = riff.notes[n], &y = c.notes[n];
            require(x.start == y.start && x.length == y.length && x.pitch == y.pitch && near(x.velocity, y.velocity, 0.005), "notes");
        }
    }
    require(b->slots.size() == 2, "every clip with notes is a pattern");
    require(b->slots[0].clip.notes.size() == 1 && b->slots[0].clip.notes[0].pitch == 36 && b->slots[0].clip.notes[0].length == 3.0
            && b->slots[0].clip.length == 3.0, "Session's clips come first, with their length");
    // The importer reads a group as a return the track sends to in full, beside the real send.
    require(again.returns.size() == 2 && b->strip.sends.size() == 2, "routing");
    bool hall = false, band = false;
    for (const auto& s : b->strip.sends) {
        const auto& to = again.returns[static_cast<std::size_t>(s.target)];
        hall = hall || (to.name == "Hall" && near(s.level, 0.25));
        band = band || (to.name == "Band" && near(s.level, 1.0) && near(to.strip.gain, 0.5));
    }
    require(hall && band, "the send's level, and the group with its own level");

    const auto* v = named(again, "take");
    require(v != nullptr && v->kind == fp::TrackKind::audio && v->clips.size() == 2, "the audio file's channel and its clips");
    require(v->clips[0].start == 6.0 && v->clips[0].length == 6.0 && v->clips[0].audioFile == wav.getFullPathName()
            && v->clips[0].audioOffsetSeconds == 0.0, "an audio clip");
    require(v->clips[1].start == 15.0 && v->clips[1].length == 3.0 && near(v->clips[1].audioOffsetSeconds, 0.5), "an audio clip that starts inside its file");
}

static void staysWellFormedAtTheEdges(const juce::File& root) {
    juce::StringArray notes;
    {   // Nothing filled in at all.
        const SessionProjectData empty;
        const auto counts = wellFormed(fl::bytes(empty, {}, notes));
        require(counts.patterns == 0 && counts.items == 0 && counts.inserts >= 1, "an empty project still has its mixer");
    }
    {   // A loop that starts inside its notes, and a muted clip.
        fp::Project p;
        fp::Track t; t.name = "Lead";
        fp::Clip inside; inside.start = 8; inside.length = 6; inside.offset = 1; inside.loop = true; inside.loopLength = 4;
        inside.notes = {{1.0, 1.0, 60, 0.8f}, {2.5, 0.5, 62, 0.8f}};
        fp::Clip quiet; quiet.start = 16; quiet.length = 4; quiet.muted = true; quiet.notes = {{0.0, 1.0, 64, 0.8f}};
        t.clips = {inside, quiet};
        p.tracks = {t};
        const auto built = fp::build(p);
        require(built.error.isEmpty(), "builds");
        const auto block = fl::bytes(built.project, {}, notes);
        wellFormed(block);
        fp::Project again;
        juce::String error;
        require(fl::read(block, {}, again, error) && again.tracks.size() == 1 && again.tracks[0].clips.size() == 3, "reads back");
        const auto& c = again.tracks[0].clips;
        require(c[0].start == 8.0 && c[0].length == 3.0 && c[0].offset == 1.0 && !c[0].loop, "the first pass starts inside the notes");
        require(c[1].start == 11.0 && c[1].length == 3.0 && c[1].offset == 0.0 && !c[1].loop, "the next pass starts at the top");
        require(c[2].start == 16.0 && c[2].length == 4.0, "the muted clip is still there");
    }
    {   // An audio file that is gone: its clip is left out and named.
        fp::Project p;
        fp::Track t; t.name = "Gone";
        fp::Clip audio; audio.length = 4; audio.audioFile = root.getChildFile("gone.wav").getFullPathName();
        t.clips = {audio};
        p.tracks = {t};
        const auto built = fp::build(p);
        notes.clear();
        const auto counts = wellFormed(fl::bytes(built.project, {}, notes));
        require(notes.joinIntoString(" ").contains("gone.wav") && counts.items == 0 && counts.channels == 0, "a missing file is named and left out");
    }
}

int main(int argc, char** argv) {   // argv[1]: also keep a copy of the exported project there
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("AlienFlpExport", "", false);
    require(root.createDirectory().wasOk(), "temp folder");
    readsBackWhatItWrote(root, argc > 1 ? juce::File(juce::String::fromUTF8(argv[1])) : juce::File{});
    staysWellFormedAtTheEdges(root);
    root.deleteRecursively();
    std::cout << "FlStudioExportTests passed\n";
}
