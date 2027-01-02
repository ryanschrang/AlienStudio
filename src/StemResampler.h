#pragma once
// PARITY-35: the windowed-sinc resampler the stem model was built around (torchaudio's, with a Hann or Kaiser window),
// so the model hears what it was trained on. Output sample j is the input at time j * from / to; nothing is delayed.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <vector>

namespace alien::stem_separation {

class Resampler {
public:
    // `zeros` sinc zero crossings each side and a cutoff of `rolloff` times the lower Nyquist. A `beta` above 0 gives a
    // Kaiser window, 0 a Hann window.
    Resampler(long long from, long long to, int zeros, double rolloff, double beta = 0.0)
        : filterZeros(zeros), kaiserBeta(beta) {
        const auto divisor = std::gcd(from, to);
        in = from / divisor;
        out = to / divisor;
        cutoff = static_cast<double>(std::min(in, out)) * rolloff;
        width = static_cast<long long>(std::ceil(zeros * static_cast<double>(in) / cutoff));
        taps = 2 * width + in;
        // The weights repeat every `out` samples. Odd rates would need a huge table, so those are worked out as they go.
        if (out * taps <= 4'000'000) {
            table.resize(static_cast<std::size_t>(out * taps));
            for (long long phase = 0; phase < out; ++phase)
                for (long long tap = 0; tap < taps; ++tap)
                    table[static_cast<std::size_t>(phase * taps + tap)] = weight(phase, tap);
        }
    }

    std::size_t outputLength(std::size_t inputLength) const noexcept {
        return static_cast<std::size_t>((static_cast<long long>(inputLength) * out + in - 1) / in);
    }

    // Output samples [first, first + count). `sample(i)` gives input sample i, and is asked only for 0 <= i < length.
    template <typename Sample>
    void render(Sample&& sample, std::size_t length, std::size_t first, std::size_t count, float* output) const {
        for (std::size_t n = 0; n < count; ++n) {
            const auto j = static_cast<long long>(first + n);
            const long long phase = j % out, base = (j / out) * in - width;
            const long long begin = std::max<long long>(0, -base);
            const long long stop = std::min<long long>(taps, static_cast<long long>(length) - base);
            double sum = 0.0;
            for (long long tap = begin; tap < stop; ++tap) {
                const float w = table.empty() ? weight(phase, tap) : table[static_cast<std::size_t>(phase * taps + tap)];
                sum += static_cast<double>(w) * sample(static_cast<std::size_t>(base + tap));
            }
            output[n] = static_cast<float>(sum);
        }
    }

    void process(const std::vector<float>& input, std::vector<float>& output) const {
        output.resize(outputLength(input.size()));
        render([&](std::size_t i) { return input[i]; }, input.size(), 0, output.size(), output.data());
    }

private:
    static double bessel0(double x) {
        double term = 1.0, sum = 1.0;
        for (int k = 1; k < 64 && term > sum * 1.0e-15; ++k) {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    float weight(long long phase, long long tap) const {
        constexpr double pi = 3.14159265358979323846;
        double t = (static_cast<double>(tap - width) / static_cast<double>(in) - static_cast<double>(phase) / static_cast<double>(out)) * cutoff;
        const double zeros = filterZeros;
        t = std::clamp(t, -zeros, zeros);
        const double window = kaiserBeta > 0.0
            ? bessel0(kaiserBeta * std::sqrt(std::max(0.0, 1.0 - (t / zeros) * (t / zeros)))) / bessel0(kaiserBeta)
            : std::pow(std::cos(t * pi / zeros / 2.0), 2.0);
        const double angle = t * pi;
        const double sinc = angle == 0.0 ? 1.0 : std::sin(angle) / angle;
        return static_cast<float>(sinc * window * cutoff / static_cast<double>(in));
    }

    long long in{1}, out{1}, width{}, taps{};
    double cutoff{1.0};
    int filterZeros{6};
    double kaiserBeta{};
    std::vector<float> table;
};

} // namespace alien::stem_separation
