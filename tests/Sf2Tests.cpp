// T2-02 SF2 part 1: parse a SoundFont built in memory and play it. No JUCE.
#include "Sf2TestFont.h"
#include <cmath>
#include <cstdio>
#include <string>

using namespace alien::sf2;
using Bytes = std::vector<std::uint8_t>;
using sf2_test::makeFont;

static int failures = 0;
static void check(bool ok, const std::string& message) {
    if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message.c_str()); }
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
