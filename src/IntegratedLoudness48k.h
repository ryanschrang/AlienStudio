#pragma once

#include "StockDsp.h"
#include "LiveLoudness.h"
#include <optional>
#include <vector>

namespace alien {
// Offline stereo measurement. ITU-R BS.1770-5 Annex 1, tables 1 and 2. At 48 kHz it uses the standard's table; at
// another rate (P0-04: a Song exported at 44.1, 88.2 or 96 kHz) the same filters designed for that rate
// (LiveLoudness::kWeighting) and 100 ms chunks of that many frames.
class IntegratedLoudness48k {
public:
    explicit IntegratedLoudness48k(double rate = 48000.0) {
        if (rate > 0.0 && rate != 48000.0) {
            const auto k = LiveLoudness::kWeighting(rate);
            shelf = k[0]; highPass = k[1];
            chunkFrames = std::max(1, static_cast<int>(std::lround(rate * 0.1)));
        }
    }
    void push(double left, double right) {
        const double l = filter(0, left);
        const double r = filter(1, right);
        chunkEnergy += l * l + r * r;
        if (++framesInChunk < chunkFrames) return;

        // Four adjacent 100 ms chunks give a 400 ms block. Advancing one
        // chunk per measurement gives the required 75% overlap.
        chunks[nextChunk] = chunkEnergy;
        nextChunk = (nextChunk + 1) % chunks.size();
        chunkEnergy = 0;
        framesInChunk = 0;
        if (completeChunks < chunks.size()) ++completeChunks;
        if (completeChunks < chunks.size()) return;
        const double blockPower = (chunks[0] + chunks[1] + chunks[2] + chunks[3]) / (4.0 * chunkFrames);
        if (blockPower > absoluteGatePower) {
            aboveAbsoluteGate.push_back(blockPower);
            absolutePowerSum += blockPower;
        }
    }

    std::optional<double> lufs() const noexcept {
        if (aboveAbsoluteGate.empty()) return {};
        const double relativeGate = 0.1 * absolutePowerSum / static_cast<double>(aboveAbsoluteGate.size());
        double sum = 0;
        std::size_t count = 0;
        for (double power : aboveAbsoluteGate) {
            if (power <= relativeGate) continue;
            sum += power;
            ++count;
        }
        return -0.691 + 10.0 * std::log10(sum / static_cast<double>(count));
    }

private:
    dsp::BiquadCoefficients shelf{
        1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
    dsp::BiquadCoefficients highPass{1, -2, 1, -1.99004745483398, 0.99007225036621};
    int chunkFrames{4800};
    const double absoluteGatePower = std::pow(10.0, (-70.0 + 0.691) / 10.0);

    double filter(std::size_t channel, double input) noexcept {
        return highPassState[channel].process(highPass, shelfState[channel].process(shelf, input));
    }

    std::array<dsp::BiquadState, 2> shelfState{}, highPassState{};
    std::array<double, 4> chunks{};
    std::vector<double> aboveAbsoluteGate;
    double chunkEnergy{}, absolutePowerSum{};
    int framesInChunk{};
    std::size_t nextChunk{}, completeChunks{};
};
} // namespace alien
