#pragma once

// EXPORT-FLP: writes a session as an FL Studio project (.flp): a channel and a mixer insert for every track, a
// pattern for every clip with notes, the playlist, audio clips, mixer names, levels and routing, tempo and markers.
// Written from published facts about the format and from files saved by FL Studio; no code or file of
// Image-Line's or of another parser. What a project cannot hold here is named in `notes`.
//
// Layout: "FLhd" (length 6: format, channel count, ticks per beat), "FLdt" (length), then events. An event's id
// gives its size: under 64 one byte, under 128 two, under 192 four, else a length-prefixed block. FL fills in
// whatever a project leaves out, so only what the session knows is written.

#include "DawProjectExport.h"
#include <cstring>
#include <map>

namespace alien::flstudio {

namespace detail {
inline constexpr int ticksPerBeat = 960;        // FL's finest
inline constexpr int playlistTracks = 500;
inline constexpr int insertLimit = 126;         // the master and 125 inserts
inline constexpr int unity = 12800;             // a mixer fader at 0 dB; its top is 16000

struct Stream {
    juce::MemoryOutputStream out;

    void byte(int id, int value) { out.writeByte(static_cast<char>(id)); out.writeByte(static_cast<char>(value)); }
    void word(int id, int value) { out.writeByte(static_cast<char>(id)); out.writeShort(static_cast<short>(value)); }
    void dword(int id, std::uint32_t value) { out.writeByte(static_cast<char>(id)); out.writeInt(static_cast<int>(value)); }
    void block(int id, const void* bytes, std::size_t size) {
        out.writeByte(static_cast<char>(id));
        auto left = size;
        do {
            const int part = static_cast<int>(left & 0x7f);
            left >>= 7;
            out.writeByte(static_cast<char>(part | (left != 0 ? 0x80 : 0)));
        } while (left != 0);
        out.write(bytes, size);
    }
    void block(int id, const juce::MemoryOutputStream& bytes) { block(id, bytes.getData(), bytes.getDataSize()); }
    void text(int id, const juce::String& value) {   // UTF-16, with its closing zero
        juce::MemoryOutputStream bytes;
        for (const auto c : value.substring(0, 255)) bytes.writeShort(static_cast<short>(c > 0xffff || c == 0 ? '?' : c));
        bytes.writeShort(0);
        block(id, bytes);
    }
};

struct ProjectWriter {
    const SessionProjectData& data;
    const dawproject::ExportContext& context;
    juce::StringArray& notes;

    struct Pattern { juce::String name; int channel{}; const PianoRollPattern* content{}; };
    struct Channel { juce::String name, sample; int insert{}, row{}; bool audio{}, enabled{true}; };
    struct Item { std::int64_t start{}, length{}; int index{}, track{}; double from{-1.0}, to{-1.0}; bool audio{}, muted{}; };
    struct Insert { juce::String name; double gain{1.0}, pan{}; std::vector<std::pair<int, double>> routes; };   // to, level

    std::vector<Pattern> patterns;                    // pattern id is the index plus one
    std::vector<Channel> channels;
    std::vector<Item> items;
    std::vector<Insert> inserts;                      // 0 is the master
    std::map<const SessionProjectClip*, int> patternOf;
    std::map<std::pair<int, juce::String>, int> audioChannel;   // (row, file) -> channel
    std::vector<int> rowChannel, rowInsert;
    std::array<int, maxBuses> busInsert{};
    std::array<int, maxReturns> returnInsert{};

    void say(const juce::String& text) { notes.addIfNotAlreadyThere(text); }
    static std::int64_t ticks(std::int64_t sessionTicks) {
        return static_cast<std::int64_t>(std::llround(static_cast<double>(sessionTicks) * ticksPerBeat / timeline::ticksPerBeat));
    }
    static std::int64_t stepTicks(double steps) { return static_cast<std::int64_t>(std::llround(steps * ticksPerBeat / 4.0)); }
    bool busUsed(int b) const { return b >= 0 && b < maxBuses && data.buses[static_cast<std::size_t>(b)].used; }
    juce::String trackName(int row) const {
        const auto& name = data.trackNames[static_cast<std::size_t>(row)];
        return name.isEmpty() ? "Track " + juce::String(row + 1) : name;
    }

