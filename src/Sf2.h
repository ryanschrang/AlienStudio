#pragma once
// T2-02: SoundFont 2 (SF2) reader and player. No JUCE: parses an .sf2 held in memory and plays its presets.
// Part 1 (this file): the file format, zone and generator resolution, and a polyphonic player (looping, volume
// envelope, key and velocity ranges, tuning, pan, attenuation). Wiring it to a track, the file path in the project
// and the picker are part 2 (docs/SF2_DESIGN.md).
//
// Supported: 16-bit samples (smpl), mono and the halves of stereo pairs (each plays as its own zone, panned by the
// zone's own pan), preset and instrument zones with global zones, generators for ranges, tuning, root key, sample
// offsets, loop mode, attenuation, pan and the volume envelope (attack, hold, decay, sustain, release).
// Not supported (ignored, never an error): 24-bit sm24, modulators, filters, effects sends, LFOs, exclusive classes,
// the delay stage of the envelope, SF3 (Ogg-compressed samples; the file is refused).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace alien::sf2 {

inline constexpr std::size_t maxFileBytes = 512u * 1024u * 1024u;   // refuse anything larger than this
inline constexpr int maxVoices = 64;

namespace gen {
inline constexpr int startAddrsOffset = 0, endAddrsOffset = 1, startloopAddrsOffset = 2, endloopAddrsOffset = 3,
    startAddrsCoarse = 4, pan = 17, attackVolEnv = 34, holdVolEnv = 35, decayVolEnv = 36, sustainVolEnv = 37,
    releaseVolEnv = 38, instrument = 41, keyRange = 43, velRange = 44, startloopCoarse = 45, endloopCoarse = 50,
    initialAttenuation = 48, endAddrsCoarse = 12, coarseTune = 51, fineTune = 52, sampleID = 53, sampleModes = 54,
    scaleTuning = 56, overridingRootKey = 58, count = 61;
}

struct Generator { std::uint16_t op{}; std::int16_t amount{}; std::uint8_t lo{}, hi{}; };
struct Zone { std::vector<Generator> gens; };
struct Preset { std::string name; int program{}, bank{}; std::vector<Zone> zones; };
struct Instrument { std::string name; std::vector<Zone> zones; };
struct SampleHeader {
    std::string name;
    std::uint32_t start{}, end{}, startLoop{}, endLoop{}, rate{};
    int originalPitch{60}, correction{};
    int type{};
};

struct File {
    std::vector<std::int16_t> samples;
    std::vector<SampleHeader> headers;
    std::vector<Instrument> instruments;
    std::vector<Preset> presets;

    int findPreset(int bank, int program) const noexcept {
        for (std::size_t i = 0; i < presets.size(); ++i) if (presets[i].bank == bank && presets[i].program == program) return static_cast<int>(i);
        return -1;
    }
};

// What one sounding zone needs once preset and instrument generators are combined.
struct Resolved {
    std::array<int, gen::count> g{};
    int sample{-1};
};

inline std::array<int, gen::count> defaultGenerators() {
    std::array<int, gen::count> g{};
    g[gen::attackVolEnv] = g[gen::holdVolEnv] = g[gen::decayVolEnv] = g[gen::releaseVolEnv] = -12000;
    g[gen::scaleTuning] = 100;
    g[gen::overridingRootKey] = -1;
    g[gen::keyRange] = 127 << 8;   // low 0 in the low byte, high 127 in the high byte
    g[gen::velRange] = 127 << 8;
    return g;
}

