#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <optional>

// Talkback (B5 residual): hold to send the current audio-device input to the cue/monitor path
// and dim playback. Monitoring only — machine-local prefs, never project state.
namespace alien {

inline constexpr float talkbackDefaultDimDb = -20.0f;
inline constexpr float talkbackMinDimDb = -40.0f;
inline constexpr float talkbackMaxDimDb = -6.0f;

struct TalkbackControls {
    // Message / audio thread: true while the control is held (UI or MIDI).
    std::atomic<bool> engaged{false};
    // Linear gain applied to the main (and shared-cue) playback mix while engaged.
    std::atomic<float> dimGain{0.1f}; // -20 dB default
    // First device input channel (0-based). Right uses first+1 when stereoInput is true.
    std::atomic<int> inputFirst{0};
    std::atomic<bool> stereoInput{true};
    // MIDI bind (machine prefs): channel 0-15, controller/note 0-127; source 0=CC, 1=note. -1 = unbound.
    std::atomic<int> midiChannel{-1};
    std::atomic<int> midiControl{-1};
    std::atomic<int> midiSource{-1}; // -1 unbound, 0 CC, 1 note
    // Audio thread: last engage attempt failed because no device input was available.
    std::atomic<bool> refusedNoInput{false};

    static float gainFromDb(float db) noexcept {
        const float clamped = std::isfinite(db) ? std::clamp(db, talkbackMinDimDb, talkbackMaxDimDb)
                                                : talkbackDefaultDimDb;
        return std::pow(10.0f, clamped / 20.0f);
    }

    void setDimDb(float db) noexcept { dimGain.store(gainFromDb(db), std::memory_order_relaxed); }

    // Message or audio thread. Returns false when engaging without a usable device input.
    bool setEngaged(bool on, int availableInputs) noexcept {
        if (!on) {
            engaged.store(false, std::memory_order_relaxed);
            refusedNoInput.store(false, std::memory_order_relaxed);
            return true;
        }
        if (availableInputs <= 0) {
            engaged.store(false, std::memory_order_relaxed);
            refusedNoInput.store(true, std::memory_order_relaxed);
            return false;
        }
        refusedNoInput.store(false, std::memory_order_relaxed);
        engaged.store(true, std::memory_order_relaxed);
        return true;
    }

    // Audio thread: apply a MIDI press/release against the machine-local bind.
    // value >= 64 engages (CC); notes engage on note-on and release on note-off.
    void processMidi(int channel, int control, int value, bool isNote, bool noteOn, int availableInputs) noexcept {
        if (midiChannel.load(std::memory_order_relaxed) != channel) return;
        if (midiControl.load(std::memory_order_relaxed) != control) return;
        const int source = midiSource.load(std::memory_order_relaxed);
        if (source < 0) return;
        if (isNote) {
            if (source != 1) return;
            setEngaged(noteOn, availableInputs);
            return;
        }
        if (source != 0) return;
        setEngaged(value >= 64, availableInputs);
    }
};

namespace prefs {

inline constexpr const char* talkbackFormat = "AlienStudioTalkback";

struct Talkback {
    float dimDb{talkbackDefaultDimDb};
    int midiChannel{-1};
    int midiControl{-1};
    int midiSource{-1}; // -1 unbound, 0 CC, 1 note
};

inline juce::File talkbackFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Talkback.json");
}

inline float sanitizeDimDb(float db) noexcept {
    if (!std::isfinite(db)) return talkbackDefaultDimDb;
    return std::clamp(db, talkbackMinDimDb, talkbackMaxDimDb);
}

inline juce::var toVar(const Talkback& prefs) {
    auto* root = new juce::DynamicObject();
    root->setProperty("format", talkbackFormat);
    root->setProperty("version", 1);
    root->setProperty("dimDb", sanitizeDimDb(prefs.dimDb));
    if (prefs.midiChannel >= 0 && prefs.midiChannel < 16 && prefs.midiControl >= 0 && prefs.midiControl < 128
        && (prefs.midiSource == 0 || prefs.midiSource == 1)) {
        root->setProperty("midiChannel", prefs.midiChannel);
        root->setProperty("midiControl", prefs.midiControl);
        root->setProperty("midiSource", prefs.midiSource == 1 ? "note" : "cc");
    }
    return juce::var(root);
}

inline bool saveTalkback(const Talkback& prefs, const juce::File& file) {
    file.getParentDirectory().createDirectory();
    return file.replaceWithText(juce::JSON::toString(toVar(prefs)));
}

inline Talkback loadTalkback(const juce::File& file, bool* ok = nullptr) {
    const auto stock = [&](bool good) {
        if (ok != nullptr) *ok = good;
        return Talkback{};
    };
    if (!file.existsAsFile()) return stock(true);
    if (file.getSize() > 16 * 1024) return stock(false);
    const auto parsed = juce::JSON::parse(file);
    if (!parsed.isObject()) return stock(false);
    if (parsed["format"].toString() != talkbackFormat || static_cast<int>(parsed["version"]) != 1)
        return stock(false);
    Talkback prefs;
    if (parsed.hasProperty("dimDb")) {
        const auto db = static_cast<double>(parsed["dimDb"]);
        if (!std::isfinite(db)) return stock(false);
        prefs.dimDb = sanitizeDimDb(static_cast<float>(db));
    }
    if (parsed.hasProperty("midiChannel") || parsed.hasProperty("midiControl") || parsed.hasProperty("midiSource")) {
        const int channel = static_cast<int>(parsed["midiChannel"]);
        const int control = static_cast<int>(parsed["midiControl"]);
        const auto sourceText = parsed["midiSource"].toString();
        const int source = sourceText == "note" ? 1 : sourceText == "cc" ? 0 : -1;
        if (channel < 0 || channel > 15 || control < 0 || control > 127 || source < 0) return stock(false);
        prefs.midiChannel = channel;
        prefs.midiControl = control;
        prefs.midiSource = source;
    }
    if (ok != nullptr) *ok = true;
    return prefs;
}

inline void applyTo(TalkbackControls& controls, const Talkback& prefs) noexcept {
    controls.setDimDb(prefs.dimDb);
    controls.midiChannel.store(prefs.midiChannel, std::memory_order_relaxed);
    controls.midiControl.store(prefs.midiControl, std::memory_order_relaxed);
    controls.midiSource.store(prefs.midiSource, std::memory_order_relaxed);
}

} // namespace prefs
} // namespace alien