    // ---- gathering ----------------------------------------------------------------------------------
    // A track's channel in the rack; made when the track first has notes, so an audio track has none.
    int channelFor(int row) {
        auto& channel = rowChannel[static_cast<std::size_t>(row)];
        if (channel < 0) {
            Channel c;
            c.name = trackName(row);
            c.row = row;
            c.insert = rowInsert[static_cast<std::size_t>(row)];
            c.enabled = !data.trackSettings[static_cast<std::size_t>(row)].mute;
            channel = static_cast<int>(channels.size());
            channels.push_back(c);
        }
        return channel;
    }

    int patternFor(const SessionProjectClip& clip, int row) {
        if (const auto found = patternOf.find(&clip); found != patternOf.end()) return found->second;
        if (patterns.size() >= 999) { say("The project holds more patterns than FL Studio takes; the rest were left out."); return 0; }
        patterns.push_back({clip.name, channelFor(row), &*clip.pattern});
        if (!clip.pattern->controllers.empty()) say("Controller, pitch bend and pressure data in clips was not exported.");
        return patternOf[&clip] = static_cast<int>(patterns.size());
    }

    int audioFor(const juce::String& path, int row) {
        const auto key = std::make_pair(row, path);
        if (const auto found = audioChannel.find(key); found != audioChannel.end()) return found->second;
        const juce::File file(path);
        if (!file.existsAsFile()) {
            say("Audio file \"" + file.getFileName() + "\" could not be read and was left out.");
            return audioChannel[key] = -1;
        }
        Channel c;
        c.name = file.getFileNameWithoutExtension();
        c.sample = path;
        c.audio = true;
        c.row = row;
        c.insert = rowInsert[static_cast<std::size_t>(row)];
        c.enabled = !data.trackSettings[static_cast<std::size_t>(row)].mute;
        channels.push_back(c);
        return audioChannel[key] = static_cast<int>(channels.size()) - 1;
    }

    void region(const timeline::Region& r) {
        const SessionProjectClip* source = nullptr;
        if (r.clip != 0) {
            if (const auto found = data.placementClips.find(r.clip); found != data.placementClips.end()) source = &found->second;
        } else if (r.rackClip == 0 && r.source >= 0 && r.source < data.sceneCount())
            source = &data.clips[static_cast<std::size_t>(r.source)][static_cast<std::size_t>(r.row)];
        if (source == nullptr) { say("Channel Rack clips on the Song were not exported."); return; }
        if (items.size() >= 20000) { say("The Song holds more clips than were exported."); return; }
        Item item;
        item.start = ticks(r.start);
        item.length = std::max<std::int64_t>(1, ticks(r.length));
        item.track = std::min(r.row, playlistTracks - 1);
        item.muted = r.muted;
        if (source->audioFilePath.isNotEmpty()) {
            const int channel = audioFor(source->audioFilePath, r.row);
            if (channel < 0) return;
            if (r.reversed) say("Reversed audio clips play forwards in FL Studio.");
            if (!r.warp.empty() || r.loopSource || r.transpose != 0 || r.detune != 0)
                say("Warped, looped and transposed audio plays at its own speed and pitch in FL Studio.");
            if (std::abs(r.gain - 1.0) > 1.0e-3 || r.fadeIn > 0 || r.fadeOut > 0) say("Clip gain and fades were not exported.");
            item.index = channel;
            item.audio = true;
            if (r.audioOffset > 1.0e-6) {   // an audio clip's offsets are in milliseconds
                item.from = r.audioOffset * 1000.0;
                item.to = item.from + static_cast<double>(item.length) / ticksPerBeat * 60000.0 / data.bpm;
            }
            items.push_back(item);
            return;
        }
        if (source->pattern->empty()) return;
        const int id = patternFor(*source, r.row);
        if (id == 0) return;
        item.index = 0x5000 + id;
        // A pattern does not repeat inside one playlist clip, so a looped region becomes one clip for each pass.
        const auto content = std::max<std::int64_t>(1, stepTicks(source->pattern->loopSteps));
        auto offset = ticks(r.offset) % content;
        auto left = item.length;
        while (left > 0 && items.size() < 20000) {
            Item pass = item;
            pass.length = std::min(left, content - offset);
            if (offset > 0 || pass.length < content) {   // a pattern clip's offsets are in ticks
                pass.from = static_cast<double>(offset);
                pass.to = static_cast<double>(offset + pass.length);
            }
            items.push_back(pass);
            item.start += pass.length;
            left -= pass.length;
            offset = 0;
        }
    }