namespace detail {
struct Reader {
    const std::uint8_t* p; std::size_t n; bool ok{true};
    std::uint32_t u32(std::size_t at) { if (at + 4 > n) { ok = false; return 0; } return p[at] | p[at + 1] << 8 | p[at + 2] << 16 | static_cast<std::uint32_t>(p[at + 3]) << 24; }
    std::uint16_t u16(std::size_t at) { if (at + 2 > n) { ok = false; return 0; } return static_cast<std::uint16_t>(p[at] | p[at + 1] << 8); }
    std::uint8_t u8(std::size_t at) { if (at + 1 > n) { ok = false; return 0; } return p[at]; }
    std::string name(std::size_t at) {
        std::string s;
        if (at + 20 > n) { ok = false; return s; }
        for (int i = 0; i < 20 && p[at + static_cast<std::size_t>(i)]; ++i) s.push_back(static_cast<char>(p[at + static_cast<std::size_t>(i)]));
        return s;
    }
};
struct Chunk { std::size_t at{}, size{}; bool found{}; };
// Finds a sub-chunk of a LIST (or the RIFF body) by its four-character id.
inline Chunk findChunk(Reader& r, std::size_t from, std::size_t to, const char* id) {
    for (std::size_t at = from; at + 8 <= to;) {
        const auto size = r.u32(at + 4);
        if (size > to - (at + 8)) return {};
        if (std::memcmp(r.p + at, id, 4) == 0) return {at + 8, size, true};
        at += 8 + size + (size & 1u);
    }
    return {};
}
inline Chunk findList(Reader& r, std::size_t from, std::size_t to, const char* type) {
    for (std::size_t at = from; at + 12 <= to;) {
        const auto size = r.u32(at + 4);
        if (size > to - (at + 8)) return {};
        if (std::memcmp(r.p + at, "LIST", 4) == 0 && size >= 4 && std::memcmp(r.p + at + 8, type, 4) == 0) return {at + 12, size - 4, true};
        at += 8 + size + (size & 1u);
    }
    return {};
}
// Reads the bag and generator tables into zones. `bags` and `gens` are the chunk offsets; `bagStart`..`bagEnd` the
// zone range of one preset or instrument.
inline bool readZones(Reader& r, const Chunk& bag, const Chunk& gens, std::uint32_t bagStart, std::uint32_t bagEnd, std::vector<Zone>& out) {
    const auto bagCount = bag.size / 4, genCount = gens.size / 4;
    if (bagStart > bagEnd || bagEnd >= bagCount) return false;   // the last bag is the terminator
    for (auto b = bagStart; b < bagEnd; ++b) {
        const auto g0 = r.u16(bag.at + b * 4), g1 = r.u16(bag.at + (b + 1) * 4);
        if (g0 > g1 || g1 > genCount) return false;
        Zone z;
        for (auto g = g0; g < g1; ++g) {
            const auto at = gens.at + static_cast<std::size_t>(g) * 4;
            Generator gn;
            gn.op = r.u16(at);
            gn.lo = r.u8(at + 2); gn.hi = r.u8(at + 3);
            gn.amount = static_cast<std::int16_t>(r.u16(at + 2));
            z.gens.push_back(gn);
        }
        out.push_back(std::move(z));
    }
    return r.ok;
}
}  // namespace detail

