#pragma once

#include "ExternalSyncEngine.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace alien {

class MidiClockSync {
public:
    static constexpr int pulsesPerQuarter = 24;
    static constexpr double minTempo = 30.0;
    static constexpr double maxTempo = 300.0;
    static constexpr std::size_t intervalWindow = 8;

    void reset() noexcept {
        intervals_.fill(0.0);
        intervalCount_ = intervalCursor_ = 0;
        havePulse_ = false;
        running_ = false;
        beatPosition_ = 0.0;
        lastPulseMs_ = 0.0;
        tempo_ = 120.0;
    }

    double tempo() const noexcept { return tempo_; }
    double beatPosition() const noexcept { return beatPosition_; }
    bool running() const noexcept { return running_; }

    template<class Emit>
    bool process(std::uint8_t status, double timestampMs, std::uint64_t generation, Emit&& emit) noexcept {
        if (generation == 0 || !std::isfinite(timestampMs) || timestampMs < 0.0) return false;
        switch (status) {
        case 0xfa:
            running_ = true;
            beatPosition_ = 0.0;
            havePulse_ = false;
            intervalCount_ = intervalCursor_ = 0;
            emit(command(generation, SyncAction::setPosition, beatPosition_, timestampMs));
            emit(command(generation, SyncAction::start, beatPosition_, timestampMs));
            return true;
        case 0xfb:
            running_ = true;
            havePulse_ = false;
            intervalCount_ = intervalCursor_ = 0;
            emit(command(generation, SyncAction::continuePlayback, beatPosition_, timestampMs));
            return true;
        case 0xfc:
            running_ = false;
            havePulse_ = false;
            intervalCount_ = intervalCursor_ = 0;
            emit(command(generation, SyncAction::stop, beatPosition_, timestampMs));
            return true;
        case 0xf8:
            processClock(timestampMs);
            if (intervalCount_ >= 4) {
                tempo_ = estimateTempo();
                emit(command(generation, SyncAction::setTempo, beatPosition_, timestampMs));
            }
            if (running_) {
                beatPosition_ += 1.0 / static_cast<double>(pulsesPerQuarter);
                emit(command(generation, SyncAction::setBeatPhase, beatPosition_, timestampMs));
            }
            return true;
        default:
            return false;
        }
    }

private:
    SyncCommand command(std::uint64_t generation, SyncAction action,
                               double position, double timestampMs) const noexcept {
        return {generation, SyncSource::midiClock, action, position, tempo_, 0, timestampMs};
    }

    void processClock(double timestampMs) noexcept {
        if (havePulse_) {
            const double delta = timestampMs - lastPulseMs_;
            const double fastest = 60000.0 / (maxTempo * pulsesPerQuarter);
            const double slowest = 60000.0 / (minTempo * pulsesPerQuarter);
            if (delta >= fastest * 0.75 && delta <= slowest * 1.25) {
                intervals_[intervalCursor_] = delta;
                intervalCursor_ = (intervalCursor_ + 1) % intervals_.size();
                intervalCount_ = std::min(intervalCount_ + 1, intervals_.size());
            } else {
                intervals_.fill(0.0);
                intervalCount_ = intervalCursor_ = 0;
            }
        }
        lastPulseMs_ = timestampMs;
        havePulse_ = true;
    }

    double estimateTempo() const noexcept {
        double total = 0.0;
        for (std::size_t i = 0; i < intervalCount_; ++i) total += intervals_[i];
        const double average = total / static_cast<double>(intervalCount_);
        if (!(average > 0.0) || !std::isfinite(average)) return tempo_;
        return std::clamp(60000.0 / (average * pulsesPerQuarter), minTempo, maxTempo);
    }

    std::array<double, intervalWindow> intervals_{};
    std::size_t intervalCount_{}, intervalCursor_{};
    double lastPulseMs_{}, beatPosition_{}, tempo_{120.0};
    bool havePulse_{}, running_{};
};

class MidiClockOutputScheduler {
public:
    static constexpr int pulsesPerQuarter = MidiClockSync::pulsesPerQuarter;
    void startAt(double beat) noexcept {
        if (!std::isfinite(beat) || beat < 0.0) { running_ = false; return; }
        running_ = true; lastBeat_ = beat;
        nextPulse_ = static_cast<std::uint64_t>(std::floor(beat * pulsesPerQuarter + 1.0e-9)) + 1;
    }
    void stop() noexcept { running_ = false; }
    bool running() const noexcept { return running_; }
    template<class Emit> void processBeat(double beat, int sampleOffset, Emit&& emit) noexcept {
        if (!running_ || !std::isfinite(beat) || beat < 0.0 || sampleOffset < 0) return;
        if (beat + 1.0e-9 < lastBeat_ || beat - lastBeat_ > 0.25) {
            lastBeat_ = beat;
            nextPulse_ = static_cast<std::uint64_t>(std::floor(beat * pulsesPerQuarter + 1.0e-9)) + 1;
            return;
        }
        lastBeat_ = beat;
        for (int emitted = 0; emitted < 4 && beat + 1.0e-9 >= static_cast<double>(nextPulse_) / pulsesPerQuarter; ++emitted, ++nextPulse_)
            emit(sampleOffset);
    }
private:
    std::uint64_t nextPulse_{};
    double lastBeat_{};
    bool running_{};
};
} // namespace alien
