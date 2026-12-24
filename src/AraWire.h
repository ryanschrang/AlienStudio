// PARITY-38 part 5: what crosses to a sandbox worker for ARA, and what a slot saves. No JUCE and no ARA SDK.
// Both ends are the same build on the same machine, so numbers are copied as they are.
#pragma once

#include "AraDocumentModel.h"

#include <cstddef>
#include <cstring>
#include <type_traits>

namespace alien::ara {

struct SourceFile {
    std::uint64_t key{};
    std::string path;   // the decoded audio, as SharedAudio wrote it
    bool operator==(const SourceFile&) const = default;
};
// How loud the host plays a region, as points in song seconds with straight lines between them. ARA has no notion of
// clip gain, fades or envelopes, so the worker applies them to what the plug-in renders.
struct LevelPoint { double seconds{}; float left{1.0f}, right{1.0f}; };
struct RegionLevel { std::vector<LevelPoint> points; };
// `levels` is in song order and the spans do not overlap; `gain` is the level anywhere outside them. `tailLevels` is the
// same for the crossfade tails, which are rendered apart and are silent outside their spans.
struct DocumentMessage { Document document; std::vector<SourceFile> files; std::vector<RegionLevel> levels{}; float gain{1.0f}; std::vector<RegionLevel> tailLevels{}; };
struct SlotState { std::vector<std::uint8_t> plugin, archive; };
// The transport position of one block, carried with its audio.
struct BlockPosition { std::int64_t samples{}; std::int64_t playing{}; };

namespace wire {
struct Writer {
    std::vector<std::uint8_t>& out;
    static constexpr bool writing = true;
    template <class T> void value(T& v) {
        static_assert(std::is_arithmetic_v<T>);
        const auto at = out.size();
        out.resize(at + sizeof v);
        std::memcpy(out.data() + at, &v, sizeof v);
    }
    void text(std::string& s) {
        auto length = static_cast<std::uint32_t>(s.size());
        value(length);
        out.insert(out.end(), s.begin(), s.end());
    }
    template <class T, class Each> void list(std::vector<T>& items, Each each) {
        auto count = static_cast<std::uint32_t>(items.size());
        value(count);
        for (auto& item : items) each(item);
    }
};
struct Reader {
    const std::uint8_t* at{};
    std::size_t left{};
    bool good{true};
    static constexpr bool writing = false;
    bool take(void* to, std::size_t bytes) {
        if (!good || bytes > left) return good = false;
        std::memcpy(to, at, bytes);
        at += bytes; left -= bytes;
        return true;
    }
    template <class T> void value(T& v) { take(&v, sizeof v); }
    void text(std::string& s) {
        std::uint32_t length = 0;
        value(length);
        if (!good || length > left) { good = false; return; }
        s.assign(reinterpret_cast<const char*>(at), length);
        at += length; left -= length;
    }
    template <class T, class Each> void list(std::vector<T>& items, Each each) {
        std::uint32_t count = 0;
        value(count);
        for (std::uint32_t i = 0; good && i < count; ++i) { T item{}; each(item); items.push_back(std::move(item)); }
    }
};
// One description of the layout, read and written.
template <class Stream> void visit(Stream& s, DocumentMessage& message) {
    auto& d = message.document;
    s.list(d.sources, [&](Source& x) { s.value(x.info.key); s.text(x.info.name); s.value(x.info.sampleRate); s.value(x.info.sampleCount); s.value(x.info.channels); });
    s.list(d.modifications, [&](Modification& x) { s.value(x.id); s.value(x.sourceKey); });
    s.list(d.sequences, [&](Sequence& x) { s.value(x.row); s.text(x.name); });
    s.list(d.regions, [&](PlaybackRegion& x) {
        s.value(x.id); s.value(x.modification); s.value(x.sequence);
        s.value(x.startInModification); s.value(x.durationInModification); s.value(x.startInPlayback); s.value(x.durationInPlayback);
        std::uint8_t muted = x.muted ? 1 : 0;
        s.value(muted);
        x.muted = muted != 0;
        std::uint8_t tail = x.tail ? 1 : 0;
        s.value(tail);
        x.tail = tail != 0;
    });
    s.list(d.tempo, [&](TempoEntry& x) { s.value(x.seconds); s.value(x.quarter); });
    s.list(d.bars, [&](BarSignature& x) { s.value(x.quarter); s.value(x.numerator); s.value(x.denominator); });
    s.list(message.files, [&](SourceFile& x) { s.value(x.key); s.text(x.path); });
    s.list(message.levels, [&](RegionLevel& x) { s.list(x.points, [&](LevelPoint& p) { s.value(p.seconds); s.value(p.left); s.value(p.right); }); });
    s.value(message.gain);
    s.list(message.tailLevels, [&](RegionLevel& x) { s.list(x.points, [&](LevelPoint& p) { s.value(p.seconds); s.value(p.left); s.value(p.right); }); });
}
inline constexpr char slotMagic[4]{'A', 'R', 'A', '1'};
}  // namespace wire

// Scales one block of the plug-in's output, which starts at `seconds` and advances `step` a sample. `right` may be
// null. No allocation: the worker's audio thread calls it.
inline void applyLevels(const std::vector<RegionLevel>& levels, float outside, double seconds, double step,
                        float* left, float* right, int frames) noexcept {
    std::size_t k = 0;
    for (int i = 0; i < frames; ++i) {
        const double at = seconds + step * i;
        while (k < levels.size() && (levels[k].points.empty() || levels[k].points.back().seconds <= at)) ++k;
        float l = outside, r = outside;
        if (k < levels.size() && at >= levels[k].points.front().seconds) {
            const auto& points = levels[k].points;
            const auto after = std::upper_bound(points.begin(), points.end(), at, [](double t, const LevelPoint& p) { return t < p.seconds; });
            const auto& a = *(after - 1);
            const auto& b = *after;
            const auto part = static_cast<float>((at - a.seconds) / (b.seconds - a.seconds));
            l = a.left + (b.left - a.left) * part;
            r = a.right + (b.right - a.right) * part;
        }
        left[i] *= l;
        if (right != nullptr) right[i] *= r;
    }
}

// One track's part of the document, with its sequence as row 0: what that track's instance is told.
inline Document forTrack(const Document& all, int row) {
    Document one;
    one.tempo = all.tempo;
    one.bars = all.bars;
    for (const auto& r : all.regions)
        if (r.sequence == row) { one.regions.push_back(r); one.regions.back().sequence = 0; }
    const auto uses = [&](std::uint64_t modification) {
        return std::any_of(one.regions.begin(), one.regions.end(), [&](const PlaybackRegion& r) { return r.modification == modification; });
    };
    for (const auto& m : all.modifications)
        if (uses(m.id)) one.modifications.push_back(m);
    for (const auto& s : all.sources)
        if (std::any_of(one.modifications.begin(), one.modifications.end(), [&](const Modification& m) { return m.sourceKey == s.info.key; }))
            one.sources.push_back(s);
    for (const auto& s : all.sequences)
        if (s.row == row && !one.regions.empty()) one.sequences.push_back({0, s.name});
    return one;
}

inline std::vector<std::uint8_t> encodeDocument(const DocumentMessage& message) {
    std::vector<std::uint8_t> out;
    wire::Writer writer{out};
    auto copy = message;
    wire::visit(writer, copy);
    return out;
}
inline std::optional<DocumentMessage> decodeDocument(const std::uint8_t* data, std::size_t bytes) {
    wire::Reader reader{data, bytes};
    DocumentMessage message;
    wire::visit(reader, message);
    if (!reader.good || reader.left != 0) return std::nullopt;
    return message;
}

// A slot's saved data: "ARA1", the plug-in state's length, that state, the ARA archive. Without an archive it is the
// plug-in's state as it always was.
inline std::vector<std::uint8_t> packSlotState(const SlotState& state) {
    if (state.archive.empty()) return state.plugin;
    std::vector<std::uint8_t> out(wire::slotMagic, wire::slotMagic + 4);
    wire::Writer writer{out};
    auto length = static_cast<std::uint64_t>(state.plugin.size());
    writer.value(length);
    out.insert(out.end(), state.plugin.begin(), state.plugin.end());
    out.insert(out.end(), state.archive.begin(), state.archive.end());
    return out;
}
inline SlotState unpackSlotState(const std::uint8_t* data, std::size_t bytes) {
    std::uint64_t length = 0;
    if (bytes >= 12 && std::memcmp(data, wire::slotMagic, 4) == 0) {
        std::memcpy(&length, data + 4, 8);
        if (length <= bytes - 12)
            return {{data + 12, data + 12 + length}, {data + 12 + length, data + bytes}};
    }
    return {{data, data + bytes}, {}};
}

}  // namespace alien::ara