// Parses an SF2 held in memory. Returns nothing (and says why in `error`) for anything malformed, truncated, an SF3,
// or with a table index out of range; never reads past the buffer.
inline std::optional<File> parse(const std::uint8_t* data, std::size_t size, std::string* error = nullptr) {
    const auto fail = [&](const char* why) -> std::optional<File> { if (error) *error = why; return std::nullopt; };
    if (!data || size < 12 || size > maxFileBytes) return fail("not an SF2 file");
    detail::Reader r{data, size};
    if (std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "sfbk", 4) != 0) return fail("not a SoundFont (no RIFF sfbk header)");
    const auto riffSize = r.u32(4);
    const std::size_t end = std::min<std::size_t>(size, static_cast<std::size_t>(riffSize) + 8u);
    const auto info = detail::findList(r, 12, end, "INFO");
    if (info.found) {
        const auto ver = detail::findChunk(r, info.at, info.at + info.size, "ifil");
        if (ver.found && ver.size >= 2 && r.u16(ver.at) >= 3) return fail("SF3 (compressed) SoundFonts are not supported");
    }
    const auto sdta = detail::findList(r, 12, end, "sdta");
    const auto pdta = detail::findList(r, 12, end, "pdta");
    if (!sdta.found || !pdta.found) return fail("missing sample or preset data");
    const auto smpl = detail::findChunk(r, sdta.at, sdta.at + sdta.size, "smpl");
    if (!smpl.found) return fail("no 16-bit sample data");
    const auto from = pdta.at, to = pdta.at + pdta.size;
    const auto phdr = detail::findChunk(r, from, to, "phdr"), pbag = detail::findChunk(r, from, to, "pbag"), pgen = detail::findChunk(r, from, to, "pgen"),
               inst = detail::findChunk(r, from, to, "inst"), ibag = detail::findChunk(r, from, to, "ibag"), igen = detail::findChunk(r, from, to, "igen"),
               shdr = detail::findChunk(r, from, to, "shdr");
    if (!phdr.found || !pbag.found || !pgen.found || !inst.found || !ibag.found || !igen.found || !shdr.found) return fail("missing preset tables");
    if (phdr.size % 38 || pbag.size % 4 || pgen.size % 4 || inst.size % 22 || ibag.size % 4 || igen.size % 4 || shdr.size % 46) return fail("a table has the wrong size");
    if (phdr.size < 2 * 38 || inst.size < 2 * 22 || shdr.size < 2 * 46) return fail("no presets, instruments or samples");

    File f;
    f.samples.resize(smpl.size / 2);
    for (std::size_t i = 0; i < f.samples.size(); ++i) f.samples[i] = static_cast<std::int16_t>(r.u16(smpl.at + i * 2));

    const auto sampleCount = shdr.size / 46 - 1;   // the last header is the terminator
    for (std::size_t i = 0; i < sampleCount; ++i) {
        const auto at = shdr.at + i * 46;
        SampleHeader h;
        h.name = r.name(at);
        h.start = r.u32(at + 20); h.end = r.u32(at + 24); h.startLoop = r.u32(at + 28); h.endLoop = r.u32(at + 32); h.rate = r.u32(at + 36);
        h.originalPitch = r.u8(at + 40); h.correction = static_cast<std::int8_t>(r.u8(at + 41)); h.type = r.u16(at + 44);
        if (h.originalPitch > 127) h.originalPitch = 60;
        if (h.end < h.start || h.end > f.samples.size() || h.rate == 0) { h.end = h.start; }   // unusable sample: plays nothing
        f.headers.push_back(std::move(h));
    }
    const auto instCount = inst.size / 22 - 1;
    for (std::size_t i = 0; i < instCount; ++i) {
        Instrument in;
        in.name = r.name(inst.at + i * 22);
        const auto b0 = r.u16(inst.at + i * 22 + 20), b1 = r.u16(inst.at + (i + 1) * 22 + 20);
        if (!detail::readZones(r, ibag, igen, b0, b1, in.zones)) return fail("instrument zones out of range");
        f.instruments.push_back(std::move(in));
    }
    const auto presetCount = phdr.size / 38 - 1;
    for (std::size_t i = 0; i < presetCount; ++i) {
        Preset pr;
        const auto at = phdr.at + i * 38;
        pr.name = r.name(at); pr.program = r.u16(at + 20); pr.bank = r.u16(at + 22);
        const auto b0 = r.u16(at + 24), b1 = r.u16(at + 38 + 24);
        if (!detail::readZones(r, pbag, pgen, b0, b1, pr.zones)) return fail("preset zones out of range");
        f.presets.push_back(std::move(pr));
    }
    if (!r.ok) return fail("the file is truncated");
    return f;
}
inline std::optional<File> parse(const std::vector<std::uint8_t>& bytes, std::string* error = nullptr) { return parse(bytes.data(), bytes.size(), error); }

