#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace alien {

// Persistent routing for one track. A live juce::MidiOutput is always owned by
// the message-thread device manager and is never stored in a project.
struct MidiOutputTarget {
    juce::String deviceIdentifier;
    juce::String deviceName;
    int channel{1};
    bool sendClock{};
    bool sendProgramChange{true};
    double offsetMs{};
    bool sendTimecode{};   // PARITY-19: MIDI Time Code while the transport plays

    bool valid() const noexcept {
        return deviceIdentifier.isNotEmpty() && deviceIdentifier.length() <= 255
            && deviceName.length() <= 255 && channel >= 1 && channel <= 16
            && std::isfinite(offsetMs) && offsetMs >= -5000.0 && offsetMs <= 5000.0;
    }
    bool operator==(const MidiOutputTarget&) const = default;
};

} // namespace alien
