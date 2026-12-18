#pragma once

// PARITY-03: REX / REX2 import (first slice).
//
// REX1 (.rex) is an AIFF FORM with optional MARK slice positions — mono PCM, no proprietary codec.
// REX2 (.rx2) commercial files use Propellerhead's lossless codec via the REX Shared Library (not
// bundled here). This build imports only an open uncompressed-PCM RX2 subset used by fixtures
// (SDAT byte length == frames * channels * 2, 16-bit big-endian). Proprietary compressed RX2 and
// ReCycle project files (.rcy) are refused with an explicit message. See docs/AUDIO_REX.md.

#include "SessionAudioClip.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace alien::rex {

inline constexpr const char* extensions = "rex;rx2";
inline constexpr const char* wildcard = "*.rex;*.rx2";
// Matches alien::drumSlicePadCount: REX markers map onto at most eight drum pads.
inline constexpr int maxPadSlices = 8;

inline juce::String proprietaryRx2Message() {
    return "This REX2 file uses Propellerhead's proprietary lossless audio codec. "
           "Alien Studio does not bundle the REX Shared Library; export WAV/AIFF from ReCycle "
           "or Reason, or use a REX1 (.rex) file. See docs/AUDIO_REX.md.";
}

inline juce::String rcyRefusalMessage() {
    return "ReCycle project files (.rcy) are not imported. Export a .rex loop or WAV/AIFF from ReCycle.";
}

inline juce::String corruptMessage(const juce::String& kind) {
    return "The " + kind + " file is damaged or uses an unsupported layout.";
}

inline bool isRex1Extension(const juce::String& extension) {
    auto lower = extension.toLowerCase();
    if (lower.startsWithChar('.')) lower = lower.substring(1);
    return lower == "rex";
}

inline bool isRex2Extension(const juce::String& extension) {
    auto lower = extension.toLowerCase();
    if (lower.startsWithChar('.')) lower = lower.substring(1);
    return lower == "rx2";
}

inline bool isRcyExtension(const juce::String& extension) {
    auto lower = extension.toLowerCase();
    if (lower.startsWithChar('.')) lower = lower.substring(1);
    return lower == "rcy";
}

inline bool isRexLikeExtension(const juce::String& extension) {
    return isRex1Extension(extension) || isRex2Extension(extension) || isRcyExtension(extension);
}

inline bool isRexLikeFile(const juce::File& file) {
    return file != juce::File{} && isRexLikeExtension(file.getFileExtension());
}

struct ImportResult {
    std::shared_ptr<SessionAudioClip> clip;
    // Ascending slice start frames (0 included when markers exist). Empty when the file has no markers.
    std::vector<std::int64_t> sliceStarts;
    juce::String error;
};

// N+1 ascending bounds for DrumPadEdit Kind::slice (2–8 pads). Caps to maxPadSlices.
inline std::vector<std::int64_t> padSliceBounds(const std::vector<std::int64_t>& sliceStarts,
                                                std::size_t frames) {
    if (frames == 0) return {};
    std::vector<std::int64_t> starts;
    starts.reserve(sliceStarts.size() + 1);
    starts.push_back(0);
    for (const auto s : sliceStarts)
        if (s > 0 && static_cast<std::size_t>(s) < frames
            && (starts.empty() || s > starts.back()))
            starts.push_back(s);
    if (starts.size() == 1) {
        // No interior markers: equal partitions like SliceClipToDrumPads (8 pads when long enough).
        if (frames < static_cast<std::size_t>(maxPadSlices)) return {};
        std::vector<std::int64_t> bounds;
        bounds.reserve(static_cast<std::size_t>(maxPadSlices) + 1);
        for (int p = 0; p <= maxPadSlices; ++p)
            bounds.push_back(static_cast<std::int64_t>(frames * static_cast<std::size_t>(p)
                                                       / static_cast<std::size_t>(maxPadSlices)));
        return bounds;
    }
    while (starts.size() > static_cast<std::size_t>(maxPadSlices))
        starts.pop_back();
    std::vector<std::int64_t> bounds = starts;
    bounds.push_back(static_cast<std::int64_t>(frames));
    if (bounds.size() < 3) return {};
    return bounds;
}