namespace detail {
inline bool inRange(int packed, int value) noexcept { return value >= (packed & 0xff) && value <= ((packed >> 8) & 0xff); }
// The generators a preset zone may add to the instrument's; the rest are instrument-only.
inline bool presetAddable(int op) noexcept {
    return !(op == gen::startAddrsOffset || op == gen::endAddrsOffset || op == gen::startloopAddrsOffset || op == gen::endloopAddrsOffset
             || op == gen::startAddrsCoarse || op == gen::endAddrsCoarse || op == gen::startloopCoarse || op == gen::endloopCoarse
             || op == gen::keyRange || op == gen::velRange || op == gen::sampleID || op == gen::instrument || op == gen::sampleModes
             || op == gen::overridingRootKey || op == 46 || op == 47 || op == 57);
}
inline void apply(std::array<int, gen::count>& g, const Zone& z, bool additive) {
    for (const auto& gn : z.gens) {
        if (gn.op >= gen::count || gn.op == gen::sampleID || gn.op == gen::instrument) continue;
        if (gn.op == gen::keyRange || gn.op == gen::velRange) g[gn.op] = gn.lo | gn.hi << 8;
        else if (additive) { if (presetAddable(gn.op)) g[gn.op] += gn.amount; }
        else g[gn.op] = gn.amount;
    }
}
inline bool hasGen(const Zone& z, int op) noexcept { for (const auto& g : z.gens) if (g.op == op) return true; return false; }
inline int genValue(const Zone& z, int op) noexcept { for (const auto& g : z.gens) if (g.op == op) return g.amount; return -1; }
}  // namespace detail

// Calls `visit(const Resolved&)` for every zone of `preset` that sounds for `key` at `velocity`. No allocation.
template <class Visit>
inline void forEachZone(const File& f, int preset, int key, int velocity, Visit&& visit) {
    if (preset < 0 || static_cast<std::size_t>(preset) >= f.presets.size()) return;
    const auto& pr = f.presets[static_cast<std::size_t>(preset)];
    const Zone* presetGlobal = (!pr.zones.empty() && !detail::hasGen(pr.zones[0], gen::instrument)) ? &pr.zones[0] : nullptr;
    for (const auto& pz : pr.zones) {
        if (!detail::hasGen(pz, gen::instrument)) continue;
        auto pg = defaultGenerators();
        for (auto& v : pg) v = 0;
        pg[gen::keyRange] = pg[gen::velRange] = 127 << 8;
        if (presetGlobal) detail::apply(pg, *presetGlobal, false);
        detail::apply(pg, pz, false);
        if (!detail::inRange(pg[gen::keyRange], key) || !detail::inRange(pg[gen::velRange], velocity)) continue;
        const auto ii = detail::genValue(pz, gen::instrument);
        if (ii < 0 || static_cast<std::size_t>(ii) >= f.instruments.size()) continue;
        const auto& in = f.instruments[static_cast<std::size_t>(ii)];
        const Zone* instGlobal = (!in.zones.empty() && !detail::hasGen(in.zones[0], gen::sampleID)) ? &in.zones[0] : nullptr;
        for (const auto& iz : in.zones) {
            if (!detail::hasGen(iz, gen::sampleID)) continue;
            Resolved out;
            out.g = defaultGenerators();
            if (instGlobal) detail::apply(out.g, *instGlobal, false);
            detail::apply(out.g, iz, false);
            if (!detail::inRange(out.g[gen::keyRange], key) || !detail::inRange(out.g[gen::velRange], velocity)) continue;
            const auto si = detail::genValue(iz, gen::sampleID);
            if (si < 0 || static_cast<std::size_t>(si) >= f.headers.size()) continue;
            // The preset's generators add to the instrument's (never the ranges, offsets or sample choice).
            for (int op = 0; op < gen::count; ++op) if (detail::presetAddable(op)) out.g[static_cast<std::size_t>(op)] += pg[static_cast<std::size_t>(op)];
            out.sample = si;
            visit(out);
        }
    }
}

