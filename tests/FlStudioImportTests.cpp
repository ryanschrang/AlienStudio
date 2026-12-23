// IMPORT-FLP: reading FL Studio projects. Two small files saved by FL Studio (tests/fixtures/flp/NOTICE.txt) and
// event streams written here for what those files do not hold.
#include "FlStudioImport.h"
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << message << '\n'; std::exit(1); }
}

using namespace alien;
namespace fp = alien::foreign;
namespace fl = alien::flstudio;

struct Stream {
    juce::MemoryOutputStream events;
    void byte(int id, int value) { events.writeByte(static_cast<char>(id)); events.writeByte(static_cast<char>(value)); }
    void word(int id, int value) { events.writeByte(static_cast<char>(id)); events.writeShort(static_cast<short>(value)); }
    void dword(int id, juce::uint32 value) { events.writeByte(static_cast<char>(id)); events.writeInt(static_cast<int>(value)); }
    void data(int id, const juce::MemoryBlock& bytes) {
        events.writeByte(static_cast<char>(id));
        auto n = bytes.getSize();
        do { const auto part = static_cast<int>(n & 0x7f); n >>= 7; events.writeByte(static_cast<char>(part | (n ? 0x80 : 0))); } while (n);
        events.write(bytes.getData(), bytes.getSize());
    }
    void ascii(int id, const char* text) { data(id, juce::MemoryBlock(text, std::strlen(text) + 1)); }
    void text(int id, const juce::String& value) {
        juce::MemoryOutputStream out;
        for (int i = 0; i <= value.length(); ++i) out.writeShort(static_cast<short>(i < value.length() ? value[i] : 0));
        data(id, out.getMemoryBlock());
    }
    juce::MemoryBlock file() const {
        juce::MemoryOutputStream out;
        out.write("FLhd", 4); out.writeInt(6); out.writeShort(0); out.writeShort(4); out.writeShort(96);
        out.write("FLdt", 4); out.writeInt(static_cast<int>(events.getDataSize()));
        out.write(events.getData(), events.getDataSize());
        return out.getMemoryBlock();
    }
};

static void note(juce::MemoryOutputStream& out, int position, int channel, int length, int key, int velocity) {
    out.writeInt(position); out.writeShort(0x4000); out.writeShort(static_cast<short>(channel)); out.writeInt(length);
    out.writeShort(static_cast<short>(key)); out.writeShort(0);
    for (const int b : {120, 0, 64, 0, 64, velocity, 128, 128}) out.writeByte(static_cast<char>(b));
}

static void item(juce::MemoryOutputStream& out, int position, int index, int length) {
    out.writeInt(position); out.writeShort(0x5000); out.writeShort(static_cast<short>(index)); out.writeInt(length);
    out.writeShort(499); out.writeShort(0); out.writeShort(120); out.writeShort(64);
    out.writeInt(0x80808080); out.writeFloat(-1.0f); out.writeFloat(-1.0f);
    out.writeRepeatedByte(0, 28);   // a 60-byte record, as FL 21 to 24 write
}

static fp::Project read(const juce::MemoryBlock& bytes, const fl::Context& context) {
    fp::Project project;
    juce::String error;
    require(fl::read(bytes, context, project, error), error.toRawUTF8());
    return project;
}

