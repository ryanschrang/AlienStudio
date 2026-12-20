#pragma once
// P0-02 (WS-2): which external clock a project follows. The project saves the choice (format 132) so it reopens on the
// same source; the default is the internal transport, which is what every older file means. The clock itself is
// followed by the sync services (ExternalSyncEngine.h); this is only the saved setting. A MIDI clock output is a
// per-track option (MidiOutputTarget::sendClock), and OSC listening stays an application setting (OscRemote.xml), so
// neither is saved here.
#include "ExternalSyncEngine.h"
#include <juce_core/juce_core.h>
#include <optional>

namespace alien {
struct SyncSettings {
    SyncSource source{SyncSource::internal};
    bool valid() const noexcept { return source >= SyncSource::internal && source <= SyncSource::osc; }
    bool isDefault() const noexcept { return *this == SyncSettings{}; }
    // The name a project file and a command script use.
    const char* sourceId() const noexcept {
        switch (source) {
            case SyncSource::midiClock: return "midiClock";
            case SyncSource::abletonLink: return "link";
            case SyncSource::mtc: return "mtc";
            case SyncSource::osc: return "osc";
            default: return "internal";
        }
    }
    static std::optional<SyncSource> sourceFromId(const juce::String& id) {
        if (id == "internal") return SyncSource::internal;
        if (id == "midiClock") return SyncSource::midiClock;
        if (id == "link") return SyncSource::abletonLink;
        if (id == "mtc") return SyncSource::mtc;
        if (id == "osc") return SyncSource::osc;
        return std::nullopt;
    }
    const char* sourceName() const noexcept {
        switch (source) {
            case SyncSource::midiClock: return "MIDI Clock";
            case SyncSource::abletonLink: return "Ableton Link";
            case SyncSource::mtc: return "MTC / SMPTE";
            case SyncSource::osc: return "OSC";
            default: return "the internal clock";
        }
    }
    bool operator==(const SyncSettings&) const = default;
};
} // namespace alien