// A polyphonic player over one parsed File, with room for `Voices` sounding zones. render() allocates nothing;
// noteOn/noteOff may be called between blocks. `Player` is the 64-voice one; `Note` holds one note's zones (the rack
// keeps one per voice and reads it a sample at a time with renderOne).
template <int Voices>
class BasicPlayer {
public:
    BasicPlayer() = default;
    BasicPlayer(std::shared_ptr<const File> file, double sampleRate) { reset(std::move(file), sampleRate); }
    void reset(std::shared_ptr<const File> file, double sampleRate) noexcept {
        file_ = std::move(file); rate_ = sampleRate > 0.0 ? sampleRate : 44100.0;
        for (auto& v : voices_) v.active = false;
    }

    // Starts the zones of `preset` that sound for `key` and `velocity` (1..127); returns how many voices started.
    // `scaleByVelocity` false leaves the level to the caller (the rack applies velocity in its own gains) and uses
    // the velocity only to choose zones.
    int noteOn(int preset, int key, int velocity, bool scaleByVelocity = true) noexcept {
        if (!file_ || key < 0 || key > 127 || velocity < 1 || velocity > 127) return 0;
        int started = 0;
        forEachZone(*file_, preset, key, velocity, [&](const Resolved& z) { if (start(z, key, scaleByVelocity ? velocity : 127)) ++started; });
        return started;
    }
    // Releases every voice playing `key`.
    void noteOff(int key) noexcept { for (auto& v : voices_) if (v.active && !v.released && v.key == key) release(v); }
    void allNotesOff() noexcept { for (auto& v : voices_) if (v.active && !v.released) release(v); }
    void stopAll() noexcept { for (auto& v : voices_) v.active = false; }
    int activeVoices() const noexcept { int n = 0; for (const auto& v : voices_) n += v.active; return n; }

    // Adds `frames` frames of the sounding voices to left and right.
    void render(float* left, float* right, int frames) noexcept {
        for (auto& v : voices_) if (v.active) renderVoice(v, left, right, frames);
    }
    // Adds one frame of every sounding voice to `l` and `r`.
    void renderOne(float& l, float& r) noexcept {
        for (auto& v : voices_) if (v.active) renderVoice(v, &l, &r, 1);
    }

private:
    struct Voice {
        bool active{}, released{}, loops{}, loopsUntilRelease{};
        int key{};
        std::uint64_t age{};
        const std::int16_t* data{};
        double pos{}, step{};
        double end{}, loopStart{}, loopEnd{};
        double gain{}, panL{}, panR{};
        // Volume envelope: 0 attack, 1 hold, 2 decay, 3 sustain, 4 release.
        int stage{}; double level{}, attackStep{}, holdLeft{}, decayMul{}, sustain{}, releaseMul{};
    };
    static double seconds(int timecents) noexcept { return std::exp2(static_cast<double>(timecents) / 1200.0); }

