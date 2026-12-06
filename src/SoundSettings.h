#pragma once
// Drum and string settings (INST-06 part 3, INST-05 part 6): changes to a drum-synth or string preset, relative to the
// preset, shared by Channel Rack channels (rack::Drum, rack::Strings) and Session tracks (TrackSettings).
#include "SynthEngine.h"
#include <algorithm>
#include <cmath>

namespace alien {
// Drum settings of a synth sound playing a drum-synth preset (INST-06 part 3: Channel Rack channels, format 57;
// Session tracks, format 59). They are relative to the preset, so they carry over when the channel or track changes to
// another drum: `tune` moves the body's pitch by semitones, `decay` scales how long the body and the noise ring,
// `punch` scales how far above its tune the body starts, `noise` scales the noise's level and `tone` moves the noise's
// filter by octaves. The defaults leave the preset as it is, and presets that are not drums ignore them.
struct DrumSettings {
    static constexpr float maxTune = 24.0f, minDecay = 0.25f, maxDecay = 4.0f, maxPunch = 2.0f, maxNoise = 2.0f, maxTone = 2.0f;
    float tune{0.0f}, decay{1.0f}, punch{1.0f}, noise{1.0f}, tone{0.0f};
    bool operator==(const DrumSettings&) const = default;
    bool isDefault() const noexcept { return *this == DrumSettings{}; }
    bool valid() const noexcept {
        const auto in = [](float x, float low, float high) { return std::isfinite(x) && x >= low && x <= high; };
        return in(tune, -maxTune, maxTune) && in(decay, minDecay, maxDecay) && in(punch, 0.0f, maxPunch)
            && in(noise, 0.0f, maxNoise) && in(tone, -maxTone, maxTone);
    }
    // The preset with these settings applied (SynthEngine::setPatch keeps each value in its range); a preset that is
    // not a drum comes back as it was. Called on the audio thread: no allocation.
    alien::Patch applied(alien::Patch p) const noexcept {
        if (p.waveform != alien::Waveform::drum || isDefault()) return p;
        p.drumTune *= std::exp2(static_cast<double>(tune) / 12.0);
        p.drumDecay *= decay; p.drumNoiseDecay *= decay;
        p.drumPunch *= punch;
        p.drumNoise = std::min(1.0, p.drumNoise * noise);
        p.drumColor *= std::exp2(static_cast<double>(tone));
        return p;
    }
};

// String settings of a synth sound playing a string preset (INST-05 part 6: Channel Rack channels, format 58; Session
// tracks, format 59). Like drum settings they are relative to the preset, so they carry over when the channel or track
// changes to another string sound: `position` scales where the string is plucked or bowed, `brightness` moves the
// pluck's or bow's brightness (hardness 0..1) up or down, `ring` scales how long a plucked string rings, `stiffness`
// adds to the string's stiffness B, and `pressure` and `speed` move the bow's pressure and speed (0..1) up or down. The
// defaults leave the preset as it is, and presets that are not strings ignore them.
struct StringSettings {
    static constexpr float minPosition = 0.25f, maxPosition = 2.0f, maxBrightness = 0.5f, minRing = 0.25f, maxRing = 4.0f,
                           maxStiffness = 0.01f, maxBow = 0.5f;
    float position{1.0f}, brightness{0.0f}, ring{1.0f}, stiffness{0.0f}, pressure{0.0f}, speed{0.0f};
    bool operator==(const StringSettings&) const = default;
    bool isDefault() const noexcept { return *this == StringSettings{}; }
    bool valid() const noexcept {
        const auto in = [](float x, float low, float high) { return std::isfinite(x) && x >= low && x <= high; };
        return in(position, minPosition, maxPosition) && in(brightness, -maxBrightness, maxBrightness) && in(ring, minRing, maxRing)
            && in(stiffness, 0.0f, maxStiffness) && in(pressure, -maxBow, maxBow) && in(speed, -maxBow, maxBow);
    }
    // The preset with these settings applied (SynthEngine::setPatch keeps each value in its range); a preset that is
    // not a string comes back as it was. Called on the audio thread: no allocation.
    alien::Patch applied(alien::Patch p) const noexcept {
        if (p.waveform != alien::Waveform::string || isDefault()) return p;
        p.stringPosition *= position;
        p.hardness += brightness;
        p.ring *= ring;
        p.stringStiffness += stiffness;
        p.stringBowPressure += pressure;
        p.stringBowSpeed += speed;
        return p;
    }
};
}  // namespace alien
