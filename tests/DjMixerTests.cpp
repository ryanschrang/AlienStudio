// DJ-04: the channel strip (3-band EQ with kill, and the filter) measured with sine waves.
#include "dj/DjMixer.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <vector>

using namespace alien::dj;

static thread_local std::size_t allocations{};
static thread_local bool counting{};
void* operator new(std::size_t n) { if (counting) ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int failures = 0;
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }
constexpr double rate = 48000.0;

// Gain in dB of a sine through the strip, measured over the last second after a settling second.
template <class Setup>
static double gainDb(double hz, Setup&& setup) {
    ChannelStrip strip; strip.prepare(rate); setup(strip);
    const int total = static_cast<int>(rate) * 2, block = 256;
    std::vector<float> l(block), r(block);
    double in = 0.0, out = 0.0;
    for (int done = 0; done < total; done += block) {
        for (int i = 0; i < block; ++i) l[static_cast<std::size_t>(i)] = r[static_cast<std::size_t>(i)] = 0.5f * static_cast<float>(std::sin(2 * 3.14159265358979 * hz * (done + i) / rate));
        const auto copy = l;
        strip.process(l.data(), r.data(), block);
        if (done >= total / 2) for (int i = 0; i < block; ++i) { in += copy[static_cast<std::size_t>(i)] * copy[static_cast<std::size_t>(i)]; out += l[static_cast<std::size_t>(i)] * l[static_cast<std::size_t>(i)]; }
    }
    return 10.0 * std::log10(out / in + 1e-30);
}
static bool within(double a, double b, double tol) { return std::abs(a - b) <= tol; }

int main() {
    const auto none = [](ChannelStrip&) {};
    {   // Off is bit for bit.
        ChannelStrip strip; strip.prepare(rate);
        std::vector<float> l(512), r(512);
        for (std::size_t i = 0; i < l.size(); ++i) l[i] = r[i] = static_cast<float>(std::sin(i * 0.1) * 0.7);
        const auto copy = l;
        for (int k = 0; k < 4; ++k) strip.process(l.data(), r.data(), 512);
        bool same = true; for (std::size_t i = 0; i < l.size(); ++i) same = same && l[i] == copy[i] && r[i] == copy[i];
        check(same, "flat strip leaves audio untouched");
    }
    // With a hair of gain the processing path runs; the bands must add back to the input.
    for (const double hz : {60.0, 150.0, 400.0, 1000.0, 3000.0, 10000.0})
        check(within(gainDb(hz, [](ChannelStrip& s) { s.setBandDb(0, 0.0001); }), 0.0, 0.15), "bands add back to a flat response");
    // Band cuts and boosts.
    check(within(gainDb(60.0, [](ChannelStrip& s) { s.setBandDb(0, -26.0); }), -26.0, 1.5), "low cut -26 dB at 60 Hz");
    check(within(gainDb(1000.0, [](ChannelStrip& s) { s.setBandDb(0, -26.0); }), 0.0, 0.5), "low cut leaves 1 kHz");
    check(within(gainDb(1000.0, [](ChannelStrip& s) { s.setBandDb(1, -12.0); }), -12.0, 1.5), "mid cut -12 dB at 1 kHz");
    check(within(gainDb(10000.0, [](ChannelStrip& s) { s.setBandDb(2, 6.0); }), 6.0, 0.8), "high boost +6 dB at 10 kHz");
    check(within(gainDb(10000.0, [](ChannelStrip& s) { s.setBandDb(2, 40.0); }), 6.0, 0.8), "boost is limited to +6 dB");
    check(within(gainDb(10000.0, [](ChannelStrip& s) { s.setBandDb(2, -90.0); }), -26.0, 1.0), "cut is limited to -26 dB");
    // Kills.
    check(gainDb(60.0, [](ChannelStrip& s) { s.setKill(0, true); }) < -35.0, "kill low removes 60 Hz");
    check(within(gainDb(3000.0, [](ChannelStrip& s) { s.setKill(0, true); }), 0.0, 0.5), "kill low leaves 3 kHz");
    check(gainDb(1000.0, [](ChannelStrip& s) { s.setKill(1, true); }) < -35.0, "kill mid removes 1 kHz");
    check(within(gainDb(60.0, [](ChannelStrip& s) { s.setKill(1, true); }), 0.0, 1.0) && within(gainDb(10000.0, [](ChannelStrip& s) { s.setKill(1, true); }), 0.0, 1.0), "kill mid leaves lows and highs");
    check(gainDb(10000.0, [](ChannelStrip& s) { s.setKill(2, true); }) < -40.0, "kill high removes 10 kHz");
    // Filter.
    check(within(gainDb(500.0, [](ChannelStrip& s) { s.setFilter(0.01); }), 0.0, 1e-9), "filter dead zone is off");
    check(gainDb(10000.0, [](ChannelStrip& s) { s.setFilter(-0.8); }) < -20.0 && within(gainDb(100.0, [](ChannelStrip& s) { s.setFilter(-0.8); }), 0.0, 1.5), "low-pass filter");
    check(gainDb(100.0, [](ChannelStrip& s) { s.setFilter(0.8); }) < -20.0 && within(gainDb(10000.0, [](ChannelStrip& s) { s.setFilter(0.8); }), 0.0, 1.5), "high-pass filter");
    check(gainDb(1000.0, [](ChannelStrip& s) { s.setFilter(-1.0); }) < -30.0, "low-pass at the end of its range is nearly closed");
    (void) none;
    {   // Changes ramp instead of stepping, and the filter turned off lets audio through again.
        ChannelStrip strip; strip.prepare(rate);
        std::vector<float> l(256, 0.5f), r(256, 0.5f);
        for (int i = 0; i < 8; ++i) strip.process(l.data(), r.data(), 256);   // let the splitters settle on DC
        std::fill(l.begin(), l.end(), 0.5f); std::fill(r.begin(), r.end(), 0.5f);
        strip.setKill(0, true);
        strip.process(l.data(), r.data(), 256);
        check(l[0] > 0.45f && l[255] < 0.1f, "a kill ramps over the block");
    }
    {   // No allocation.
        ChannelStrip strip; strip.prepare(rate);
        std::vector<float> l(256, 0.1f), r(256, 0.1f);
        allocations = 0; counting = true;
        for (int i = 0; i < 100; ++i) {
            strip.setBandDb(i % 3, (i % 7) - 3.0); strip.setKill((i + 1) % 3, i % 5 == 0); strip.setFilter(((i % 9) - 4) / 4.0);
            strip.process(l.data(), r.data(), 256);
        }
        counting = false;
        check(allocations == 0, "process allocates nothing");
    }
    if (failures) { std::cerr << failures << " check(s) failed\n"; return 1; }
    std::cout << "DjMixerTests passed\n";
    return 0;
}
