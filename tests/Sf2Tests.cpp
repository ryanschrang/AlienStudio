// T2-02 SF2 part 1: parse a SoundFont built in memory and play it. No JUCE.
#include "Sf2.h"
#include <cmath>
#include <cstdio>
#include <string>

using namespace alien::sf2;
using Bytes = std::vector<std::uint8_t>;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
}

static void put16(Bytes& b, unsigned v) { b.push_back(v & 0xff); b.push_back((v >> 8) & 0xff); }
static void put32(Bytes& b, std::uint32_t v) { put16(b, v & 0xffff); put16(b, v >> 16); }
static void putName(Bytes& b, const std::string& s) { for (int i = 0; i < 20; ++i) b.push_back(i < static_cast<int>(s.size()) ? static_cast<std::uint8_t>(s[static_cast<std::size_t>(i)]) : 0); }
static Bytes chunk(const char* id, const Bytes& body) {
    Bytes b(id, id + 4); put32(b, static_cast<std::uint32_t>(body.size())); b.insert(b.end(), body.begin(), body.end());
    if (body.size() & 1) b.push_back(0);
    return b;
}
static Bytes list(const char* type, const Bytes& body) { Bytes inner(type, type + 4); inner.insert(inner.end(), body.begin(), body.end()); return chunk("LIST", inner); }
static void append(Bytes& a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); }

struct Gen { int op, lo, hi; };
static Gen range(int op, int lo, int hi) { return {op, lo, hi}; }
static Gen value(int op, int v) { return {op, v & 0xff, (v >> 8) & 0xff}; }

// Two sine samples at 44100 Hz: A has a 100-frame period (441 Hz), B a 25-frame period. Both loop over their whole length.
// Instrument 0: zone A on keys 0-80 (root 69, loops, release 0.5 s); zone B on keys 81-127 at velocity 64-127 (root 81).
// Preset 0 (bank 0 program 0) plays instrument 0.
static Bytes makeFont(bool withGlobalZone = false, int presetCoarse = 0) {
    Bytes smpl;
    const int framesA = 2000, framesB = 500, pad = 46;
    for (int i = 0; i < framesA; ++i) put16(smpl, static_cast<unsigned>(static_cast<std::int16_t>(16000 * std::sin(2 * 3.14159265358979 * i / 100.0))) & 0xffff);
    for (int i = 0; i < pad; ++i) put16(smpl, 0);
    for (int i = 0; i < framesB; ++i) put16(smpl, static_cast<unsigned>(static_cast<std::int16_t>(16000 * std::sin(2 * 3.14159265358979 * i / 25.0))) & 0xffff);
    for (int i = 0; i < pad; ++i) put16(smpl, 0);
    const int startB = framesA + pad;

    Bytes shdr;
    const auto header = [&](const char* name, int start, int end, int rate, int pitch) {
        putName(shdr, name); put32(shdr, static_cast<std::uint32_t>(start)); put32(shdr, static_cast<std::uint32_t>(end));
        put32(shdr, static_cast<std::uint32_t>(start)); put32(shdr, static_cast<std::uint32_t>(end)); put32(shdr, static_cast<std::uint32_t>(rate));
        shdr.push_back(static_cast<std::uint8_t>(pitch)); shdr.push_back(0); put16(shdr, 0); put16(shdr, 1);
    };
    header("sineA", 0, framesA, 44100, 69);
    header("sineB", startB, startB + framesB, 44100, 81);
    header("EOS", 0, 0, 0, 0);

    Bytes igen, ibag;
    int genCount = 0;
    const auto zone = [&](const std::vector<Gen>& gens) {
        put16(ibag, static_cast<unsigned>(genCount)); put16(ibag, 0);
        for (const auto& g : gens) { put16(igen, static_cast<unsigned>(g.op)); igen.push_back(static_cast<std::uint8_t>(g.lo)); igen.push_back(static_cast<std::uint8_t>(g.hi)); ++genCount; }
    };
    int zones = 0;
    if (withGlobalZone) { zone({value(gen::releaseVolEnv, -1200)}); ++zones; }
    zone({range(gen::keyRange, 0, 80), value(gen::sampleModes, 1), value(withGlobalZone ? gen::attackVolEnv : gen::releaseVolEnv, withGlobalZone ? -12000 : -1200), value(gen::sampleID, 0)}); ++zones;
    zone({range(gen::keyRange, 81, 127), range(gen::velRange, 64, 127), value(gen::sampleModes, 1), value(gen::sampleID, 1)}); ++zones;
    put16(ibag, static_cast<unsigned>(genCount)); put16(ibag, 0);          // terminal bag
    put16(igen, 0); put16(igen, 0);                                          // terminal generator
    Bytes inst; putName(inst, "sines"); put16(inst, 0);
    putName(inst, "EOI"); put16(inst, static_cast<unsigned>(zones));

    Bytes pgen, pbag;
    put16(pbag, 0); put16(pbag, 0);
    if (presetCoarse) { put16(pgen, gen::coarseTune); put16(pgen, static_cast<unsigned>(presetCoarse) & 0xffff); }
    put16(pgen, gen::instrument); put16(pgen, 0);
    put16(pbag, static_cast<unsigned>(presetCoarse ? 2 : 1)); put16(pbag, 0);
    put16(pgen, 0); put16(pgen, 0);
    Bytes phdr; putName(phdr, "Sines"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 0); put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);
    putName(phdr, "EOP"); put16(phdr, 0); put16(phdr, 0); put16(phdr, 1); put32(phdr, 0); put32(phdr, 0); put32(phdr, 0);

    Bytes pdta;
    append(pdta, chunk("phdr", phdr)); append(pdta, chunk("pbag", pbag)); append(pdta, chunk("pmod", Bytes(10, 0))); append(pdta, chunk("pgen", pgen));
    append(pdta, chunk("inst", inst)); append(pdta, chunk("ibag", ibag)); append(pdta, chunk("imod", Bytes(10, 0))); append(pdta, chunk("igen", igen));
    append(pdta, chunk("shdr", shdr));
    Bytes info; { Bytes v; put16(v, 2); put16(v, 1); append(info, chunk("ifil", v)); }
    Bytes body = Bytes{'s', 'f', 'b', 'k'};
    append(body, list("INFO", info)); append(body, list("sdta", chunk("smpl", smpl))); append(body, list("pdta", pdta));
    Bytes out = Bytes{'R', 'I', 'F', 'F'}; put32(out, static_cast<std::uint32_t>(body.size())); append(out, body);
    return out;
}

