#include "SpectralEdit.h"
#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace alien;

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

static constexpr double rate = 16000.0, pi = 3.14159265358979323846;

// One second of a 500 Hz and a 3000 Hz tone, each at 0.25.
static std::vector<float> tones() {
    std::vector<float> x(16000);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(0.25 * std::sin(2.0 * pi * 500.0 * static_cast<double>(i) / rate)
                                + 0.25 * std::sin(2.0 * pi * 3000.0 * static_cast<double>(i) / rate));
    return x;
}

// The amplitude of one frequency over [from, to).
static double level(const std::vector<float>& x, double hz, std::size_t from, std::size_t to) {
    double re = 0.0, im = 0.0;
    for (auto i = from; i < to; ++i) {
        const double phase = 2.0 * pi * hz * static_cast<double>(i) / rate;
        re += x[i] * std::cos(phase); im += x[i] * std::sin(phase);
    }
    return 2.0 * std::sqrt(re * re + im * im) / static_cast<double>(to - from);
}

static void removeBand() {
    const auto in = tones();
    auto out = in;
    require(spectral::apply(out, rate, 0, out.size(), 2500.0, 3500.0, 0.0), "a box renders");
    require(out.size() == in.size(), "the length stays");
    require(level(out, 3000.0, 4000, 12000) < 0.0025, "the tone in the box is taken out (40 dB down)");
    require(std::abs(level(out, 500.0, 4000, 12000) - 0.25) < 0.001, "a tone outside the box's frequencies stays");
    require(level(out, 3000.0, 0, 800) < 0.01 && level(out, 3000.0, 15200, 16000) < 0.01, "a box over the whole clip reaches its ends");
}

static void removeInTime() {
    const auto in = tones();
    auto out = in;
    require(spectral::apply(out, rate, 6400, 9600, 2500.0, 3500.0, 0.0), "a box in time renders");
    require(level(out, 3000.0, 7500, 8500) < 0.0025, "inside the box the tone is gone");
    for (std::size_t i = 0; i < in.size(); ++i)
        if (i + spectral::size < 6400 || i >= 9600 + spectral::size) require(out[i] == in[i], "audio a window away from the box is untouched");
}

static void lower() {
    auto out = tones();
    require(spectral::apply(out, rate, 0, out.size(), 2500.0, 3500.0, std::pow(10.0, -12.0 / 20.0)), "lowering renders");
    require(std::abs(level(out, 3000.0, 4000, 12000) - 0.25 * 0.251189) < 0.001, "the box is lowered by 12 dB");
    auto same = tones();
    require(spectral::apply(same, rate, 0, same.size(), 2500.0, 3500.0, 1.0) && same == tones(), "a gain of one changes nothing");
}

static void refusals() {
    auto x = tones();
    require(!spectral::apply(x, rate, 0, x.size(), 3000.0, 3000.0, 0.0), "an empty frequency range is refused");
    require(!spectral::apply(x, rate, 10, 10, 0.0, 100.0, 0.0), "an empty time range is refused");
    require(!spectral::apply(x, rate, 0, x.size() + 1, 0.0, 100.0, 0.0), "a box past the end is refused");
    require(!spectral::apply(x, rate, 0, x.size(), 0.0, 100.0, 2.0), "a box can only lower");
}

static void picture() {
    const auto in = tones();
    const auto s = spectral::analyse(in, {}, 0, in.size(), 10);
    require(s.columns == 10 && s.db.size() == 10u * spectral::bins, "one column of bins for each pixel column asked for");
    const auto at = [&](int column, double hz) { return s.db[static_cast<std::size_t>(column) * spectral::bins + static_cast<std::size_t>(std::lround(hz * spectral::size / rate))]; };
    require(at(5, 3000.0) > -15.0f && at(5, 500.0) > -15.0f, "the tones show in their bins");
    require(at(5, 1800.0) < -60.0f, "there is nothing between them");
}

int main() {
    removeBand(); removeInTime(); lower(); refusals(); picture();
    std::cout << "SpectralEditTests passed\n";
    return 0;
}
