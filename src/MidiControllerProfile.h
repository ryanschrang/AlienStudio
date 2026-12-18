#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <string>

namespace alien {

enum class MidiControllerFamily { automatic, generic, mpkMini, mpkMiniPlus, mpkMiniIV, mpd218, flkey2Mini };

inline bool isMpkPerformancePort(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.find("mpk mini") == std::string::npos && name.find("mpkmini") == std::string::npos) return false;
    for (const auto* port : {"daw", "plugin", "plug-in", "software", "din port", "midiin2", "midiin3", "midiin4", "midiin5",
                             "port 2", "port 3", "port 4", "port 5"})
        if (name.find(port) != std::string::npos) return false;
    return true;
}
inline bool isMpd218Port(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name.find("mpd218") != std::string::npos || name.find("mpd 218") != std::string::npos
        || name.find("mpd-218") != std::string::npos;
}
// Novation also uses the Windows USB product string "FLkey Mini MK2".
inline bool isFlkey2MiniName(const std::string& lowerName) {
    return lowerName.find("flkey 2 mini") != std::string::npos
        || lowerName.find("flkey mini mk2") != std::string::npos;
}
inline bool isFlkeyDawPort(const std::string& lowerName) {
    return lowerName.find("daw") != std::string::npos || lowerName.find("midiin2") != std::string::npos
        || lowerName.find("midiout2") != std::string::npos || lowerName.find("midi in 2") != std::string::npos
        || lowerName.find("midi out 2") != std::string::npos;
}
inline bool isFlkey2MiniPerformancePort(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return isFlkey2MiniName(name) && !isFlkeyDawPort(name);
}
enum class MidiActivityKind { none, key, pad, knob, modulation, sustain, pitchBend };

inline MidiControllerFamily recognizeMidiController(const std::string& deviceName) {
    if (isFlkey2MiniPerformancePort(deviceName)) return MidiControllerFamily::flkey2Mini;
    if (isMpd218Port(deviceName)) return MidiControllerFamily::mpd218;
    std::string name=deviceName;
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    if(name.find("mpk mini") == std::string::npos && name.find("mpkmini") == std::string::npos)
        return MidiControllerFamily::generic;
    if(name.find("plus") != std::string::npos) return MidiControllerFamily::mpkMiniPlus;
    // Display/docs use "MPK mini IV". Keep matching informal "mini vi" / "mini 4" port names.
    if(name.find("iv") != std::string::npos || name.find("mini vi") != std::string::npos || name.find("mini 4") != std::string::npos)
        return MidiControllerFamily::mpkMiniIV;
    return MidiControllerFamily::mpkMini;
}
inline const char* midiControllerFamilyName(MidiControllerFamily family) noexcept {
    switch(family) {
    case MidiControllerFamily::mpkMini: return "Akai MPK mini";
    case MidiControllerFamily::mpkMiniPlus: return "Akai MPK mini Plus";
    case MidiControllerFamily::mpkMiniIV: return "Akai MPK mini IV";
    case MidiControllerFamily::mpd218: return "Akai MPD218";
    case MidiControllerFamily::flkey2Mini: return "Novation FLkey 2 Mini";
    case MidiControllerFamily::generic: return "Generic MIDI";
    default: return "Automatic";
    }
}

// Shared by the message-thread editor and MIDI callback. Every callback-side
// operation is a bounded scan over atomics; it never locks or allocates.
class MidiControllerProfile {
public:
    static constexpr int padCount = 16, knobCount = 8, mpdPadCount = 48, mpdKnobCount = 18;
    // Factory program 1 (chroma10): three banks of 16 notes on channel 10
    // and six absolute CC knobs per control bank on channel 1.
    static constexpr std::array<int, mpdKnobCount> mpdKnobCcs{3, 9, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27};

    MidiControllerProfile() { resetMpdMappings(); resetMappings(); }

