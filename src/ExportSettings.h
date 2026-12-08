#pragma once
// P0-04: the file a Song export writes: its format, bit depth, dither and sample rate. A project saves its choice
// (format 61); the default is what every export wrote before, a 48 kHz 24-bit WAV with no dither, so stems, freezes
// and the deterministic export tests are unchanged.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <optional>

namespace alien {
enum class ExportFormat { wav, flac, aiff };
struct ExportFileSettings {
    static constexpr std::array<int, 4> sampleRates{44100, 48000, 88200, 96000};
    ExportFormat format{ExportFormat::wav};
    int bitDepth{24};        // 16 or 24 bits; 32 is floating point and WAV only
    bool dither{false};      // TPDF dither of one step at the reduction to 16 or 24 bits; nothing at 32-bit float
    int sampleRate{48000};   // one of sampleRates; the Song is rendered at this rate, not resampled
    // P0-04 part 3 (format 64): raise or lower the whole render so its true peak is normalizeTarget dBTP. The Song is
    // rendered once to a 32-bit float file, then scaled (and dithered) into the chosen format; nothing is limited.
    bool normalize{false};
    static constexpr double normalizeTarget = -1.0;
    bool floatingPoint() const noexcept { return bitDepth == 32; }
    bool dithered() const noexcept { return dither && !floatingPoint(); }
    bool isDefault() const noexcept { return *this == ExportFileSettings{}; }
    bool valid() const noexcept {
        if (format != ExportFormat::wav && format != ExportFormat::flac && format != ExportFormat::aiff) return false;
        if (std::find(sampleRates.begin(), sampleRates.end(), sampleRate) == sampleRates.end()) return false;
        return bitDepth == 16 || bitDepth == 24 || (bitDepth == 32 && format == ExportFormat::wav);
    }
    const char* extension() const noexcept { return format == ExportFormat::flac ? ".flac" : format == ExportFormat::aiff ? ".aiff" : ".wav"; }
    const char* formatName() const noexcept { return format == ExportFormat::flac ? "FLAC" : format == ExportFormat::aiff ? "AIFF" : "WAV"; }
    // The name a project file and a command script use: "wav", "flac" or "aiff".
    const char* formatId() const noexcept { return format == ExportFormat::flac ? "flac" : format == ExportFormat::aiff ? "aiff" : "wav"; }
    static std::optional<ExportFormat> formatFromId(const juce::String& id) {
        if (id == "wav") return ExportFormat::wav;
        if (id == "flac") return ExportFormat::flac;
        if (id == "aiff") return ExportFormat::aiff;
        return std::nullopt;
    }
    // "44.1 kHz", "48 kHz"
    static juce::String rateName(int rate) {
        return rate % 1000 == 0 ? juce::String(rate / 1000) + " kHz" : juce::String(rate / 1000.0, 1) + " kHz";
    }
    // "44.1 kHz, 16-bit FLAC, dithered"
    juce::String describe() const {
        return rateName(sampleRate) + ", " + (floatingPoint() ? "32-bit float " : juce::String(bitDepth) + "-bit ") + formatName()
            + (dithered() ? ", dithered" : "") + (normalize ? ", normalized to -1 dBTP" : "");
    }
    bool operator==(const ExportFileSettings&) const = default;
};
} // namespace alien