// Renders `frames` frames of key and counts upward zero crossings of the left channel after a short start.
static int crossings(Player& p, int frames, std::vector<float>* keep = nullptr) {
    std::vector<float> l(static_cast<std::size_t>(frames)), r(static_cast<std::size_t>(frames));
    p.render(l.data(), r.data(), frames);
    int n = 0;
    for (int i = 1000; i + 1 < frames; ++i) if (l[static_cast<std::size_t>(i)] <= 0.0f && l[static_cast<std::size_t>(i) + 1] > 0.0f) ++n;
    if (keep) *keep = l;
    return n;
}

int main() {
    std::string why;
    const auto font = parse(makeFont(), &why);
    check(font.has_value(), "the test font parses: " + why);
    if (!font) return 1;
    check(font->presets.size() == 1 && font->presets[0].name == "Sines", "one preset named Sines");
    check(font->instruments.size() == 1 && font->instruments[0].zones.size() == 2, "one instrument of two zones");
    check(font->headers.size() == 2 && font->headers[1].originalPitch == 81, "two samples");
    check(font->findPreset(0, 0) == 0 && font->findPreset(0, 5) == -1, "preset lookup by bank and program");

    const auto shared = std::make_shared<const File>(*font);
    // Zone choice by key and velocity.
    {
        int count = 0, sample = -1;
        forEachZone(*font, 0, 69, 100, [&](const Resolved& z) { ++count; sample = z.sample; });
        check(count == 1 && sample == 0, "key 69 sounds sample A");
        count = 0; forEachZone(*font, 0, 90, 100, [&](const Resolved& z) { ++count; sample = z.sample; });
        check(count == 1 && sample == 1, "key 90 at velocity 100 sounds sample B");
        count = 0; forEachZone(*font, 0, 90, 30, [&](const Resolved&) { ++count; });
        check(count == 0, "key 90 at velocity 30 is outside zone B's velocity range");
        count = 0; forEachZone(*font, 3, 69, 100, [&](const Resolved&) { ++count; });
        check(count == 0, "an unknown preset sounds nothing");
    }
    // Pitch: sample A has a 100-frame period, so key 69 gives 4000/100 = 40 cycles in 4000 frames after the start, key 81 twice that.
    {
        Player p(shared, 44100.0);
        check(p.noteOn(0, 69, 100) == 1, "note on starts one voice");
        const int n = crossings(p, 5000);
        check(n >= 38 && n <= 40, "key 69 plays at the sample's own pitch (" + std::to_string(n) + " cycles in 4000 frames)");
        p.stopAll();
        check(p.noteOn(0, 57, 100) == 1, "an octave and more below");
        const int low = crossings(p, 5000);
        check(low >= 19 && low <= 21, "key 57 is an octave down (" + std::to_string(low) + ")");
        p.stopAll();
        check(p.noteOn(0, 81, 100) == 1, "key 81 sounds zone B");
        const int b = crossings(p, 5000);
        check(b >= 158 && b <= 160, "zone B at its root plays its 25-frame period (" + std::to_string(b) + ")");
    }
    // Looping keeps a 2000-frame sample sounding far past its length; release ends the voice.
    {
        Player p(shared, 44100.0);
        p.noteOn(0, 69, 127);
        std::vector<float> l(44100), r(44100);
        p.render(l.data(), r.data(), 44100);
        float peak = 0; for (std::size_t i = 40000; i < 44100; ++i) peak = std::max(peak, std::fabs(l[i]));
        check(p.activeVoices() == 1 && peak > 0.05f, "a looped note is still sounding after a second");
        p.noteOff(69);
        std::vector<float> l2(44100, 0.0f), r2(44100, 0.0f);
        p.render(l2.data(), r2.data(), 44100);
        check(p.activeVoices() == 0, "the voice frees itself after its release");
        check(std::fabs(l2[44099]) < 1e-4f, "and is silent");
    }
    // Louder at higher velocity; hard-panned left channel only with pan.
    {
        Player soft(shared, 44100.0), loud(shared, 44100.0);
        soft.noteOn(0, 69, 40); loud.noteOn(0, 69, 120);
        std::vector<float> a(3000, 0.0f), b(3000, 0.0f), d(3000, 0.0f);
        soft.render(a.data(), d.data(), 3000); loud.render(b.data(), d.data(), 3000);
        float pa = 0, pb = 0; for (int i = 1000; i < 3000; ++i) { pa = std::max(pa, std::fabs(a[static_cast<std::size_t>(i)])); pb = std::max(pb, std::fabs(b[static_cast<std::size_t>(i)])); }
        check(pb > 3.0f * pa, "velocity 120 is much louder than 40");
    }
    // More notes than voices steal the oldest and never overrun.
    {
        Player p(shared, 44100.0);
        for (int i = 0; i < 200; ++i) p.noteOn(0, i % 80, 100);
        check(p.activeVoices() == maxVoices, "voices cap at maxVoices");
        std::vector<float> l(256), r(256);
        p.render(l.data(), r.data(), 256);
        p.allNotesOff(); p.stopAll();
        check(p.activeVoices() == 0, "stopAll silences everything");
    }
    // A global instrument zone supplies generators every zone inherits (release -1200 here), and a preset's coarse tune adds.
    {
        const auto g = parse(makeFont(true), &why);
        check(g.has_value() && g->instruments[0].zones.size() == 3, "global zone is kept as the first zone: " + why);
        if (g) {
            int count = 0; int release = 0;
            forEachZone(*g, 0, 69, 100, [&](const Resolved& z) { ++count; release = z.g[gen::releaseVolEnv]; });
            check(count == 1 && release == -1200, "the global zone's release reaches the sounding zone");
        }
        const auto t = parse(makeFont(false, 12), &why);
        check(t.has_value(), "preset with coarse tune parses: " + why);
        if (t) {
            auto tf = std::make_shared<const File>(*t);
            Player p(tf, 44100.0);
            p.noteOn(0, 69, 100);
            const int n = crossings(p, 5000);
            check(n >= 78 && n <= 80, "a preset coarse tune of +12 raises it an octave (" + std::to_string(n) + ")");
        }
    }
    // Bad input is refused, never crashes.
    {
        auto bytes = makeFont();
        check(!parse(nullptr, 0).has_value(), "null refused");
        check(!parse(Bytes{'R', 'I', 'F', 'F'}).has_value(), "too short refused");
        auto wrong = bytes; wrong[8] = 'W'; check(!parse(wrong, &why).has_value(), "wrong form type refused");
        for (std::size_t cut : {bytes.size() - 1, bytes.size() / 2, std::size_t{100}, std::size_t{20}}) {
            Bytes part(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(cut));
            check(!parse(part, &why).has_value(), "truncated at " + std::to_string(cut) + " refused");
        }
        for (std::size_t i = 12; i < bytes.size(); i += 7) {   // flipped bytes never crash the parser or the player
            auto damaged = bytes; damaged[i] ^= 0xff;
            if (const auto f = parse(damaged)) {
                Player p(std::make_shared<const File>(*f), 44100.0);
                for (int k = 0; k < 128; k += 9) p.noteOn(0, k, 100);
                std::vector<float> l(512), r(512);
                p.render(l.data(), r.data(), 512);
            }
        }
        auto sf3 = bytes; // ifil major version 3
        for (std::size_t i = 0; i + 4 < sf3.size(); ++i) if (sf3[i] == 'i' && sf3[i + 1] == 'f' && sf3[i + 2] == 'i' && sf3[i + 3] == 'l') { sf3[i + 8] = 3; break; }
        check(!parse(sf3, &why).has_value() && why.find("SF3") != std::string::npos, "SF3 refused with a reason");
    }

    if (failures) { std::fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    std::puts("SF2 passed");
    return 0;
}