    void select(MidiControllerFamily requested, const std::string& deviceName) noexcept {
        const auto previous = active();
        requestedFamily.store(static_cast<int>(requested), std::memory_order_release);
        const auto next = requested == MidiControllerFamily::automatic ? recognizeMidiController(deviceName) : requested;
        activeFamily.store(static_cast<int>(next), std::memory_order_release);
        if (next != MidiControllerFamily::mpd218 && next != MidiControllerFamily::flkey2Mini && previous != next
            && ((previous != MidiControllerFamily::mpd218 && previous != MidiControllerFamily::flkey2Mini)
                || configuredMpkCcBase.load() != knobCcBase(next)))
            applyMpkKnobDefaults(next);
    }
    MidiControllerFamily requested() const noexcept {
        return static_cast<MidiControllerFamily>(requestedFamily.load(std::memory_order_acquire));
    }
    MidiControllerFamily active() const noexcept {
        return static_cast<MidiControllerFamily>(activeFamily.load(std::memory_order_acquire));
    }
    bool isAkai() const noexcept { return isAkaiFamily(active()); }
    int numPads() const noexcept { return active() == MidiControllerFamily::flkey2Mini ? 0 : active() == MidiControllerFamily::mpd218 ? mpdPadCount : padCount; }
    int numKnobs() const noexcept { return active() == MidiControllerFamily::flkey2Mini ? 0 : active() == MidiControllerFamily::mpd218 ? mpdKnobCount : knobCount; }

    void resetMappings() noexcept {
        if (active() == MidiControllerFamily::flkey2Mini) return;
        if (active() == MidiControllerFamily::mpd218) { resetMpdMappings(); return; }
        for (int i = 0; i < padCount; ++i) padTargets[i].store(36 + i, std::memory_order_relaxed);
        applyMpkKnobDefaults(active());
    }
    void setPadTarget(int pad, int note) noexcept {
        if (pad < 0 || pad >= numPads() || note < 0 || note >= 128) return;
        if (active() == MidiControllerFamily::mpd218) mpdPadTargets[pad].store(note, std::memory_order_release);
        else padTargets[pad].store(note, std::memory_order_release);
    }
    void setKnobTarget(int knob, int cc) noexcept {
        if (knob < 0 || knob >= numKnobs() || cc < 0 || cc >= 128) return;
        if (active() == MidiControllerFamily::mpd218) mpdKnobTargets[knob].store(cc, std::memory_order_release);
        else knobTargets[knob].store(cc, std::memory_order_release);
    }
    int padTarget(int pad) const noexcept {
        if (pad < 0 || pad >= numPads()) return -1;
        return active() == MidiControllerFamily::mpd218 ? mpdPadTargets[pad].load() : padTargets[pad].load();
    }
    int knobTarget(int knob) const noexcept {
        if (knob < 0 || knob >= numKnobs()) return -1;
        return active() == MidiControllerFamily::mpd218 ? mpdKnobTargets[knob].load() : knobTargets[knob].load();
    }

    int translate(int status, int data1, int data2) noexcept {
        return translateWithFamily(active(), status, data1, data2);
    }
    int translateForDevice(MidiControllerFamily detected, int status, int data1, int data2) noexcept {
        // In Automatic mode each open port uses its own detected controller family,
        // even when another connected device is selected in the profile editor.
        const auto choice = requested();
        if (choice == MidiControllerFamily::automatic
            || (isAkaiFamily(choice) && detected == MidiControllerFamily::flkey2Mini)
            || (choice == MidiControllerFamily::flkey2Mini && isAkaiFamily(detected))
            || (isAkaiFamily(choice) && isAkaiFamily(detected)
                && (choice == MidiControllerFamily::mpd218) != (detected == MidiControllerFamily::mpd218)))
            return translateWithFamily(detected, status, data1, data2);
        return translateWithFamily(choice, status, data1, data2);
    }

    MidiActivityKind lastActivity() const noexcept {
        return static_cast<MidiActivityKind>(activityKind.load(std::memory_order_acquire));
    }
    int lastControl() const noexcept { return activityControl.load(std::memory_order_acquire); }
    int lastValue() const noexcept { return activityValue.load(std::memory_order_acquire); }
    std::uint64_t activityRevision() const noexcept { return revision.load(std::memory_order_acquire); }
private:
    static constexpr int classicKnobCcBase = 70;
    static constexpr int miniIvKnobCcBase = 24;