static void synthetic() {
    Stream s;
    s.ascii(199, "24.1.0.1000");
    s.dword(156, 92500);
    s.byte(17, 3); s.byte(18, 4);
    s.word(65, 1);
    juce::MemoryOutputStream notes;
    note(notes, 0, 0, 96, 36, 100);
    note(notes, 192, 1, 48, 60, 128);
    s.data(224, notes.getMemoryBlock());
    s.word(64, 0); s.byte(21, 2); s.byte(22, 1); s.ascii(201, "Fruity Wrapper"); s.text(203, "Bass synth"); s.byte(0, 1);
    s.word(64, 1); s.byte(21, 0); s.byte(22, 2); s.text(203, "Kick"); s.byte(0, 0); s.text(196, "C:\\samples\\kick.wav");
    s.word(64, 2); s.byte(21, 0); s.text(203, "Vocal"); s.byte(0, 1); s.text(196, "vocal.wav");
    s.word(64, 3); s.byte(21, 5); s.text(203, "Insert volume");
    juce::MemoryOutputStream target;
    target.writeShort(0); target.writeShort(3); target.writeInt(0);
    target.writeShort(0x1fc0); target.writeShort(0x2000 + (1 << 6));
    s.data(227, target.getMemoryBlock());
    juce::MemoryOutputStream points;
    points.writeRepeatedByte(0, 17);
    points.writeInt(2);
    for (const auto& [delta, value] : {std::pair{0.0, 0.8}, std::pair{4.0, 0.4}}) {
        points.writeDouble(delta); points.writeDouble(value); points.writeFloat(0); points.writeInt(0);
    }
    s.data(234, points.getMemoryBlock());
    s.word(65, 1); s.text(193, "Groove");
    s.word(99, 0);
    juce::MemoryOutputStream playlist;
    item(playlist, 384, 0x5001, 768);
    item(playlist, 0, 2, 384);
    item(playlist, 768, 3, 384);
    s.data(233, playlist.getMemoryBlock());
    s.dword(148, 768); s.text(205, "Drop");
    for (int insert = 0; insert < 3; ++insert) {   // master, then the two channels' inserts
        if (insert == 1) s.text(204, "Low end");
        s.data(236, juce::MemoryBlock(12, true));
        s.data(235, juce::MemoryBlock("\x01", 1));
    }
    juce::MemoryOutputStream params;
    const auto param = [&](int id, int insert, int value) {
        params.writeInt(0); params.writeByte(static_cast<char>(id)); params.writeByte(31);
        params.writeShort(static_cast<short>(0x2000 + (insert << 6))); params.writeInt(value);
    };
    param(192, 0, 6400);
    param(192, 1, 6400);
    param(193, 1, -3200);
    s.data(225, params.getMemoryBlock());

    fl::Context context;
    context.media = [](const juce::String& path) { return path.endsWith("vocal.wav") ? juce::String("/audio/vocal.wav") : juce::String{}; };
    context.plugin = [](const dawproject::PluginRef&, PluginState&) { return false; };
    const auto p = read(s.file(), context);
    require(p.bpm == 92.5 && p.numerator == 3 && p.denominator == 4, "tempo and time signature");
    require(p.markers.size() == 1 && p.markers[0].beat == 8 && p.markers[0].name == "Drop", "markers");
    require(p.scenes.size() == 1 && p.scenes[0] == "Groove", "a pattern is a scene");
    require(p.master.gain == 0.5, "master volume");
    require(p.tracks.size() == 3, "one track per channel with something to play");
    const auto& synth = p.tracks[0];
    require(synth.name == "Bass synth" && synth.strip.gain == 0.5 && synth.strip.pan == -0.5 && !synth.strip.mute, "a channel alone on its insert takes its levels");
    require(synth.slots.size() == 1 && synth.slots[0].clip.length == 3 && synth.slots[0].clip.notes.size() == 1, "pattern in the launcher");
    require(synth.clips.size() == 1 && synth.clips[0].start == 4 && synth.clips[0].length == 8 && synth.clips[0].loop
            && synth.clips[0].loopLength == 3 && synth.clips[0].notes[0].pitch == 36, "pattern on the playlist");
    require(synth.clips[0].notes[0].length == 1 && std::abs(synth.clips[0].notes[0].velocity - 100.0f / 128.0f) < 0.001f, "note");
    require(synth.automation.size() == 1 && synth.automation[0].target == fp::Target::volume && synth.automation[0].points.size() == 2
            && synth.automation[0].points[0].beat == 8 && std::abs(synth.automation[0].points[0].value - 1.0) < 1.0e-9
            && synth.automation[0].points[1].beat == 12 && std::abs(synth.automation[0].points[1].value - 0.5) < 1.0e-9, "mixer automation");
    require(p.tracks[1].name == "Kick" && p.tracks[1].strip.mute && p.tracks[1].clips[0].notes[0].start == 2, "second channel");
    const auto& vocal = p.tracks[2];
    require(vocal.kind == fp::TrackKind::audio && vocal.clips.size() == 1 && vocal.clips[0].audioFile == "/audio/vocal.wav"
            && vocal.clips[0].start == 0 && vocal.clips[0].length == 4, "audio clip");
    require(p.notes.joinIntoString(" ").contains("Bass synth") && p.notes.joinIntoString(" ").contains("Kick"),
            "the missing plugin and the sample that has no sampler are reported");
    require(fp::build(p).error.isEmpty(), "builds a session");
}

static juce::MemoryBlock fixture(const char* name) {
    juce::MemoryBlock bytes;
    require(juce::File(juce::String(ALIEN_FLP_FIXTURES)).getChildFile(name).loadFileAsData(bytes), name);
    return bytes;
}

static void filesFromFlStudio() {
    const auto one = read(fixture("fl25_one_pattern.flp"), {});
    require(one.bpm == 120 && one.numerator == 4, "FL 25 tempo");
    require(one.scenes.size() == 1 && one.scenes[0] == "P1", "FL 25 pattern");
    require(one.tracks.size() == 1 && one.tracks[0].name == "Kick" && one.tracks[0].slots.size() == 1, "FL 25 channel");
    const auto& kick = one.tracks[0].slots[0].clip.notes;
    require(!kick.empty() && kick[0].start == 0 && kick[0].length == 0.5 && kick[0].pitch == 63, "FL 25 notes");
    require(fp::build(one).error.isEmpty(), "FL 25 builds");

    const auto two = read(fixture("fl26_automation.flp"), {});
    require(two.tracks.size() >= 1 && !two.tracks[0].clips.empty() && two.tracks[0].clips[0].start == 0, "FL 26 playlist");
    require(two.tracks[0].clips.size() == 8 && two.tracks[0].clips[7].start == 28, "FL 26 pattern clips");
    require(two.notes.joinIntoString(" ").contains("nothing plays into"), "its automation is for an unused insert");
    require(fp::build(two).error.isEmpty(), "FL 26 builds");
}

static void damagedFiles() {
    fp::Project p;
    juce::String error;
    require(!fl::read(juce::MemoryBlock("nonsense", 8), {}, p, error) && error.isNotEmpty(), "not an FL project");
    auto whole = fixture("fl25_one_pattern.flp");
    for (const std::size_t size : {std::size_t{21}, std::size_t{23}, std::size_t{60}, whole.getSize() / 2, whole.getSize() - 1}) {
        auto cut = whole;
        cut.setSize(size);
        fl::read(cut, {}, p, error);   // any answer, but no read past the end
    }
    juce::Random random(7);
    for (int round = 0; round < 300; ++round) {
        auto noisy = whole;
        for (int i = 0; i < 40; ++i)
            noisy[random.nextInt({22, static_cast<int>(noisy.getSize())})] = static_cast<char>(random.nextInt(256));
        if (fl::read(noisy, {}, p, error)) fp::build(p);
    }
}

int main() {
    synthetic();
    filesFromFlStudio();
    damagedFiles();
    std::cout << "FlStudioImportTests passed\n";
}
