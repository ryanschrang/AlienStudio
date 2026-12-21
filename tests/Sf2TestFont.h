#pragma once
// A SoundFont built in memory for tests (T2-02): two looping sines, key and velocity zones, a global-zone option.
#include "Sf2.h"
#include <cmath>
#include <string>
#include <vector>

namespace sf2_test {
using namespace alien::sf2;
using Bytes = std::vector<std::uint8_t>;

inline void put16(Bytes& b, unsigned v) { b.push_back(v & 0xff); b.push_back((v >> 8) & 0xff); }
inline void put32(Bytes& b, std::uint32_t v) { put16(b, v & 0xffff); put16(b, v >> 16); }
inline void putName(Bytes& b, const std::string& s) { for (int i = 0; i < 20; ++i) b.push_back(i < static_cast<int>(s.size()) ? static_cast<std::uint8_t>(s[static_cast<std::size_t>(i)]) : 0); }
inline Bytes chunk(const char* id, const Bytes& body) {
    Bytes b(id, id + 4); put32(b, static_cast<std::uint32_t>(body.size())); b.insert(b.end(), body.begin(), body.end());
    if (body.size() & 1) b.push_back(0);
    return b;
}
inline Bytes list(const char* type, const Bytes& body) { Bytes inner(type, type + 4); inner.insert(inner.end(), body.begin(), body.end()); return chunk("LIST", inner); }
inline void append(Bytes& a, const Bytes& b) { a.insert(a.end(), b.begin(), b.end()); }

struct Gen { int op, lo, hi; };
inline Gen range(int op, int lo, int hi) { return {op, lo, hi}; }
inline Gen value(int op, int v) { return {op, v & 0xff, (v >> 8) & 0xff}; }

// Two sine samples at 44100 Hz: A has a 100-frame period (441 Hz), B a 25-frame period. Both loop over their whole length.
// Instrument 0: zone A on keys 0-80 (root 69, loops, release 0.5 s); zone B on keys 81-127 at velocity 64-127 (root 81).
// Preset 0 (bank 0 program 0) plays instrument 0.
inline Bytes makeFont(bool withGlobalZone = false, int presetCoarse = 0) {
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


}  // namespace sf2_test