    static Insert insertOf(const juce::String& name, const TrackSettings& s) {
        Insert i;
        i.name = name;
        i.gain = std::isfinite(s.gain) ? s.gain : 1.0;
        i.pan = std::clamp(static_cast<double>(s.pan), -1.0, 1.0);
        return i;
    }

    void gather() {
        const int rows = data.trackCount();
        inserts.push_back({"Master", std::isfinite(data.masterGain) ? data.masterGain : 1.0, 0.0, {}});
        rowChannel.assign(static_cast<std::size_t>(rows), -1);
        rowInsert.assign(static_cast<std::size_t>(rows), 0);
        busInsert.fill(0);
        returnInsert.fill(0);
        const auto add = [&](const juce::String& name, const TrackSettings& s) {
            if (static_cast<int>(inserts.size()) >= insertLimit) {
                say("The project has more tracks than FL Studio's mixer has inserts; the last ones play straight into the master.");
                return 0;
            }
            inserts.push_back(insertOf(name, s));
            return static_cast<int>(inserts.size()) - 1;
        };
        for (int row = 0; row < rows; ++row) {
            const auto at = static_cast<std::size_t>(row);
            rowInsert[at] = add(trackName(row), data.trackSettings[at]);
        }
        for (int b = 0; b < maxBuses; ++b)
            if (busUsed(b)) busInsert[static_cast<std::size_t>(b)] = add(data.buses[static_cast<std::size_t>(b)].name, data.buses[static_cast<std::size_t>(b)].settings.asTrack());
        for (int r = 0; r < maxReturns; ++r)
            if (data.returns[static_cast<std::size_t>(r)].used)
                returnInsert[static_cast<std::size_t>(r)] = add(data.returns[static_cast<std::size_t>(r)].name, data.returns[static_cast<std::size_t>(r)].settings.asTrack());

        // Routing: a track or group plays into its group, else the master; sends go to the returns.
        const auto target = [&](int output) { return busUsed(output) ? busInsert[static_cast<std::size_t>(output)] : 0; };
        const auto route = [&](int from, int output, const TrackSettings* sends) {
            if (from == 0) return;
            auto& i = inserts[static_cast<std::size_t>(from)];
            const int to = target(output);
            i.routes.emplace_back(to == from ? 0 : to, 1.0);
            if (sends == nullptr) return;
            for (int r = 0; r < maxReturns; ++r) {
                const int toReturn = returnInsert[static_cast<std::size_t>(r)];
                if (toReturn == 0 || sends->send[static_cast<std::size_t>(r)] <= 0.0f) continue;
                if (sends->sendPre[static_cast<std::size_t>(r)]) say("Pre-fader sends became post-fader; FL Studio's mixer sends after the fader.");
                i.routes.emplace_back(toReturn, std::min(1.25, static_cast<double>(sends->send[static_cast<std::size_t>(r)])));
            }
        };
        for (int row = 0; row < rows; ++row)
            route(rowInsert[static_cast<std::size_t>(row)], data.trackSettings[static_cast<std::size_t>(row)].output, &data.trackSettings[static_cast<std::size_t>(row)]);
        for (int b = 0; b < maxBuses; ++b)
            if (busUsed(b)) route(busInsert[static_cast<std::size_t>(b)], data.buses[static_cast<std::size_t>(b)].settings.output, nullptr);
        for (int r = 0; r < maxReturns; ++r) route(returnInsert[static_cast<std::size_t>(r)], -1, nullptr);

        // Every clip with notes is a pattern, Session's first so that they keep their order.
        for (int scene = 0; scene < data.sceneCount(); ++scene)
            for (int row = 0; row < rows; ++row) {
                const auto& cell = data.clips[static_cast<std::size_t>(scene)][static_cast<std::size_t>(row)];
                if (cell.audioFilePath.isNotEmpty()) audioFor(cell.audioFilePath, row);
                else if (!cell.pattern->empty()) patternFor(cell, row);
            }
        std::vector<const timeline::Region*> regions;
        for (const auto& r : data.timeline.regions) {
            if (r.row < 0 || r.row >= rows) { say("Channel Rack lanes were not exported."); continue; }
            regions.push_back(&r);
        }
        std::stable_sort(regions.begin(), regions.end(), [](const auto* x, const auto* y) { return x->start < y->start; });
        for (const auto* r : regions) region(*r);

        bool plugins = !data.masterPlugins.instrument.descriptionXml.isEmpty() || !data.masterPlugins.effects.empty();
        for (const auto& rack : data.plugins) plugins = plugins || !rack.instrument.descriptionXml.isEmpty() || !rack.effects.empty();
        for (const auto& rack : data.busPlugins) plugins = plugins || !rack.effects.empty();
        for (const auto& rack : data.returnPlugins) plugins = plugins || !rack.effects.empty();
        if (plugins) say("Plugins were not exported; add them again in FL Studio.");
        if (!patterns.empty()) say("Instruments are not part of the exported project; give each channel an instrument in FL Studio.");
        if (!data.timeline.automationLanes.empty() || !data.timeline.mixLanes.empty()) say("Automation was not exported.");
        if (!data.timeline.tempoChanges.empty()) say("Tempo changes along the song were not exported; the project plays at its first tempo.");
        const auto meter = data.timeline.meterMap();
        for (const auto& c : meter.changes)
            if (meter.tickOfBar(c.bar) > 0) say("Time signature changes along the song were not exported.");
    }