    bool start(const Resolved& z, int key, int velocity) noexcept {
        const auto& h = file_->headers[static_cast<std::size_t>(z.sample)];
        const auto base = static_cast<std::int64_t>(h.start);
        const auto sAdj = static_cast<std::int64_t>(z.g[gen::startAddrsOffset]) + 32768ll * z.g[gen::startAddrsCoarse];
        const auto eAdj = static_cast<std::int64_t>(z.g[gen::endAddrsOffset]) + 32768ll * z.g[gen::endAddrsCoarse];
        const auto first = base + sAdj, last = static_cast<std::int64_t>(h.end) + eAdj;   // end exclusive
        if (h.end <= h.start || first < 0 || last > static_cast<std::int64_t>(file_->samples.size()) || last - first < 2) return false;
        const auto loopA = static_cast<std::int64_t>(h.startLoop) + z.g[gen::startloopAddrsOffset] + 32768ll * z.g[gen::startloopCoarse];
        const auto loopB = static_cast<std::int64_t>(h.endLoop) + z.g[gen::endloopAddrsOffset] + 32768ll * z.g[gen::endloopCoarse];

        Voice* v = nullptr;
        for (auto& c : voices_) if (!c.active) { v = &c; break; }
        if (!v) {   // steal the oldest
            v = &voices_[0];
            for (auto& c : voices_) if (c.age < v->age) v = &c;
        }
        *v = Voice{};
        v->active = true; v->key = key; v->age = ++clock_;
        v->data = file_->samples.data();
        v->pos = static_cast<double>(first); v->end = static_cast<double>(last);
        const auto mode = z.g[gen::sampleModes] & 3;
        v->loops = mode == 1 || mode == 3; v->loopsUntilRelease = mode == 3;
        v->loopStart = static_cast<double>(loopA); v->loopEnd = static_cast<double>(loopB);
        if (v->loops && (loopA < first || loopB > last || loopB - loopA < 2)) v->loops = false;

        const int root = z.g[gen::overridingRootKey] >= 0 ? z.g[gen::overridingRootKey] : h.originalPitch;
        const double cents = (key - root) * (static_cast<double>(z.g[gen::scaleTuning]) / 100.0) * 100.0
                           + z.g[gen::coarseTune] * 100.0 + z.g[gen::fineTune] + h.correction;
        v->step = std::exp2(cents / 1200.0) * (static_cast<double>(h.rate) / rate_);
        const double vel = static_cast<double>(velocity) / 127.0;
        v->gain = vel * vel * std::pow(10.0, -std::max(0, z.g[gen::initialAttenuation]) / 200.0);
        const double p = std::clamp(static_cast<double>(z.g[gen::pan]) / 500.0, -1.0, 1.0);
        const double angle = (p + 1.0) * 0.25 * 3.14159265358979323846;
        v->panL = std::cos(angle); v->panR = std::sin(angle);

        v->attackStep = 1.0 / std::max(1.0, seconds(z.g[gen::attackVolEnv]) * rate_);
        v->holdLeft = seconds(z.g[gen::holdVolEnv]) * rate_;
        v->sustain = std::pow(10.0, -std::clamp(z.g[gen::sustainVolEnv], 0, 1440) / 200.0);
        v->decayMul = std::pow(10.0, -3.0 / std::max(1.0, seconds(z.g[gen::decayVolEnv]) * rate_));   // 60 dB in the decay time
        v->releaseMul = std::pow(10.0, -3.0 / std::max(1.0, seconds(z.g[gen::releaseVolEnv]) * rate_));
        return true;
    }
    static void release(Voice& v) noexcept { v.released = true; v.stage = 4; if (v.loopsUntilRelease) v.loops = false; }

    void renderVoice(Voice& v, float* left, float* right, int frames) noexcept {
        for (int i = 0; i < frames; ++i) {
            switch (v.stage) {
            case 0: v.level += v.attackStep; if (v.level >= 1.0) { v.level = 1.0; v.stage = 1; } break;
            case 1: if (--v.holdLeft <= 0.0) v.stage = 2; break;
            case 2: v.level *= v.decayMul; if (v.level <= v.sustain) { v.level = v.sustain; v.stage = 3; } break;
            case 3: break;
            default: v.level *= v.releaseMul; break;
            }
            if (v.stage == 4 && v.level < 1.0e-5) { v.active = false; return; }
            if (v.pos >= v.end) { v.active = false; return; }
            const auto idx = static_cast<std::int64_t>(v.pos);
            const double frac = v.pos - static_cast<double>(idx);
            const double a = v.data[idx], b = idx + 1 < static_cast<std::int64_t>(v.end) ? v.data[idx + 1] : a;
            const double s = (a + (b - a) * frac) * (1.0 / 32768.0) * v.gain * v.level;
            left[i] += static_cast<float>(s * v.panL); right[i] += static_cast<float>(s * v.panR);
            v.pos += v.step;
            if (v.loops && v.pos >= v.loopEnd) v.pos -= v.loopEnd - v.loopStart;
        }
    }

    std::shared_ptr<const File> file_;
    double rate_{44100.0};
    std::array<Voice, static_cast<std::size_t>(Voices)> voices_{};
    std::uint64_t clock_{};
};

using Player = BasicPlayer<maxVoices>;
using Note = BasicPlayer<8>;

}  // namespace alien::sf2