    static bool isAkaiFamily(MidiControllerFamily family) noexcept {
        return family == MidiControllerFamily::mpkMini || family == MidiControllerFamily::mpkMiniPlus
            || family == MidiControllerFamily::mpkMiniIV || family == MidiControllerFamily::mpd218;
    }
    static int knobCcBase(MidiControllerFamily family) noexcept {
        return family == MidiControllerFamily::mpkMiniIV ? miniIvKnobCcBase : classicKnobCcBase;
    }
    void applyMpkKnobDefaults(MidiControllerFamily family) noexcept {
        const int base = knobCcBase(family);
        for (int i = 0; i < knobCount; ++i) knobTargets[i].store(base + i, std::memory_order_relaxed);
        configuredMpkCcBase.store(base, std::memory_order_release);
    }
    void resetMpdMappings() noexcept {
        for (int i = 0; i < mpdPadCount; ++i) mpdPadTargets[i].store(36 + i, std::memory_order_relaxed);
        for (int i = 0; i < mpdKnobCount; ++i) mpdKnobTargets[i].store(mpdKnobCcs[i], std::memory_order_relaxed);
    }
    int translateWithFamily(MidiControllerFamily family, int status, int data1, int data2) noexcept {
        const int type = status & 0xf0, channel = status & 0x0f;
        const bool mpd = family == MidiControllerFamily::mpd218;
        const bool akai = isAkaiFamily(family);
        if (type == 0x80 || type == 0x90 || type == 0xa0) {
            const int pad = data1 - 36;
            if (akai && pad >= 0 && pad < (mpd ? mpdPadCount : padCount) && (!mpd || channel == 9)) {
                publish(MidiActivityKind::pad, pad, data2);
                return mpd ? mpdPadTargets[pad].load(std::memory_order_relaxed) : padTargets[pad].load(std::memory_order_relaxed);
            }
            publish(MidiActivityKind::key, data1, data2);
        } else if (type == 0xb0) {
            if (data1 == 1) publish(MidiActivityKind::modulation, data1, data2);
            else if (data1 == 64) publish(MidiActivityKind::sustain, data1, data2);
            else if (mpd && channel == 0) {
                for (int i = 0; i < mpdKnobCount; ++i) if (mpdKnobCcs[i] == data1) {
                    publish(MidiActivityKind::knob, i, data2);
                    return mpdKnobTargets[i].load(std::memory_order_relaxed);
                }
                publish(MidiActivityKind::knob, data1, data2);
            } else if (akai && !mpd) {
                const auto base = knobCcBase(family);
                const int knob = data1 - base;
                if (knob >= 0 && knob < knobCount) {
                    publish(MidiActivityKind::knob, knob, data2);
                    return configuredMpkCcBase.load(std::memory_order_acquire) == base
                        ? knobTargets[knob].load(std::memory_order_relaxed) : data1;
                }
                publish(MidiActivityKind::knob, data1, data2);
            } else publish(MidiActivityKind::knob, data1, data2);
        } else if (type == 0xe0) publish(MidiActivityKind::pitchBend, akai ? data1 | (data2 << 7) : data1, data2);
        return data1;
    }
    void publish(MidiActivityKind kind,int control,int value) noexcept {
        activityControl.store(control,std::memory_order_relaxed);
        activityValue.store(value,std::memory_order_relaxed);
        activityKind.store(static_cast<int>(kind),std::memory_order_release);
        revision.fetch_add(1,std::memory_order_release);
    }
    std::array<std::atomic<int>, padCount> padTargets{};
    std::array<std::atomic<int>, knobCount> knobTargets{};
    std::array<std::atomic<int>, mpdPadCount> mpdPadTargets{};
    std::array<std::atomic<int>, mpdKnobCount> mpdKnobTargets{};
    std::atomic<int> configuredMpkCcBase{classicKnobCcBase};
    std::atomic<int> requestedFamily{static_cast<int>(MidiControllerFamily::automatic)};
    std::atomic<int> activeFamily{static_cast<int>(MidiControllerFamily::generic)};
    std::atomic<int> activityKind{},activityControl{},activityValue{};
    std::atomic<std::uint64_t> revision{};
};

} // namespace alien