    // ---- writing ------------------------------------------------------------------------------------
    static void note(juce::MemoryOutputStream& out, std::int64_t at, int channel, std::int64_t length, int key, float velocity) {
        out.writeInt(static_cast<int>(at));
        out.writeShort(0x4000);
        out.writeShort(static_cast<short>(channel));
        out.writeInt(static_cast<int>(length));
        out.writeShort(static_cast<short>(std::clamp(key, 0, 131)));
        out.writeShort(0);          // group
        out.writeByte(0x78);        // fine pitch, centred
        out.writeByte(0);
        out.writeByte(0x40);        // release
        out.writeByte(0);           // MIDI channel
        out.writeByte(0x40);        // pan, centred
        out.writeByte(static_cast<char>(std::clamp(juce::roundToInt(velocity * 128.0f), 1, 128)));
        out.writeByte(static_cast<char>(0x80));   // the two modulation values, centred
        out.writeByte(static_cast<char>(0x80));
    }

    static void playlistItem(juce::MemoryOutputStream& out, const Item& item, int id) {   // 88 bytes
        out.writeInt(static_cast<int>(item.start));
        out.writeShort(0x5000);
        out.writeShort(static_cast<short>(item.index));
        out.writeInt(static_cast<int>(item.length));
        out.writeShort(static_cast<short>(playlistTracks - 1 - item.track));   // counted from the last track
        out.writeShort(0);
        out.writeShort(0x78);
        out.writeShort(static_cast<short>(item.muted ? 0x2040 : 0x0040));
        out.writeInt(static_cast<int>(0x80806440u));
        if (item.from >= 0) { out.writeFloat(static_cast<float>(item.from)); out.writeFloat(static_cast<float>(item.to)); }
        else if (item.audio) { out.writeFloat(-1.0f); out.writeFloat(-1.0f); }
        else { out.writeInt(-1); out.writeInt(-1); }
        out.writeInt(id);
        out.writeRepeatedByte(0, 16);
        out.writeFloat(item.audio ? 1.0f : 0.0f);
        out.writeRepeatedByte(0, 8);
        out.writeDouble(1.0);
        out.writeInt(0);
        out.writeInt(-1);
        out.writeRepeatedByte(0, 8);
    }