namespace detail {

inline std::uint16_t readU16BE(const juce::MemoryBlock& data, std::size_t offset) {
    if (offset + 2 > data.getSize()) return 0;
    const auto* p = static_cast<const std::uint8_t*>(data.getData()) + offset;
    return static_cast<std::uint16_t>((p[0] << 8) | p[1]);
}

inline std::uint32_t readU32BE(const juce::MemoryBlock& data, std::size_t offset) {
    if (offset + 4 > data.getSize()) return 0;
    const auto* p = static_cast<const std::uint8_t*>(data.getData()) + offset;
    return (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16)
        | (static_cast<std::uint32_t>(p[2]) << 8) | static_cast<std::uint32_t>(p[3]);
}

inline bool fourCC(const juce::MemoryBlock& data, std::size_t offset, const char* tag) {
    if (offset + 4 > data.getSize()) return false;
    return std::memcmp(static_cast<const char*>(data.getData()) + offset, tag, 4) == 0;
}

inline double readAiffExtended80(const juce::MemoryBlock& data, std::size_t offset) {
    if (offset + 10 > data.getSize()) return 0.0;
    const auto* bytes = static_cast<const std::uint8_t*>(data.getData()) + offset;
    const int sign = (bytes[0] & 0x80) ? -1 : 1;
    int exponent = ((bytes[0] & 0x7f) << 8) | bytes[1];
    std::uint64_t mantissa = 0;
    for (int i = 0; i < 8; ++i)
        mantissa = (mantissa << 8) | bytes[2 + i];
    if (exponent == 0 && mantissa == 0) return 0.0;
    exponent -= 16383;
    // Integer bit is the top of the mantissa for AIFF extended.
    double value = static_cast<double>(mantissa) / 18446744073709551616.0; // 2^64
    value = std::ldexp(value, exponent + 1);
    return sign * value;
}

inline bool loadFile(const juce::File& file, juce::MemoryBlock& data, juce::String& error) {
    if (!file.existsAsFile()) { error = "The selected audio file no longer exists."; return false; }
    if (!file.loadFileAsData(data) || data.getSize() < 12) {
        error = "The selected audio file could not be read.";
        return false;
    }
    return true;
}

inline std::shared_ptr<SessionAudioClip> clipFromPcm(double sampleRate, int channels,
                                                     const std::vector<float>& left,
                                                     const std::vector<float>& right) {
    if (left.empty() || channels < 1 || channels > 2) return {};
    auto clip = std::make_shared<SessionAudioClip>();
    clip->sampleRate = sampleRate;
    clip->channels = channels;
    clip->frames = left.size();
    clip->left = left;
    if (channels == 2) clip->right = right;
    clip->buildWaveform();
    if (!clip->valid()) return {};
    return clip;
}

inline ImportResult fail(juce::String message) { return {{}, {}, std::move(message)}; }

inline void collectSortedStarts(std::vector<std::int64_t>& starts, std::int64_t frame, std::size_t frames) {
    if (frame < 0 || static_cast<std::size_t>(frame) >= frames) return;
    starts.push_back(frame);
}

inline void finalizeStarts(std::vector<std::int64_t>& starts) {
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    if (!starts.empty() && starts.front() != 0)
        starts.insert(starts.begin(), 0);
}

// MARK chunk: numMarkers (u16) then id(u16) position(u32) pstring for each.
inline void parseAiffMarkers(const juce::MemoryBlock& data, std::size_t body, std::size_t size,
                             std::size_t frames, std::vector<std::int64_t>& starts) {
    if (size < 2) return;
    const auto count = readU16BE(data, body);
    std::size_t cursor = body + 2;
    for (std::uint16_t i = 0; i < count; ++i) {
        if (cursor + 6 > body + size || cursor + 6 > data.getSize()) break;
        cursor += 2; // id
        const auto position = static_cast<std::int64_t>(readU32BE(data, cursor));
        cursor += 4;
        if (cursor >= data.getSize()) break;
        const auto nameLen = static_cast<std::size_t>(static_cast<const std::uint8_t*>(data.getData())[cursor]);
        cursor += 1 + nameLen;
        if ((1 + nameLen) & 1) ++cursor; // pstring padded to even total including length byte
        collectSortedStarts(starts, position, frames);
    }
}

inline ImportResult importRex1Data(const juce::MemoryBlock& data) {
    if (!fourCC(data, 0, "FORM") || !fourCC(data, 8, "AIFF"))
        return fail(corruptMessage("REX"));

    double sampleRate = 0.0;
    int channels = 0;
    std::size_t frames = 0;
    int bits = 0;
    std::size_t ssndBody = 0, ssndSize = 0;
    std::size_t markBody = 0, markSize = 0;
    bool haveComm = false;

    std::size_t offset = 12;
    while (offset + 8 <= data.getSize()) {
        const auto chunkSize = static_cast<std::size_t>(readU32BE(data, offset + 4));
        const auto body = offset + 8;
        if (body + chunkSize > data.getSize()) return fail(corruptMessage("REX"));
        if (fourCC(data, offset, "COMM") && chunkSize >= 18) {
            channels = static_cast<int>(readU16BE(data, body));
            frames = static_cast<std::size_t>(readU32BE(data, body + 2));
            bits = static_cast<int>(readU16BE(data, body + 6));
            sampleRate = readAiffExtended80(data, body + 8);
            haveComm = true;
        } else if (fourCC(data, offset, "SSND") && chunkSize >= 8) {
            ssndBody = body;
            ssndSize = chunkSize;
        } else if (fourCC(data, offset, "MARK")) {
            markBody = body;
            markSize = chunkSize;
        }
        offset = body + chunkSize + (chunkSize & 1);
    }

    if (!haveComm || ssndSize < 8)
        return fail(corruptMessage("REX"));
    if (!std::isfinite(sampleRate) || sampleRate < 8000.0 || sampleRate > 192000.0)
        return fail("Audio sample rates must be between 8 kHz and 192 kHz.");
    if (channels < 1 || channels > 2)
        return fail("Only mono and stereo audio files are supported.");
    if (frames == 0 || bits != 16)
        return fail("REX1 import supports non-empty 16-bit PCM only.");

    const auto offsetField = readU32BE(data, ssndBody);
    const auto pcmStart = ssndBody + 8 + static_cast<std::size_t>(offsetField);
    const auto bytesNeeded = frames * static_cast<std::size_t>(channels) * 2;
    if (pcmStart + bytesNeeded > data.getSize() || pcmStart + bytesNeeded > ssndBody + ssndSize)
        return fail(corruptMessage("REX"));

    const auto decodedLimit = SessionAudioClip::maxDecodedBytes
        / (static_cast<std::size_t>(channels) * sizeof(float));
    if (frames > decodedLimit)
        return fail("The decoded audio clip exceeds the 128 MiB sampler limit.");

    std::vector<float> left(frames), right;
    if (channels == 2) right.resize(frames);
    const auto* pcm = static_cast<const std::uint8_t*>(data.getData()) + pcmStart;
    for (std::size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < channels; ++c) {
            const auto sampleOffset = (i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)) * 2;
            const auto raw = static_cast<std::int16_t>((pcm[sampleOffset] << 8) | pcm[sampleOffset + 1]);
            const float sample = static_cast<float>(raw) / 32768.0f;
            if (c == 0) left[i] = sample;
            else right[i] = sample;
        }
    }

    auto clip = clipFromPcm(sampleRate, channels, left, right);
    if (!clip) return fail(corruptMessage("REX"));

    ImportResult result;
    result.clip = std::move(clip);
    if (markSize > 0) {
        parseAiffMarkers(data, markBody, markSize, frames, result.sliceStarts);
        finalizeStarts(result.sliceStarts);
    }
    return result;
}

