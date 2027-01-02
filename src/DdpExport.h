#pragma once
// C5: a DDP 2.00 image folder for CD mastering: DDPID, DDPMS (the map), PQDESCR (tracks, indexes, ISRC, UPC/EAN),
// IMAGE.DAT (44.1 kHz 16-bit stereo, little-endian, 2,352 bytes a CD frame) and CHECKSUM.MD5.
//
// The byte layout follows the open description at github.com/deckcast/core (docs/specs/ddp.md), which is not the DCA
// specification. No replication plant or DDP checker has read a folder written here. Where that description says programs
// differ, this writes what its "second writer" writes (SSM and SCR "0", SIZ "017", D0 packet first, the lead-out twice).
#include "Timeline.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>
#include <atomic>
#include <optional>
#include <vector>

namespace alien::ddp {

inline constexpr int sampleRate = 44100;
inline constexpr int samplesPerFrame = 588;       // one CD frame (sector), 1/75 s
inline constexpr int firstPregapFrames = 150;     // the 2 seconds before track 1
inline constexpr int minTrackFrames = 300;        // 4 seconds
inline constexpr int maxTracks = 99;
inline constexpr std::int64_t maxDiscFrames = 360000;   // 80 minutes
inline constexpr int maxMasterIdLength = 48;

// What goes on the disc besides the audio.
struct Disc {
    std::vector<std::int64_t> trackStarts;   // the source sample each track starts at, ascending, the first 0
    int pauseSeconds{};                      // silence put before every track after the first
    juce::String upc, masterId;
    std::vector<juce::String> isrcs;         // by track; fewer than the tracks is fine, and any may be empty
};

struct Track {
    std::int64_t index00{-1};   // -1: none
    std::int64_t index01{};     // disc frames; 0 is the start of the image
    std::int64_t audioFrom{};   // the source frame the track's audio starts at
};
struct Layout {
    std::vector<Track> tracks;
    std::int64_t leadOut{};
};

// "GB-XXX-26-00001" as its 12 characters; empty stays empty; nothing when it is not an ISRC.
inline std::optional<juce::String> normaliseIsrc(const juce::String& text) {
    const auto code = text.removeCharacters(" -").toUpperCase();
    if (code.isEmpty()) return juce::String();
    if (code.length() != 12) return std::nullopt;
    for (int i = 0; i < 12; ++i) {
        const auto c = code[i];
        const bool letter = c >= 'A' && c <= 'Z', digit = c >= '0' && c <= '9';
        if (i < 2 ? !letter : i < 5 ? !(letter || digit) : !digit) return std::nullopt;
    }
    return code;
}

// An EAN-13 (a 12-digit UPC-A gets its leading zero) with a correct check digit; empty stays empty.
inline std::optional<juce::String> normaliseUpc(const juce::String& text) {
    auto code = text.removeCharacters(" -");
    if (code.isEmpty()) return juce::String();
    if (!code.containsOnly("0123456789")) return std::nullopt;
    if (code.length() == 12) code = "0" + code;
    if (code.length() != 13) return std::nullopt;
    int sum = 0;
    for (int i = 0; i < 12; ++i) sum += (static_cast<int>(code[i]) - '0') * (i % 2 == 0 ? 1 : 3);
    if ((10 - sum % 10) % 10 != static_cast<int>(code[12]) - '0') return std::nullopt;
    return code;
}

// One ISRC per track, separated by commas, semicolons or lines. An empty place is a track without one.
inline std::optional<std::vector<juce::String>> parseIsrcList(const juce::String& text, juce::String& error) {
    std::vector<juce::String> codes;
    if (text.trim().isEmpty()) return codes;
    const auto parts = juce::StringArray::fromTokens(text, ",;\n", "");
    for (int i = 0; i < parts.size(); ++i) {
        const auto code = normaliseIsrc(parts[i].trim());
        if (!code) {
            error = "The ISRC for track " + juce::String(i + 1) + " is not valid. It is 2 letters, 3 letters or digits, then 7 digits.";
            return std::nullopt;
        }
        codes.push_back(*code);
    }
    while (!codes.empty() && codes.back().isEmpty()) codes.pop_back();
    return codes;
}

// The tick each CD track starts at: the start of the range, then every Song marker inside it.
inline std::vector<std::int64_t> trackTicks(const timeline::Timeline& song, std::int64_t from, std::int64_t to) {
    std::vector<std::int64_t> ticks{from};
    for (const auto& marker : song.markers)   // ascending by tick
        if (marker.tick > ticks.back() && marker.tick < to) ticks.push_back(marker.tick);
    return ticks;
}

// Where everything falls on the disc for `totalSamples` of audio, or why it cannot be a CD. A track starts on the CD
// frame at or before its marker.
inline std::optional<Layout> plan(const Disc& disc, std::int64_t totalSamples, juce::String& error) {
    const auto fail = [&error](const juce::String& why) { error = why; return std::optional<Layout>(); };
    const auto count = static_cast<int>(disc.trackStarts.size());
    if (count < 1 || disc.trackStarts.front() != 0) return fail("A CD needs a track that starts with the audio.");
    if (count > maxTracks) return fail("A CD holds at most 99 tracks. Remove some Song markers.");
    if (!normaliseUpc(disc.upc)) return fail("The UPC/EAN is not valid. It is 12 or 13 digits, ending with its check digit.");
    if (disc.masterId.length() > maxMasterIdLength) return fail("The master ID is at most 48 characters.");
    for (int i = 0; i < disc.masterId.length(); ++i)
        if (disc.masterId[i] < 32 || disc.masterId[i] > 126) return fail("The master ID must be plain letters, digits and signs.");
    if (static_cast<int>(disc.isrcs.size()) > count) return fail("There are more ISRC codes than tracks.");
    for (const auto& isrc : disc.isrcs)
        if (!normaliseIsrc(isrc)) return fail("An ISRC code is not valid.");

    const std::int64_t audioFrames = (std::max<std::int64_t>(0, totalSamples) + samplesPerFrame - 1) / samplesPerFrame;
    const std::int64_t pause = static_cast<std::int64_t>(std::max(0, disc.pauseSeconds)) * 75;
    Layout layout;
    std::int64_t inserted = firstPregapFrames;
    for (int i = 0; i < count; ++i) {
        Track track;
        track.audioFrom = disc.trackStarts[static_cast<std::size_t>(i)] / samplesPerFrame;
        const auto next = i + 1 < count ? disc.trackStarts[static_cast<std::size_t>(i + 1)] / samplesPerFrame : audioFrames;
        if (next - track.audioFrom < minTrackFrames)
            return fail("Track " + juce::String(i + 1) + " is shorter than 4 seconds, the shortest a CD track can be. Move or remove a Song marker.");
        if (i == 0) track.index00 = 0;
        else if (pause > 0) { track.index00 = track.audioFrom + inserted; inserted += pause; }
        track.index01 = track.audioFrom + inserted;
        layout.tracks.push_back(track);
    }
    layout.leadOut = audioFrames + inserted;
    if (layout.leadOut > maxDiscFrames) return fail("The disc would be longer than 80 minutes.");
    return layout;
}

namespace detail {
inline juce::String field(const juce::String& text, int width) { return text.paddedRight(' ', width).substring(0, width); }
inline juce::String number(std::int64_t value, int width) { return juce::String(value).paddedLeft(' ', width); }
inline juce::String two(std::int64_t value) { return juce::String(value).paddedLeft('0', 2); }

inline juce::String identifier(const juce::String& upc, const juce::String& masterId) {
    return "DDP 2.00" + field(upc, 13) + field({}, 17) /* MSS, MSL, MED */ + field(masterId, maxMasterIdLength)
        + " " /* BK */ + "CD" + field({}, 39);
}

inline juce::String mapPacket(const juce::String& type, std::int64_t length, const juce::String& sub, const juce::String& mode,
                              const juce::String& storage, const juce::String& scr, const juce::String& pregap, const juce::String& name) {
    return "VVVM" + type + field({}, 8) + number(length, 8) + field({}, 8) + field(sub, 8) + field(mode, 2) + field(storage, 1)
        + field(scr, 1) + field({}, 4) + field(pregap, 4) + field({}, 4 + 1 + 2 + 2 + 12) + "017" + field(name, 17) + field({}, 37);
}

// Control "01": no pre-emphasis, digital copy not permitted.
inline juce::String pqPacket(const juce::String& track, int index, std::int64_t at, const juce::String& isrc, const juce::String& upc) {
    return "VVVS" + track + two(index) + "  " + two(at / 4500) + two(at / 75 % 60) + two(at % 75) + "01" + "  "
        + field(isrc, 12) + field(upc, 13) + field({}, 19);
}

inline juce::String descriptor(const Disc& disc, const Layout& layout, const juce::String& upc) {
    auto text = pqPacket("00", 0, 0, {}, upc);
    for (std::size_t i = 0; i < layout.tracks.size(); ++i) {
        const auto& track = layout.tracks[i];
        const auto number = two(static_cast<std::int64_t>(i + 1));
        auto isrc = i < disc.isrcs.size() ? *normaliseIsrc(disc.isrcs[i]) : juce::String();
        if (track.index00 >= 0) { text << pqPacket(number, 0, track.index00, isrc, {}); isrc.clear(); }   // on the first packet only
        text << pqPacket(number, 1, track.index01, isrc, {});
    }
    const auto leadOut = pqPacket("AA", 1, layout.leadOut, {}, {});
    return text + leadOut + leadOut;
}

inline bool writeText(const juce::File& file, const juce::String& text) {
    return file.replaceWithData(text.toRawUTF8(), text.getNumBytesAsUTF8());
}

// IMAGE.DAT: the silences and each track's audio, in disc order.
inline bool writeAudio(const juce::File& file, juce::AudioFormatReader& source, const Layout& layout,
                       const std::atomic<bool>& cancelled, juce::String& error) {
    juce::FileOutputStream out(file);
    if (!out.openedOk()) { error = "Could not create the disc image."; return false; }
    constexpr int chunk = samplesPerFrame * 32;
    std::vector<int> left(chunk), right(chunk);
    std::vector<std::uint8_t> bytes(chunk * 4);
    std::int64_t written = 0;   // disc frames
    // `from` < 0: silence. Samples past the end of the source are silence too.
    const auto append = [&](std::int64_t from, std::int64_t frames) {
        for (std::int64_t done = 0; done < frames * samplesPerFrame;) {
            if (cancelled.load()) { error = "Export cancelled. No CD image was written."; return false; }
            const int n = static_cast<int>(std::min<std::int64_t>(chunk, frames * samplesPerFrame - done));
            std::fill(left.begin(), left.end(), 0);
            std::fill(right.begin(), right.end(), 0);
            if (from >= 0) {
                const auto at = from * samplesPerFrame + done;
                const int held = static_cast<int>(std::clamp<std::int64_t>(source.lengthInSamples - at, 0, n));
                int* channels[] = {left.data(), right.data()};
                if (held > 0 && !source.read(channels, 2, at, held, false)) { error = "Could not read the rendered audio."; return false; }
            }
            for (int i = 0; i < n; ++i) {   // the reader left-justifies; the disc takes the top 16 bits, low byte first
                const auto l = static_cast<std::uint32_t>(left[static_cast<std::size_t>(i)]) >> 16;
                const auto r = static_cast<std::uint32_t>(right[static_cast<std::size_t>(i)]) >> 16;
                auto* at = bytes.data() + i * 4;
                at[0] = static_cast<std::uint8_t>(l); at[1] = static_cast<std::uint8_t>(l >> 8);
                at[2] = static_cast<std::uint8_t>(r); at[3] = static_cast<std::uint8_t>(r >> 8);
            }
            if (!out.write(bytes.data(), static_cast<std::size_t>(n) * 4)) { error = "Could not write the disc image. Check available space."; return false; }
            done += n;
        }
        written += frames;
        return true;
    };
    for (std::size_t i = 0; i < layout.tracks.size(); ++i) {
        const auto& track = layout.tracks[i];
        const auto next = i + 1 < layout.tracks.size() ? layout.tracks[i + 1].audioFrom
                                                       : (source.lengthInSamples + samplesPerFrame - 1) / samplesPerFrame;
        if (!append(-1, track.index01 - written) || !append(track.audioFrom, next - track.audioFrom)) return false;
    }
    out.flush();
    if (out.getStatus().failed()) { error = "Could not write the disc image. Check available space."; return false; }
    return true;
}
} // namespace detail

// Writes the image folder from a 44.1 kHz 16-bit stereo WAV. `folder` must not exist; it appears complete or not at all.
inline bool writeImage(const juce::File& wav, const Disc& disc, const juce::File& folder,
                       const std::atomic<bool>& cancelled, juce::String& error) {
    error.clear();
    if (folder.exists()) { error = "That folder already exists. Choose a new name for the CD image."; return false; }
    auto stream = wav.createInputStream();
    std::unique_ptr<juce::AudioFormatReader> source(stream ? juce::WavAudioFormat().createReaderFor(stream.release(), true) : nullptr);
    if (!source || source->sampleRate != sampleRate || source->numChannels != 2 || source->bitsPerSample != 16
        || source->usesFloatingPointData) {
        error = "CD audio must be 44.1 kHz, 16-bit stereo.";
        return false;
    }
    const auto layout = plan(disc, source->lengthInSamples, error);
    if (!layout) return false;

    const auto staging = folder.getSiblingFile(".alien-ddp-" + juce::Uuid().toString());
    if (!folder.getParentDirectory().isDirectory() || staging.createDirectory().failed()) {
        error = "Could not create the CD image folder.";
        return false;
    }
    struct Cleanup { juce::File folder; ~Cleanup() { if (folder.isDirectory()) folder.deleteRecursively(); } } cleanup{staging};

    const auto upc = *normaliseUpc(disc.upc);
    const auto image = staging.getChildFile("IMAGE.DAT");
    if (!detail::writeAudio(image, *source, *layout, cancelled, error)) return false;
    const auto descriptor = detail::descriptor(disc, *layout, upc);
    const auto map = detail::mapPacket("D0", layout->leadOut, {}, "DA", "0", "0", detail::number(firstPregapFrames, 4), "IMAGE.DAT")
        + detail::mapPacket("S0", descriptor.getNumBytesAsUTF8(), "PQ DESCR", {}, {}, {}, {}, "PQDESCR");
    if (image.getSize() != layout->leadOut * samplesPerFrame * 4
        || !detail::writeText(staging.getChildFile("DDPID"), detail::identifier(upc, disc.masterId))
        || !detail::writeText(staging.getChildFile("DDPMS"), map)
        || !detail::writeText(staging.getChildFile("PQDESCR"), descriptor)) {
        error = "Could not write the CD image. Check available space.";
        return false;
    }
    juce::String sums;
    for (const char* name : {"DDPID", "DDPMS", "PQDESCR", "IMAGE.DAT"})
        sums << juce::MD5(staging.getChildFile(name)).toHexString() << "  " << name << "\r\n";
    if (cancelled.load()) { error = "Export cancelled. No CD image was written."; return false; }
    if (!detail::writeText(staging.getChildFile("CHECKSUM.MD5"), sums) || folder.exists() || !staging.moveFileTo(folder)) {
        error = "Could not publish the CD image folder.";
        return false;
    }
    return true;
}
} // namespace alien::ddp
