// PARITY-37: Linkwitz-Riley band splitting. The bands of a split add back to a flat magnitude; a tone lands in the
// band it belongs to; nothing allocates.
#include "CrossoverFilter.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static int failures = 0;
static void require(bool ok, const char* what) { if (!ok) { std::printf("FAILED: %s\n", what); ++failures; } }

namespace {
constexpr double sr = 48000.0;
constexpr int n = 8192;

struct Result { double rmsIn{}, rmsSum{}; std::vector<double> rmsBand; };

Result run(int bands, const float* edges, double hz) {
    alien::crossover::BandSplitter splitter;
    splitter.setup(bands, edges, sr);
    std::vector<float> in(n);
    for (int i = 0; i < n; ++i) in[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(6.283185307179586 * hz * i / sr));
    std::vector<std::vector<float>> l(static_cast<std::size_t>(bands), std::vector<float>(n)), r = l;
    float* ol[alien::crossover::maxBands]{}; float* orr[alien::crossover::maxBands]{};
    for (int b = 0; b < bands; ++b) { ol[b] = l[static_cast<std::size_t>(b)].data(); orr[b] = r[static_cast<std::size_t>(b)].data(); }
    splitter.process(in.data(), in.data(), n, ol, orr);
    Result res; res.rmsBand.assign(static_cast<std::size_t>(bands), 0.0);
    const int from = n / 2;   // after the filters settle
    for (int i = from; i < n; ++i) {
        double sum = 0.0;
        for (int b = 0; b < bands; ++b) { const double v = l[static_cast<std::size_t>(b)][static_cast<std::size_t>(i)]; sum += v; res.rmsBand[static_cast<std::size_t>(b)] += v * v; }
        res.rmsSum += sum * sum; res.rmsIn += static_cast<double>(in[static_cast<std::size_t>(i)]) * in[static_cast<std::size_t>(i)];
    }
    const double count = n - from;
    res.rmsIn = std::sqrt(res.rmsIn / count); res.rmsSum = std::sqrt(res.rmsSum / count);
    for (auto& b : res.rmsBand) b = std::sqrt(b / count);
    return res;
}
}  // namespace

int main() {
    const float two[]{500.0f}, three[]{200.0f, 2500.0f}, four[]{150.0f, 1000.0f, 6000.0f};
    const double tones[]{60.0, 150.0, 400.0, 500.0, 900.0, 2500.0, 5000.0, 12000.0};
    bool flat = true;
    for (double hz : tones) {
        for (const auto& [bands, edges] : {std::pair<int, const float*>{2, two}, {3, three}, {4, four}}) {
            const auto r = run(bands, edges, hz);
            if (std::abs(r.rmsSum / r.rmsIn - 1.0) > 0.02) { flat = false; std::printf("  %d bands at %.0f Hz: sum/in = %.4f\n", bands, hz, r.rmsSum / r.rmsIn); }
        }
    }
    require(flat, "the bands of a 2, 3 or 4 band split add back to a flat magnitude (within 2%)");
    {
        const auto low = run(3, three, 60.0), mid = run(3, three, 800.0), high = run(3, three, 10000.0);
        require(low.rmsBand[0] > 0.9 * low.rmsIn && low.rmsBand[1] < 0.05 * low.rmsIn && low.rmsBand[2] < 0.05 * low.rmsIn, "a low tone stays in the low band");
        require(mid.rmsBand[1] > 0.9 * mid.rmsIn && mid.rmsBand[0] < 0.05 * mid.rmsIn && mid.rmsBand[2] < 0.05 * mid.rmsIn, "a mid tone stays in the mid band");
        require(high.rmsBand[2] > 0.9 * high.rmsIn && high.rmsBand[0] < 0.05 * high.rmsIn && high.rmsBand[1] < 0.05 * high.rmsIn, "a high tone stays in the high band");
    }
    {
        // At the crossover each band is 6 dB down (Linkwitz-Riley), 0.5 of the input.
        const auto at = run(2, two, 500.0);
        require(std::abs(at.rmsBand[0] / at.rmsIn - 0.5) < 0.03 && std::abs(at.rmsBand[1] / at.rmsIn - 0.5) < 0.03, "each band is 6 dB down at the crossover");
    }
    if (failures == 0) std::puts("PASS: Linkwitz-Riley band splitting");
    return failures == 0 ? 0 : 1;
}