inline ImportResult importRex1(const juce::File& file) {
    juce::MemoryBlock data;
    juce::String ioError;
    if (!loadFile(file, data, ioError)) return fail(ioError);
    return importRex1Data(data);
}

// Open RX2 subset: CAT/REX2 with SINF + optional nested CAT/SLCL (SLCE starts) + SDAT = raw BE PCM16.
inline ImportResult importRex2Data(const juce::MemoryBlock& data) {
    if (!fourCC(data, 0, "CAT ") || !fourCC(data, 8, "REX2"))
        return fail(corruptMessage("REX2"));

    const auto catSize = static_cast<std::size_t>(readU32BE(data, 4));
    if (catSize + 8 > data.getSize() || catSize < 4)
        return fail(corruptMessage("REX2"));

    int channels = 0;
    std::uint32_t sampleRate = 0;
    std::size_t frames = 0;
    std::size_t sdatBody = 0, sdatSize = 0;
    bool haveSinf = false;
    std::vector<std::int64_t> starts;

    auto walk = [&](auto&& self, std::size_t begin, std::size_t end, bool inSlcl) -> bool {
        std::size_t offset = begin;
        while (offset + 8 <= end && offset + 8 <= data.getSize()) {
            const auto idOff = offset;
            const auto chunkSize = static_cast<std::size_t>(readU32BE(data, offset + 4));
            const auto body = offset + 8;
            if (body > end || body + chunkSize > end || body + chunkSize > data.getSize())
                return false;

            if (fourCC(data, idOff, "SINF") && chunkSize >= 12) {
                // Open subset layout: channels u16, sampleRate u32, frames u32, bits u16 (must be 16).
                channels = static_cast<int>(readU16BE(data, body));
                sampleRate = readU32BE(data, body + 2);
                frames = static_cast<std::size_t>(readU32BE(data, body + 6));
                const auto bits = readU16BE(data, body + 10);
                if (bits != 16) return false;
                haveSinf = true;
            } else if (fourCC(data, idOff, "SDAT")) {
                sdatBody = body;
                sdatSize = chunkSize;
            } else if (fourCC(data, idOff, "CAT ") && chunkSize >= 4) {
                if (fourCC(data, body, "SLCL")) {
                    if (!self(self, body + 4, body + chunkSize, true)) return false;
                } else if (!self(self, body + 4, body + chunkSize, inSlcl)) {
                    return false;
                }
            } else if (inSlcl && fourCC(data, idOff, "SLCE") && chunkSize >= 4) {
                const auto start = static_cast<std::int64_t>(readU32BE(data, body));
                starts.push_back(start);
            }

            offset = body + chunkSize + (chunkSize & 1);
        }
        return true;
    };

    if (!walk(walk, 12, 8 + catSize, false))
        return fail(corruptMessage("REX2"));
    if (!haveSinf || sdatSize == 0)
        return fail(corruptMessage("REX2"));
    if (sampleRate < 8000 || sampleRate > 192000)
        return fail("Audio sample rates must be between 8 kHz and 192 kHz.");
    if (channels < 1 || channels > 2)
        return fail("Only mono and stereo audio files are supported.");
    if (frames == 0) return fail("The selected audio file is empty.");

    const auto expectedPcm = frames * static_cast<std::size_t>(channels) * 2;
    if (sdatSize != expectedPcm)
        return fail(proprietaryRx2Message());

    const auto decodedLimit = SessionAudioClip::maxDecodedBytes
        / (static_cast<std::size_t>(channels) * sizeof(float));
    if (frames > decodedLimit)
        return fail("The decoded audio clip exceeds the 128 MiB sampler limit.");

    std::vector<float> left(frames), right;
    if (channels == 2) right.resize(frames);
    const auto* pcm = static_cast<const std::uint8_t*>(data.getData()) + sdatBody;
    for (std::size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < channels; ++c) {
            const auto sampleOffset = (i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)) * 2;
            const auto raw = static_cast<std::int16_t>((pcm[sampleOffset] << 8) | pcm[sampleOffset + 1]);
            const float sample = static_cast<float>(raw) / 32768.0f;
            if (c == 0) left[i] = sample;
            else right[i] = sample;
        }
    }

    auto clip = clipFromPcm(static_cast<double>(sampleRate), channels, left, right);
    if (!clip) return fail(corruptMessage("REX2"));

    ImportResult result;
    result.clip = std::move(clip);
    for (const auto s : starts)
        collectSortedStarts(result.sliceStarts, s, frames);
    finalizeStarts(result.sliceStarts);
    return result;
}

inline ImportResult importRex2(const juce::File& file) {
    juce::MemoryBlock data;
    juce::String ioError;
    if (!loadFile(file, data, ioError)) return fail(ioError);
    return importRex2Data(data);
}

} // namespace detail

inline ImportResult importData(const juce::MemoryBlock& data, const juce::String& extension) {
    if (isRcyExtension(extension))
        return detail::fail(rcyRefusalMessage());
    if (isRex1Extension(extension))
        return detail::importRex1Data(data);
    if (isRex2Extension(extension))
        return detail::importRex2Data(data);
    return detail::fail("Choose a REX (.rex) or REX2 (.rx2) file.");
}

inline ImportResult importFile(const juce::File& file) {
    if (isRcyExtension(file.getFileExtension()))
        return detail::fail(rcyRefusalMessage());
    if (isRex1Extension(file.getFileExtension()))
        return detail::importRex1(file);
    if (isRex2Extension(file.getFileExtension()))
        return detail::importRex2(file);
    return detail::fail("Choose a REX (.rex) or REX2 (.rx2) file.");
}

} // namespace alien::rex