    static void parameter(juce::MemoryOutputStream& out, int insert, int id, int value) {   // 12 bytes
        out.writeInt(0);
        out.writeByte(static_cast<char>(id));
        out.writeByte(0x1f);        // without it FL Studio leaves the setting at its default
        out.writeShort(static_cast<short>(0x7000 + (insert << 6)));
        out.writeInt(value);
    }

    // What FL Studio writes about each playlist track; one the session says nothing about, at its defaults.
    static void playlistTrack(juce::MemoryOutputStream& out, int number) {   // 70 bytes
        out.writeInt(number);
        out.writeInt(0x00565148);
        out.writeInt(0);
        out.writeByte(1);
        out.writeFloat(1.0f);
        out.writeInt(-1);
        out.writeRepeatedByte(0, 9);
        out.writeByte(5);
        out.writeRepeatedByte(0, 7);
        out.writeByte(1);
        out.writeRepeatedByte(0, 14);
        out.writeRepeatedByte(0xff, 8);
        out.writeByte(1);
        out.writeRepeatedByte(0, 8);
    }

    juce::MemoryBlock project() {
        gather();
        Stream s;
        s.block(199, "26.1.7.5419", 12);   // the version whose layouts are written here
        s.dword(159, 5419);
        s.dword(169, 15);   // without these two FL Studio 2026 crashes when it draws an audio clip
        s.byte(28, 1);
        const auto meter = data.timeline.meterMap();
        const auto first = meter.meterAtBar(0);
        s.dword(156, static_cast<std::uint32_t>(std::llround(std::clamp(data.bpm, 10.0, 522.0) * 1000.0)));
        s.byte(17, std::clamp(first.numerator, 1, 16));
        s.byte(18, first.denominator == 2 || first.denominator == 8 || first.denominator == 16 ? first.denominator : 4);

        for (std::size_t p = 0; p < patterns.size(); ++p) {
            juce::MemoryOutputStream bytes;
            std::vector<const PianoRollNote*> ordered;
            for (const auto& n : patterns[p].content->notes) ordered.push_back(&n);
            std::stable_sort(ordered.begin(), ordered.end(), [](const auto* x, const auto* y) { return x->startStep < y->startStep; });
            for (const auto* n : ordered)
                note(bytes, stepTicks(n->startStep), patterns[p].channel, std::max<std::int64_t>(1, stepTicks(n->lengthSteps)), n->pitch, n->velocity);
            s.word(65, static_cast<int>(p) + 1);
            s.block(224, bytes);
        }
        for (std::size_t c = 0; c < channels.size(); ++c) {
            const auto& channel = channels[c];
            s.word(64, static_cast<int>(c));
            s.byte(21, channel.audio ? 4 : 0);
            s.text(203, channel.name);
            s.byte(0, channel.enabled ? 1 : 0);
            s.byte(22, channel.insert);
            if (channel.audio) s.text(196, channel.sample);
        }
        for (std::size_t p = 0; p < patterns.size(); ++p) {
            s.word(65, static_cast<int>(p) + 1);
            s.text(193, patterns[p].name.isEmpty() ? "Pattern " + juce::String(p + 1) : patterns[p].name);
            s.dword(164, static_cast<std::uint32_t>(stepTicks(patterns[p].content->loopSteps)));
        }

        s.word(99, 0);
        s.text(241, "Arrangement");
        juce::MemoryOutputStream playlist;
        int id = 0;
        for (const auto& item : items) playlistItem(playlist, item, ++id);
        s.block(233, playlist);
        for (const auto& m : data.timeline.markers) {
            s.dword(148, static_cast<std::uint32_t>(std::min<std::int64_t>(ticks(m.tick), 0x07ffffff)));
            s.text(205, juce::String::fromUTF8(m.name.c_str()));
        }
        for (int track = 1; track <= playlistTracks; ++track) {
            juce::MemoryOutputStream bytes;
            playlistTrack(bytes, track);
            s.block(238, bytes);
            s.byte(43, 0);
        }

        juce::MemoryOutputStream parameters;
        bool lowered = false;
        for (std::size_t i = 0; i < inserts.size(); ++i) {
            const auto& insert = inserts[i];
            juce::MemoryOutputStream flags;
            flags.writeInt(0);
            flags.writeInt(i == 0 ? 0x0c : 0x4c);
            flags.writeInt(0);
            s.block(236, flags);
            if (i != 0) s.text(204, insert.name);
            for (int slot = 0; slot < 10; ++slot) s.word(98, slot);
            std::vector<unsigned char> routes(inserts.size(), 0);
            for (const auto& [to, level] : insert.routes) routes[static_cast<std::size_t>(to)] = 1;
            s.block(235, routes.data(), routes.size());
            // FL Studio 2026 stops responding on a project with an audio channel unless every insert also says
            // where it takes its input and sends its output: no input, and only the master to the audio device.
            s.dword(165, 3);
            s.dword(166, 1);
            s.byte(49, 0);
            s.dword(154, 0xffffffffu);
            s.dword(147, i == 0 ? 0u : 0xffffffffu);
            lowered = lowered || insert.gain > 1.25 + 1.0e-6;
            const int index = static_cast<int>(i);
            parameter(parameters, index, 192, juce::roundToInt(std::clamp(insert.gain, 0.0, 1.25) * unity));
            parameter(parameters, index, 193, juce::roundToInt(insert.pan * 6400.0));
            for (const auto& [to, level] : insert.routes)
                if (to != 0 || level != 1.0) parameter(parameters, index, 64 + to, juce::roundToInt(level * unity));
        }
        if (lowered) say("Levels above FL Studio's loudest fader setting were lowered to it.");
        s.block(225, parameters);

        juce::MemoryOutputStream file;
        file.write("FLhd", 4);
        file.writeInt(6);
        file.writeShort(0);
        file.writeShort(static_cast<short>(channels.size()));
        file.writeShort(static_cast<short>(ticksPerBeat));
        file.write("FLdt", 4);
        file.writeInt(static_cast<int>(s.out.getDataSize()));
        file.write(s.out.getData(), s.out.getDataSize());
        return file.getMemoryBlock();
    }
};
} // namespace detail

// The project's bytes.
inline juce::MemoryBlock bytes(const SessionProjectData& data, const dawproject::ExportContext& context, juce::StringArray& notes) {
    detail::ProjectWriter writer{data, context, notes};
    return writer.project();
}

// Writes `data` to `target`, replacing it only when the whole project was written.
inline bool write(const SessionProjectData& data, const juce::File& target, const dawproject::ExportContext& context,
                  juce::StringArray& notes, juce::String& error) {
    const auto block = bytes(data, context, notes);
    juce::TemporaryFile temporary(target);
    if (!temporary.getFile().replaceWithData(block.getData(), block.getSize())) { error = "The file could not be written."; return false; }
    if (!temporary.overwriteTargetFileWithTemporary()) { error = "The file could not be replaced."; return false; }
    return true;
}

} // namespace alien::flstudio
