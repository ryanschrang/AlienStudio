#pragma once
#include "DrumStretch.h"
#include "ArrangementWarp.h"
#include "StreamedClipView.h"
#include "ToneEngine.h"
#include "SessionProject.h"
#include "TruePeak48k.h"
#include "SpectralBalance48k.h"
#include "IntegratedLoudness48k.h"
#include "ExportSettings.h"
#include "ExternalExportCodec.h"
#include "RealtimeBounce.h"
#include "StockEffects.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <filesystem>
#include <unordered_map>

namespace alien {
using DrumSamplePointers = std::array<std::array<const SessionAudioClip*, drumPadCount>, maxSessionTracks>;

// What to render besides the Session clips: the Channel Rack's sounds, and which part of the song.
// T1-09: an export with an outside plugin ends once its output has stayed below this level (-100 dBFS) for this long.
inline constexpr float exportSilence = 1.0e-5f;
inline constexpr double exportQuietSeconds = 0.25;

// Triangular (TPDF) dither: two uniform values of half a step each, summed, so the noise spans one step either side. Its
// generator starts from the same seed in every export, so exporting the same song twice writes the same file.
class ExportDither {
public:
    explicit ExportDither(int bitDepth) noexcept : step(1.0f / static_cast<float>(1 << (bitDepth - 1))) {}   // JUCE writes 1.0 as 2^(bits-1)
    float next() noexcept { return (uniform() + uniform()) * step; }
    float stepSize() const noexcept { return step; }
private:
    float uniform() noexcept {   // xorshift32, in [-0.5, 0.5)
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return static_cast<float>(state >> 8) * (1.0f / 16777216.0f) - 0.5f;
    }
    float step;
    std::uint32_t state{0x9e3779b9u};
};

// Per-export delivery preferences. Project defaults continue to describe the lossless file.
struct SongExportDelivery {
    static constexpr int maxTagLength = 256;
    bool mono{}, oggCopy{};
    juce::String title, artist, album, copyright;   // PARITY-36: every tag is optional; each is up to maxTagLength
    bool mp3Copy{}, aacCopy{};
    int mp3Kbps{320};                               // constant bit rate of the MP3 copy: 128, 192, 256 or 320
    int mp3Vbr{-1};                                 // PARITY-36: 0 (V0, best), 2 or 4 make the MP3 copy variable-rate instead; -1 keeps mp3Kbps
    double bpm{};                                   // PARITY-36: the tempo tag of the MP3 and M4A copies; 0 leaves it out, else 20 to 400
    juce::File ffmpeg;
    bool splitMono{};                               // PARITY-36: two mono files, "<name>-L" and "<name>-R", in a new folder, in place of the stereo file

    bool usesExternalEncoder() const noexcept { return mp3Copy || aacCopy; }
    bool hasCopies() const noexcept { return oggCopy || usesExternalEncoder(); }
    juce::String formats(const ExportFileSettings& settings) const {
        juce::StringArray formats{settings.formatName()};
        if (oggCopy) formats.add("Ogg");
        if (mp3Copy) formats.add("MP3");
        if (aacCopy) formats.add("M4A (AAC)");
        return formats.joinIntoString(", ");
    }

    static constexpr std::array<int, 4> mp3RateChoices{320, 256, 192, 128};   // the order of the dialog's list
    static bool validMp3Kbps(int kbps) noexcept { return kbps == 128 || kbps == 192 || kbps == 256 || kbps == 320; }
    static bool validMp3Vbr(int quality) noexcept { return quality == -1 || quality == 0 || quality == 2 || quality == 4; }
    static bool validBpm(double value) noexcept { return value == 0.0 || (std::isfinite(value) && value >= 20.0 && value <= 400.0); }
    bool hasBpm() const noexcept { return bpm > 0.0; }
    bool tagsFit() const noexcept {
        return title.length() <= maxTagLength && artist.length() <= maxTagLength && album.length() <= maxTagLength
            && copyright.length() <= maxTagLength;
    }
    bool hasTags() const noexcept { return title.isNotEmpty() || artist.isNotEmpty() || album.isNotEmpty() || copyright.isNotEmpty(); }
    // The key each format names a tag by (a RIFF INFO name for WAV, an ID3-style name for Ogg). A null key leaves that tag
    // out: JUCE's Ogg writer only stores title, artist, album, comment, date, genre and track number.
    struct TagKeys { const char* title; const char* artist; const char* album; const char* copyright; };
    std::unordered_map<juce::String, juce::String> tags(const TagKeys& keys) const {
        std::unordered_map<juce::String, juce::String> entries;
        if (title.isNotEmpty()) entries.emplace(keys.title, title);
        if (artist.isNotEmpty()) entries.emplace(keys.artist, artist);
        if (album.isNotEmpty()) entries.emplace(keys.album, album);
        if (copyright.isNotEmpty() && keys.copyright != nullptr) entries.emplace(keys.copyright, copyright);
        return entries;
    }
};

struct WavExportOptions {
    std::int64_t fromTick{0};   // timeline ticks (960 to a quarter note)
    std::int64_t toTick{-1};    // -1: the end of the song
    std::array<const SessionAudioClip*, rack::maxChannels> rackClips{};
    int freezeTrack{-1};       // >=0: one post-FX, pre-fader Session track WAV.
    bool stems{false};         // target is a new folder; capture aligned buses before master processing.
    bool masterEffects{true};  // false: the engine was prepared without Master FX (the mastering assistant)
    ExportFileSettings file{};  // P0-04: the format of a Song export's one file (stems and freezes keep their own)
    int blockFrames{512};       // frames per render call (1..512); the result is the same for any size
    bool consolidate{false};   // exact range, with preroll and the mix before master processing
    // Real-time export: the prepared engine is the live one, already playing the range from its start (the caller set that up
    // on the message thread), and the mix is taken from here instead of being rendered. It runs at the device's rate.
    RealtimeBounce* realtime{nullptr};
    SongExportDelivery delivery;
    juce::String projectName;   // REQ-24: {project} in a stem pattern
};

struct MasterExportLevels {
    double peak{};
    double rms{};
    double truePeak{};
    std::optional<double> integratedLufs;
    // Energy per octave in four bands, relative to 500 Hz to 4 kHz (SpectralBalance48k), for the mastering assistant.
    std::optional<std::array<double, SpectralBalance48k::count>> balance;
};

// Owned sibling staging directory. Only this generated directory is cleaned on
// failure/cancellation; an existing destination is never intentionally replaced.
struct AudioExportFolder {
    juce::File target, staging;
    bool created{};
    explicit AudioExportFolder(juce::File destination) : target(std::move(destination)),
        staging(target.getSiblingFile(".alien-export-" + juce::Uuid().toString())) {}
    ~AudioExportFolder() { if (created) staging.deleteRecursively(); }
    bool begin() {
        if (target.exists() || staging.exists() || !target.getParentDirectory().isDirectory()) return false;
        created = staging.createDirectory().wasOk(); return created;
    }
    bool publish() {
        if (target.exists()) return false;
        std::error_code error;
        std::filesystem::rename(std::filesystem::u8path(staging.getFullPathName().toStdString()),
            std::filesystem::u8path(target.getFullPathName().toStdString()), error);
        if (error) return false;
        created = false; return true;
    }
};
inline std::unique_ptr<juce::AudioFormatWriter> openExportWriter(const juce::File& file, const ExportFileSettings& settings,
                                                                  int channels = 2, const SongExportDelivery& delivery = {}) {
    if (!settings.valid()) return {};
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (!stream) return {};
    const auto options = juce::AudioFormatWriterOptions{}.withSampleRate(settings.sampleRate).withNumChannels(channels).withBitsPerSample(settings.bitDepth)
        .withSampleFormat(settings.floatingPoint() ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                   : juce::AudioFormatWriterOptions::SampleFormat::automatic);
    switch (settings.format) {
        case ExportFormat::flac: return juce::FlacAudioFormat().createWriterFor(stream, options);
        case ExportFormat::aiff: return juce::AiffAudioFormat().createWriterFor(stream, options);
        case ExportFormat::wav: break;
    }
    return juce::WavAudioFormat().createWriterFor(stream, options.withMetadataValues(
        delivery.tags({juce::WavAudioFormat::riffInfoTitle, juce::WavAudioFormat::riffInfoArtist,
                       juce::WavAudioFormat::riffInfoProductName, juce::WavAudioFormat::riffInfoCopyright})));
}

inline std::unique_ptr<juce::AudioFormatWriter> openOggExportWriter(const juce::File& file, int rate, int channels,
                                                                     const SongExportDelivery& delivery) {
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (!stream) return {};
    return juce::OggVorbisAudioFormat().createWriterFor(stream, juce::AudioFormatWriterOptions{}
        .withSampleRate(rate).withNumChannels(channels).withBitsPerSample(32).withQualityOptionIndex(6)
        .withMetadataValues(delivery.tags({juce::OggVorbisAudioFormat::id3title, juce::OggVorbisAudioFormat::id3artist,
                                           juce::OggVorbisAudioFormat::id3album, nullptr})));
}
// Stems and freezes: a 24-bit WAV, or a 32-bit float WAV for a freeze, at the rate they were rendered at.
inline std::unique_ptr<juce::AudioFormatWriter> openExportWriter(const juce::File& file, bool floatingPoint=false, int sampleRate=48000) {
    return openExportWriter(file, ExportFileSettings{ExportFormat::wav, floatingPoint ? 32 : 24, false, sampleRate});
}

// The length a finished export file says it holds, or -1 when it does not open as that format.
inline std::int64_t exportedFrames(const juce::File& file, ExportFormat format) {
    std::unique_ptr<juce::AudioFormat> reading;
    if (format == ExportFormat::flac) reading = std::make_unique<juce::FlacAudioFormat>();
    else if (format == ExportFormat::aiff) reading = std::make_unique<juce::AiffAudioFormat>();
    else reading = std::make_unique<juce::WavAudioFormat>();
    std::unique_ptr<juce::AudioFormatReader> reader(reading->createReaderFor(file.createInputStream().release(), true));
    return reader ? reader->lengthInSamples : -1;
}

// PARITY-36: the finished stereo file becomes "<name>-L" and "<name>-R" beside it (the same format, rate and depth), and the
// stereo file is removed. Its samples are already at the file's depth (dither and normalizing are done), so each channel is
// copied across as it is, with no second dither.
inline bool splitIntoMonoFiles(const juce::File& stereo, const ExportFileSettings& settings, const SongExportDelivery& delivery,
                               const std::atomic<bool>& cancelled, juce::String& error) {
    std::unique_ptr<juce::AudioFormat> reading;
    if (settings.format == ExportFormat::flac) reading = std::make_unique<juce::FlacAudioFormat>();
    else if (settings.format == ExportFormat::aiff) reading = std::make_unique<juce::AiffAudioFormat>();
    else reading = std::make_unique<juce::WavAudioFormat>();
    std::unique_ptr<juce::AudioFormatReader> reader(reading->createReaderFor(stereo.createInputStream().release(), true));
    if (!reader || reader->numChannels != 2) { error = "Could not read the finished file to split it into mono files."; return false; }
    const auto stem = stereo.getFileNameWithoutExtension();
    const auto extension = stereo.getFileExtension();
    std::array<juce::File, 2> files{stereo.getSiblingFile(stem + "-L" + extension), stereo.getSiblingFile(stem + "-R" + extension)};
    std::array<std::unique_ptr<juce::AudioFormatWriter>, 2> writers;
    for (std::size_t c = 0; c < 2; ++c) {
        writers[c] = openExportWriter(files[c], settings, 1, delivery);
        if (!writers[c]) { error = "Cannot create the left and right mono files."; return false; }
    }
    constexpr int chunk = 4096;
    juce::AudioBuffer<float> block(2, chunk);
    for (std::int64_t at = 0; at < reader->lengthInSamples; at += chunk) {
        if (cancelled.load()) { error = "Export cancelled. No folder was published."; return false; }
        const int n = static_cast<int>(std::min<std::int64_t>(chunk, reader->lengthInSamples - at));
        if (!reader->read(&block, 0, n, at, true, true)) { error = "Could not read the file to split it into mono files."; return false; }
        for (int c = 0; c < 2; ++c) {
            const float* channel = block.getReadPointer(c);
            if (!writers[static_cast<std::size_t>(c)]->writeFromFloatArrays(&channel, 1, n)) {
                error = "Mono file write failed (check available space)."; return false;
            }
        }
    }
    const auto frames = reader->lengthInSamples;
    reader.reset();
    for (std::size_t c = 0; c < 2; ++c) {
        if (settings.format == ExportFormat::wav && !writers[c]->flush()) { error = "Mono file flush failed."; return false; }
        writers[c].reset();
        if (exportedFrames(files[c], settings.format) != frames) { error = "Cannot finish the left and right mono files (check available space)."; return false; }
    }
    if (!stereo.deleteFile()) { error = "Could not remove the stereo file."; return false; }
    return true;
}

// How many 64-bit output frames `ticks` of timeline take at `bpm`: an 18-hour song is over three billion.
inline std::int64_t exportFrameCount(std::int64_t ticks, double bpm, double sampleRate) noexcept {
    if (ticks <= 0 || !std::isfinite(bpm) || bpm <= 0 || !std::isfinite(sampleRate) || sampleRate <= 0) return 0;
    const long double frames = static_cast<long double>(ticks) * 60.0L * static_cast<long double>(sampleRate)
        / (static_cast<long double>(alien::timeline::ticksPerBeat) * static_cast<long double>(bpm));
    if (frames >= static_cast<long double>(std::numeric_limits<std::int64_t>::max()))
        return std::numeric_limits<std::int64_t>::max();
    return static_cast<std::int64_t>(std::ceil(frames - 1.0e-9L));
}
// The same on a song with tempo changes: frames from tick `from` to tick `to`.
inline std::int64_t exportFrameCount(const timeline::TempoMap& tempo, std::int64_t from, std::int64_t to, double sampleRate) noexcept {
    if (to <= from || !std::isfinite(sampleRate) || sampleRate <= 0) return 0;
    const long double frames = static_cast<long double>(tempo.secondsBetween(static_cast<double>(from), static_cast<double>(to)))
        * static_cast<long double>(sampleRate);
    if (!(frames >= 0.0L)) return 0;
    if (frames >= static_cast<long double>(std::numeric_limits<std::int64_t>::max()))
        return std::numeric_limits<std::int64_t>::max();
    return static_cast<std::int64_t>(std::ceil(frames - 1.0e-9L));
}

// Hardware devices only run on the audio device, so an offline render through an active one would be missing its
// sound. Names the first chain that stops this render (freezeTrack >= 0: that track's chain only; stems are taken
// before the Master, and some renders leave it out), as text for the user; empty when nothing does.
// PARITY-36: the compressed copies of each finished stem WAV, written beside it in the stem folder (stereo, the stem's rate, no tags).
inline bool stemCopies(const std::vector<juce::File>& stems, const SongExportDelivery& delivery, const std::atomic<bool>& cancelled, juce::String& error) {
    for (const auto& stem : stems) {
        if (cancelled.load()) { error = "Stem export cancelled; no folder published."; return false; }
        auto input = stem.createInputStream();
        std::unique_ptr<juce::AudioFormatReader> reader(input ? juce::WavAudioFormat().createReaderFor(input.release(), true) : nullptr);
        if (!reader) { error = "Could not read a stem to copy it."; return false; }
        const int rate = static_cast<int>(reader->sampleRate);
        if (delivery.oggCopy) {
            auto ogg = openOggExportWriter(stem.withFileExtension(".ogg"), rate, 2, SongExportDelivery{});
            if (!ogg) { error = "Could not create an Ogg copy of a stem."; return false; }
            juce::AudioBuffer<float> block(2, 16384);
            for (juce::int64 at = 0; at < reader->lengthInSamples; at += block.getNumSamples()) {
                const int n = static_cast<int>(std::min<juce::int64>(block.getNumSamples(), reader->lengthInSamples - at));
                if (!reader->read(&block, 0, n, at, true, true) || !ogg->writeFromAudioSampleBuffer(block, 0, n)) {
                    error = "Ogg write failed for a stem. Check available space."; return false;
                }
            }
        }
        const auto encode = [&](const char* extension, external_export::Codec codec) {
            return external_export::encode(delivery.ffmpeg, stem, juce::File{}, stem.withFileExtension(extension), codec, rate, 2, 1.0,
                                           cancelled, error, delivery.mp3Kbps, delivery.mp3Vbr);
        };
        if ((delivery.mp3Copy && !encode(".mp3", external_export::Codec::mp3)) || (delivery.aacCopy && !encode(".m4a", external_export::Codec::aac))) return false;
    }
    return true;
}

inline juce::String externalDeviceBlockingRender(const SessionProjectData& project, int freezeTrack, bool skipMaster = false) {
    // The name of the hardware device a slot holds, or empty when it holds none or it is bypassed.
    const auto device = [](const PluginState& state) -> juce::String {
        if (state.bypass || state.descriptionXml.isEmpty()) return {};
        juce::PluginDescription description;
        const auto xml = juce::parseXML(state.descriptionXml);
        if (!xml || !description.loadFromXml(*xml) || !stock::isStock(description)) return {};
        if (description.fileOrIdentifier == stock::catalog[18].id) return "External Audio Effect";
        if (description.fileOrIdentifier == stock::instrumentCatalog[0].id) return "External Instrument";
        return {};
    };
    juce::String found;
    const auto active = [&](const PluginState& state) { found = device(state); return found.isNotEmpty(); };
    const auto blocks = [&](const PluginRackState& rack) {
        if (active(rack.instrument)) return true;
        if (std::any_of(rack.effects.begin(), rack.effects.end(), active)) return true;
        return std::any_of(rack.layers.begin(), rack.layers.end(),
            [&](const InstrumentLayer& layer) { return std::any_of(layer.effects.begin(), layer.effects.end(), active); });
    };
    const auto text = [&](const juce::String& chain) {
        return chain + " has an " + found + ", which only runs on the audio device. Bypass it to render.";
    };
    const auto named = [](const juce::String& own, const juce::String& otherwise) { return own.isNotEmpty() ? own : otherwise; };
    for (std::size_t t = 0; t < project.plugins.size(); ++t) {
        if (freezeTrack >= 0 && static_cast<int>(t) != freezeTrack) continue;
        if (t < project.trackSettings.size() && project.trackSettings[t].frozen()) continue;
        if (blocks(project.plugins[t]))
            return text(named(t < project.trackNames.size() ? project.trackNames[t] : juce::String(),
                              "Track " + juce::String(static_cast<int>(t) + 1)));
    }
    if (freezeTrack >= 0) return {};
    if (!skipMaster && blocks(project.masterPlugins)) return text("Master");
    for (std::size_t r = 0; r < project.returnPlugins.size(); ++r)
        if (blocks(project.returnPlugins[r])) return text(defaultReturnName(static_cast<int>(r)));
    for (std::size_t b = 0; b < project.busPlugins.size(); ++b)
        if (blocks(project.busPlugins[b])) return text(named(project.buses[b].name, "Bus " + juce::String(static_cast<int>(b) + 1)));
    return {};
}

// Worker-only render, with an isolated engine using exactly the live DSP path.
// The caller retains all pointed-to sample assets until this function returns.
inline bool exportArrangementWav(const juce::File& target, const SessionProjectData& project,
    const ArrangementPlayback& livesong, const DrumSamplePointers& drums,
    const std::atomic<bool>& cancelled, juce::String& error, ToneEngine* preparedEngine = nullptr,
    const WavExportOptions& options = {}, std::optional<MasterExportLevels>* masterLevels = nullptr) {
    if (masterLevels) masterLevels->reset();
    std::vector<std::shared_ptr<const SessionAudioClip>> stretched;   // REQ-11: drum pad copies, until the render ends
    const bool freezing=options.freezeTrack>=0;
    const bool capture=options.stems || freezing;
    const auto& delivery = options.delivery;
    const bool batch = delivery.hasCopies() || delivery.splitMono;   // a new folder holds the files
    const bool external = delivery.usesExternalEncoder();
    const int channels = delivery.mono ? 1 : 2;
    // PARITY-36: stems may carry Ogg, MP3 and M4A copies; mono and tags stay Song and loop options.
    if (((capture || options.consolidate) && (delivery.mono || delivery.hasTags() || delivery.splitMono)) || ((freezing || options.consolidate) && batch)) {
        error = "Use Song or loop export for mono, tags, and additional formats.";
        return false;
    }
    if (delivery.splitMono && (delivery.mono || delivery.hasTags() || delivery.hasCopies())) {
        error = "Split mono files are the left and right channels on their own: they cannot also be mixed to mono, tagged or copied to other formats.";
        return false;
    }
    if (!delivery.tagsFit() || (delivery.hasTags() && !batch && options.file.format != ExportFormat::wav)) {
        error = "Tags need WAV or a compressed copy, and title, artist, album and copyright can each contain up to 256 characters.";
        return false;
    }
    if (delivery.mp3Copy && !SongExportDelivery::validMp3Kbps(delivery.mp3Kbps)) {
        error = "The MP3 bit rate is 128, 192, 256 or 320 kbps.";
        return false;
    }
    if (!SongExportDelivery::validMp3Vbr(delivery.mp3Vbr)) {
        error = "The MP3 variable bit rate is V0, V2 or V4.";
        return false;
    }
    if (!SongExportDelivery::validBpm(delivery.bpm)) {
        error = "The tempo tag is 20 to 400 beats per minute.";
        return false;
    }
    if (external && !delivery.ffmpeg.existsAsFile()) {
        error = "MP3 and M4A export require an FFmpeg executable.";
        return false;
    }
    if (batch && (target.exists() || !target.getParentDirectory().isDirectory())) {
        error = "Choose a new export folder inside an existing directory.";
        return false;
    }
    const auto cancelMessage = options.stems ? "Stem export cancelled; no folder published."
        : batch ? "Export cancelled. No folder was published." : "Export cancelled; existing file unchanged.";
    // P0-04: every render (Song file, stems, freeze) runs the engine and its plugins at the chosen rate.
    const double exportRate = static_cast<double>(options.file.sampleRate);
    if(options.freezeTrack < -1 || options.freezeTrack>=project.trackCount() || (freezing && options.stems)
        || (freezing && project.trackSettings[static_cast<std::size_t>(options.freezeTrack)].frozen())) {
        error="Invalid freeze target.";return false;
    }
    if (!options.file.valid()) { error="That bit depth is not available in that format."; return false; }
    if (!project.valid() || !livesong.timeline.valid(project.trackCount(), project.sceneCount(), project.channelRack.patternCount)
        || !livesong.timeline.hasRegions()) {
        error="Add at least one clip or pattern to the Arrangement before exporting."; return false;
    }
    const bool live = options.realtime != nullptr;
    if (live && (!preparedEngine || capture || options.consolidate)) {
        error = "A real-time export records the Song through the audio device; stems, freezes and consolidation render offline."; return false;
    }
    // A real-time export runs on the audio device, which is where the hardware is, so it is the way to export with it.
    if (!live) if (const auto blocked = externalDeviceBlockingRender(project, options.freezeTrack, options.stems || !options.masterEffects); blocked.isNotEmpty()) {
        error = blocked; return false;
    }
    if (live && std::abs(preparedEngine->deviceRate() - static_cast<double>(options.file.sampleRate)) > 0.5) {
        error = "A real-time export is written at the audio device's rate, " + juce::String(preparedEngine->deviceRate(), 0) + " Hz.";
        return false;
    }
    // The export plays the song through once from the requested start, never looping.
    // (A snapshot is megabytes: it lives on the heap, never on this thread's stack.)
    auto song = std::make_shared<ArrangementPlayback>(livesong);
    if(freezing)std::erase_if(song->timeline.regions,[&](const timeline::Region& region){return region.row!=options.freezeTrack;});
    song->timeline.loopEnabled = false;
    song->timeline.tempo = project.bpm;
    const std::int64_t songEnd = song->timeline.length();
    const std::int64_t from = std::clamp<std::int64_t>(options.fromTick, 0, songEnd);
    const std::int64_t to = options.toTick < 0 ? songEnd : std::clamp<std::int64_t>(options.toTick, 0, songEnd);
    if (to <= from) { error="Nothing to export in that range."; return false; }
    const auto renderFrom = options.consolidate ? std::int64_t{0} : from;
    if (!live && !prepareArrangementWarps(*song, cancelled, error, renderFrom, to)) return false;   // the live engine has its own
    if (!live) { StreamedClipViews views; views.apply(*song); }   // reversed and looped disk clips; kept and retained with song->warped

    // Open every streamed source this render will play before touching the destination, so a missing
    // file is reported up front. Each voice later opens its own reader, so a clip placed twice is read
    // independently each time.
    for (const auto& region : song->timeline.regions) {
        if (region.muted || region.row < 0 || region.row >= project.trackCount()
            || region.end() <= renderFrom || region.start >= to) continue;
        const auto* clip = song->clipFor(region, static_cast<std::size_t>(region.row)).audio;
        if (clip == nullptr || !clip->streamed()) continue;
        std::unique_ptr<DiskAudioReader> reader;
        try { reader = clip->streamSource->valid() ? clip->streamSource->open() : nullptr; } catch (...) {}
        if (!reader) {
            error = "Cannot open streamed source for track " + juce::String(region.row + 1)
                + ", scene " + juce::String(region.source + 1)
                + ". The file may be missing or unreadable.";
            return false;
        }
    }
    bool hasPlugins = !capture && !project.masterPlugins.effects.empty();
    if(!freezing)for (const auto& rack : project.returnPlugins) hasPlugins = hasPlugins || !rack.effects.empty();
    if(!freezing)for (const auto& rack : project.busPlugins) hasPlugins = hasPlugins || !rack.effects.empty();

    for (std::size_t t=0;t<project.plugins.size();++t) {
        if(project.trackSettings[t].frozen() || (freezing && static_cast<int>(t)!=options.freezeTrack))continue;
        const auto& rack=project.plugins[t];hasPlugins=hasPlugins || !rack.instrument.descriptionXml.isEmpty() || !rack.effects.empty() || !rack.padInserts.empty();
    }
    // The Channel Rack's plugin instruments (T1-09) also need instances prepared on the message thread.
    for (int c=0;c<project.channelRack.channelCount;++c) hasPlugins=hasPlugins || project.channelRack.info[static_cast<std::size_t>(c)].hasPlugin();
    if (hasPlugins && !preparedEngine) {
        error="Prepare plugin instances on the message thread before export"; return false;
    }
    auto ownedEngine = preparedEngine ? std::unique_ptr<ToneEngine>{} : std::make_unique<ToneEngine>();
    auto* engine = preparedEngine ? preparedEngine : ownedEngine.get();
    struct RestoreOfflineFlags {
        PluginRuntime& runtime;
        std::array<bool,PluginRuntime::rackCount> frozen{};
        std::array<std::array<bool,PluginRuntime::maxEffectSlots>,PluginRuntime::rackCount> bypass{};
        explicit RestoreOfflineFlags(PluginRuntime& owner) : runtime(owner) {
            for(std::size_t r=0;r<frozen.size();++r){frozen[r]=runtime.racks[r].frozen;for(std::size_t i=0;i<bypass[r].size();++i)bypass[r][i]=runtime.racks[r].effects[i].bypass;}
        }
        ~RestoreOfflineFlags(){for(std::size_t r=0;r<frozen.size();++r){runtime.racks[r].frozen=frozen[r];for(std::size_t i=0;i<bypass[r].size();++i)runtime.racks[r].effects[i].bypass=bypass[r][i];}}
    };
    std::optional<RestoreOfflineFlags> restoreFlags;
    if (!live) restoreFlags.emplace(*engine->plugins);   // the live engine's flags are the user's
    const auto faultsBefore = engine->plugins->faultCount.load();
    const auto shortfallsBefore = engine->plugins->alignmentShortfalls();
    if (!live) {
    if (capture) {
        engine->stemCapture = std::make_unique<StemCapture>();engine->stemCapture->freezeTrack=options.freezeTrack;
        if(freezing) {
            for(int t=0;t<maxSessionTracks;++t)if(t!=options.freezeTrack)engine->plugins->racks[static_cast<std::size_t>(t)].frozen=true;
            for(int k=0;k<maxReturns;++k)engine->plugins->racks[PluginRuntime::returnIndex(k)].frozen=true;
            for(int b=0;b<maxBuses;++b)engine->plugins->racks[PluginRuntime::busIndex(b)].frozen=true;

        }
        for (auto& slot : engine->plugins->racks[PluginRuntime::masterIndex].effects) slot.bypass = true;
    } else engine->stemCapture.reset();
    engine->renderStreamsDeterministically();   // streamed clips are read here, on this thread, in order
    engine->masterControls.gain.store(project.masterGain);
    engine->tuning.set(project.tuning);   // MIDI-09: exports and freezes play the project tuning
    for (std::size_t r = 0; r < engine->returns.size(); ++r) {
        engine->returns[r].set(project.returns[r].settings);
        engine->returns[r].active.store(project.returns[r].used);
    }
    // A freeze renders one track on its own, so it goes through no bus.
    for (std::size_t b = 0; b < engine->buses.size(); ++b) {
        engine->buses[b].set(project.buses[b].settings);
        engine->buses[b].active.store(!freezing && project.buses[b].used);
    }

    for(int t=0;t<project.trackCount();++t)engine->plugins->racks[static_cast<std::size_t>(t)].frozen=
        project.trackSettings[static_cast<std::size_t>(t)].frozen() || (freezing && t!=options.freezeTrack);
    std::vector<InstrumentAuxRoute> auxRoutes;
    if (!freezing) for (int t = 0; t < project.trackCount(); ++t) {
        const auto input = project.trackSettings[static_cast<std::size_t>(t)].auxInput;
        const auto source = project.trackRegistry.resolve(input.source);
        if (source && source->role == TrackRole::session)
            auxRoutes.push_back({static_cast<int>(source->key) - 1, input.bus, t});
    }
    if (!engine->plugins->configureInstrumentOutputs(auxRoutes)) {
        error = "An instrument auxiliary route is unavailable. Check the plugin outputs before exporting.";
        return false;
    }
    engine->prepare(exportRate);
    engine->recording.metronome.store(false);
    for (auto& rack : engine->plugins->racks) {
        if (rack.instrument.processor) rack.instrument.processor->setNonRealtime(true);
        for (auto& slot : rack.layers)
            if (slot.processor) slot.processor->setNonRealtime(true);
        for (auto& chain : rack.layerEffects)
            for (auto& slot : chain) if (slot.processor) slot.processor->setNonRealtime(true);
        for (auto& slot : rack.effects)
            if (slot.processor) slot.processor->setNonRealtime(true);
    }
    for (auto& slot : engine->plugins->rackChannels) if (slot.processor && !slot.faulted.get()) slot.processor->setNonRealtime(true);
    if (!engine->setActiveTracks(project.trackCount())) {
        error = "Not enough memory to prepare " + juce::String(project.trackCount()) + " tracks for the export.";
        return false;
    }
    if (!engine->prepareRackChannels(project.channelRack.channelCount)) {
        error = "Not enough memory to prepare the Channel Rack's " + juce::String(project.channelRack.channelCount) + " channels for the export.";
        return false;
    }
    engine->bpm.store(project.bpm);
    engine->patternMode.store(2);
    for (std::size_t t=0;t<static_cast<std::size_t>(project.trackCount());++t) {
        auto settings=project.trackSettings[t];
        if(freezing){ settings.send.fill(0);settings.mute=false;settings.solo=false;settings.output=-1;if(static_cast<int>(t)!=options.freezeTrack)settings.freezeScene=0; }

        engine->tracks[t].set(settings);
        for (std::size_t p=0;p<drumPadCount;++p) {
            const SessionAudioClip* sample=drums[t][p];
            auto sound=project.drumPads[t][p];
            if(sample && drum_stretch::processed(sound))   // REQ-11
                if(auto copy=drum_stretch::render(*sample,sound)){sample=copy.get();sound=drum_stretch::playback(sound);stretched.push_back(std::move(copy));}
            engine->drumKits[t].samples[p].store(sample); engine->drumKits[t].pads[p].store(sound);
        }
    }
    }   // !live
    double tailSeconds = options.consolidate ? 0.0 : engine->plugins->tailSeconds();
    // How long past the end an outside plugin's undeclared tail may ring before the render stops (T1-09), or 0 for none.
    double measuredTailSeconds = !options.consolidate && engine->plugins->hasOutsidePlugins() ? 30.0 : 0.0;
    if(freezing) {
        if(project.plugins[static_cast<std::size_t>(options.freezeTrack)].instrument.descriptionXml.isEmpty()) {
            const auto& settings=project.trackSettings[static_cast<std::size_t>(options.freezeTrack)];
            double sourceTail=settings.instrument==0?presets[static_cast<std::size_t>(settings.preset)].release:0.0;
            if(settings.instrument==1)for(std::size_t p=0;p<drumPadCount;++p) {
                const auto* sample=drums[static_cast<std::size_t>(options.freezeTrack)][p];
                if(sample && sample->sampleRate>0)sourceTail=std::max(sourceTail,static_cast<double>(sample->frames)/sample->sampleRate
                    *project.drumPads[static_cast<std::size_t>(options.freezeTrack)][p].stretch);
            }
            tailSeconds+=sourceTail;
        }
        tailSeconds=std::min(30.0,tailSeconds);
        // The render's own Song runs on long enough for the frozen track to ring out; the frozen clip is only as long
        // as what is rendered. With no room for that before the longest Song, the declared tail is kept.
        const auto endFor=[&](double seconds){
            return to+static_cast<std::int64_t>(std::ceil(song->timeline.tickAfter(static_cast<double>(to),seconds)-static_cast<double>(to)))+timeline::ticksPerStep;
        };
        if(measuredTailSeconds>0 && endFor(std::max(tailSeconds,measuredTailSeconds))>timeline::maxLength)measuredTailSeconds=0;
        const auto end=endFor(std::max(tailSeconds,measuredTailSeconds));
        if(end>timeline::maxLength){error="Frozen tail exceeds the supported song length.";return false;}
        song->timeline.lengthBars=std::max(song->timeline.lengthBars,static_cast<int>(song->timeline.meterMap().barsCovering(end)));
    }
    if (!live) {
    for (const auto& w : song->warped) engine->retainDiskAudioSource(w.owner->streamSource);
    if(!engine->arrangementMailbox.publish(std::shared_ptr<const ArrangementPlayback>(song))) { error="Invalid song data.";return false; }
    for (std::size_t c = 0; c < options.rackClips.size(); ++c) engine->rackSamples[c].store(options.rackClips[c]);
    engine->rackMailbox.publish(project.channelRack.snapshot());
    engine->timelineSeek.store(renderFrom);
    engine->timelineEnd.store(!freezing && to < songEnd ? to : -1);
    engine->playing.store(true);
    }   // !live

    // Declare the folder before its writers so failure closes handles before cleanup.
    std::unique_ptr<AudioExportFolder> folder;
    std::unique_ptr<juce::TemporaryFile> temporary, staging;   // staging: the float render a normalized export scales
    std::unique_ptr<juce::AudioFormatWriter> writer, ogg;
    juce::File losslessFile, oggFile;
    const bool normalizing = !capture && options.file.normalize;
    const bool stageMix = normalizing || external;
    std::vector<std::unique_ptr<juce::AudioFormatWriter>> stemWriters;
    std::vector<int> stemBuses;
    std::vector<juce::File> stemFiles;   // PARITY-36: each finished stem, so its lossy copies are made from it
    if (options.stems) {
        folder = std::make_unique<AudioExportFolder>(target);
        if (!folder->begin()) { error="Choose a new stem folder inside an existing directory."; return false; }
        auto add = [&](int bus, const juce::String& name) {
            // A pattern of the user's own can give two stems one name: the later one is numbered.
            const auto file = folder->staging.getChildFile(name).getNonexistentSibling();
            auto output = openExportWriter(file, ExportFileSettings{ExportFormat::wav, 24, false, options.file.sampleRate});
            if (!output) return false;
            stemBuses.push_back(bus); stemWriters.push_back(std::move(output)); stemFiles.push_back(file); return true;
        };
        for (int t=0; t<project.trackCount(); ++t) {
            auto name = juce::File::createLegalFileName(project.trackNames[static_cast<std::size_t>(t)]).substring(0,64);
            if (name.isEmpty()) name="Track";
            // A track that goes to a group bus says so: its sound is in that bus's file too.
            const int output = project.trackSettings[static_cast<std::size_t>(t)].output;
            if (output >= 0) name += " (into " + juce::File::createLegalFileName(project.buses[static_cast<std::size_t>(output)].name).substring(0,64) + ")";
            file_naming::Values v;
            v.project = options.projectName; v.number = t + 1; v.name = name; v.track = name; v.bpm = project.bpm;
            if (!add(t, file_naming::fileName(project.fileNaming.stem, "{number} - {name}", v) + ".wav")) {
                error="Cannot create track stem."; return false;
            }
        }
        for (int b=0; b<maxBuses; ++b) {
            if (!project.buses[static_cast<std::size_t>(b)].used) continue;
            auto name = juce::File::createLegalFileName(project.buses[static_cast<std::size_t>(b)].name).substring(0,64);
            if (name.isEmpty()) name="Bus";
            if (!add(StemCapture::busBase+b, "Bus " + juce::String(b+1) + " - " + name + ".wav")) {
                error="Cannot create bus stem."; return false;
            }
        }

        // One file per return that exists, named by its slot ("Return A.wav"), and by its name too once it is renamed.
        for (int r=0; r<maxReturns; ++r) {
            const auto& ret = project.returns[static_cast<std::size_t>(r)];
            if (!ret.used) continue;
            auto name = defaultReturnName(r);
            if (ret.name != name) {
                const auto own = juce::File::createLegalFileName(ret.name).substring(0,64);
                if (own.isNotEmpty()) name += " - " + own;
            }
            if (!add(StemCapture::returnBase+r, name + ".wav")) {
                error="Cannot create return stem."; return false;
            }
        }
        if (!add(StemCapture::directBus,"Channel Rack - Master.wav")) { error="Cannot create rack stem."; return false; }
    } else {
        if (batch) {
            folder = std::make_unique<AudioExportFolder>(target);
            if (!folder->begin()) { error = "Could not create a new export folder."; return false; }
            const auto name = target.getFileName();
            losslessFile = folder->staging.getChildFile(name + options.file.extension());
            if (delivery.oggCopy) {
                oggFile = folder->staging.getChildFile(name + ".ogg");
                ogg = openOggExportWriter(oggFile, options.file.sampleRate, channels, delivery);
                if (!ogg) { error = "Could not create the Ogg writer."; return false; }
            }
        } else {
            temporary = std::make_unique<juce::TemporaryFile>(target);
            losslessFile = temporary->getFile();
        }
        if (stageMix) {
            const auto floatTarget = folder ? folder->staging.getChildFile("render.wav") : target.withFileExtension(".wav");
            staging = std::make_unique<juce::TemporaryFile>(floatTarget);
            writer = openExportWriter(staging->getFile(), ExportFileSettings{ExportFormat::wav, 32, false, options.file.sampleRate}, channels);
        } else {
            writer = freezing ? openExportWriter(losslessFile, true, options.file.sampleRate) : openExportWriter(losslessFile, options.file, channels, delivery);
        }
        if (!writer) { error=juce::String("Cannot create the ")+(freezing ? "WAV" : options.file.formatName())+" writer."; return false; }
    }

    const int block = std::clamp(options.blockFrames, 1, PluginRuntime::blockSize);
    juce::AudioBuffer<float> buffer(2,block);
    // The written copy of each block takes the dither; the master levels below measure the mix itself.
    const bool dithering = !capture && !stageMix && options.file.dithered();
    juce::AudioBuffer<float> dithered(channels, dithering ? block : 0);
    juce::AudioBuffer<float> mono(1, delivery.mono ? block : 0);
    const auto writeOgg = [&](const juce::AudioBuffer<float>& source, int start, int count) {
        if (!ogg) return true;
        for (int c = 0; c < channels; ++c)
            if (!allFinite(source.getReadPointer(c) + start, count)) return false;
        return ogg->writeFromAudioSampleBuffer(source, start, count);
    };
    ExportDither dither(options.file.bitDepth);
    const auto latency = static_cast<std::int64_t>(engine->plugins->latencySamples()
        - (options.stems ? engine->plugins->rackLatency(engine->plugins->racks[PluginRuntime::masterIndex]) : 0));
    const auto tail = static_cast<std::int64_t>(std::ceil(tailSeconds * exportRate));
    const auto frames = exportFrameCount(song->timeline.tempoMap(), from, to, exportRate);
    if (frames <= 0 || frames > std::numeric_limits<std::int64_t>::max() - latency - tail) {
        error="Export duration is too long."; return false;
    }
    // Use the selected interval's frame count, even if the preroll start falls between samples.
    const auto preroll = exportFrameCount(song->timeline.tempoMap(), renderFrom, from, exportRate);
    const auto skip = latency + preroll;
    const auto total = frames + skip + tail;
    // T1-09: an outside plugin's declared tail is not trusted (Valhalla Supermassive declares none and rings for about
    // 7 s), so an export or freeze with one keeps rendering past it until the output (the master, every stem, or the
    // frozen track) has been below exportSilence for exportQuietSeconds, at most 30 s past the end. Stock effects declare
    // their real tails, so a project with none renders exactly as long as before.
    const bool measureTail = measuredTailSeconds > 0;
    const auto renderedSongEnd = frames + latency;
    const auto tailLimit = measureTail ? std::max(total, renderedSongEnd + static_cast<std::int64_t>(std::ceil(measuredTailSeconds * exportRate))) : total;
    const auto quietWindow = static_cast<std::int64_t>(std::ceil(exportQuietSeconds * exportRate));
    std::int64_t quietFor = 0, rendered = 0, written = 0;
    const bool measureMaster = (masterLevels && !capture) || stageMix;
    bool finiteMaster = true;
    // A live engine has played before: only streams that fail from here on are this export's.
    std::array<std::uint64_t, maxSessionTracks> underrunsBefore{};
    std::array<bool, maxSessionTracks> failedBefore{};
    if (live) {
        for (std::size_t t = 0; t < static_cast<std::size_t>(project.trackCount()); ++t) {
            underrunsBefore[t] = engine->sessionStreamUnderruns(t); failedBefore[t] = engine->sessionStreamFailed(t);
        }
        options.realtime->begin();
    }
    double peak = 0, squares = 0;
    std::array<TruePeak48k, 2> truePeak;   // four-times oversampling at any rate
    IntegratedLoudness48k loudness(exportRate);
    SpectralBalance48k balance(exportRate);
    for(std::int64_t offset=0;offset<total || (offset<tailLimit && quietFor<quietWindow);offset+=block) {
        if(cancelled.load()) {
            error = cancelMessage;return false;
        }
        const auto count=static_cast<int>(std::min<std::int64_t>(block,(offset<total?total:tailLimit)-offset));
        buffer.clear();
        float* outputs[]{buffer.getWritePointer(0),buffer.getWritePointer(1)};
        if (live) {   // the device's callback renders; its mix arrives through the queue
            if (!options.realtime->pull(outputs, count, cancelled, cancelMessage, error)) return false;
        } else engine->audioDeviceIOCallbackWithContext(nullptr,0,outputs,2,count,{});
        if(freezing)for(int c=0;c<2;++c)buffer.copyFrom(c,0,engine->stemCapture->buses[static_cast<std::size_t>(options.freezeTrack)],c,0,count);
        // The prepared engine has no Master FX. Take its aligned mix before master gain and the output limiter.
        if (options.consolidate)
            for (int c = 0; c < 2; ++c) buffer.copyFrom(c, 0, engine->plugins->master, c, 0, count);
        if (cancelled.load()) {
            error = cancelMessage;return false;
        }
        // Rendering offline never waits for a stream, so a stream that cannot supply a frame has failed. Live, a late one
        // left a gap in what was heard.
        for (std::size_t t = 0; t < static_cast<std::size_t>(project.trackCount()); ++t)
            if ((engine->sessionStreamFailed(t) && !failedBefore[t]) || engine->sessionStreamUnderruns(t) != underrunsBefore[t]) {
                error="Reading streamed source failed for track " + juce::String(static_cast<int>(t) + 1) + ".";
                return false;
            }
        if (!live) for (const auto& [id, window] : song->streamWindows) if (window->failed()) {   // live-warped clips read from disk
            const auto* region = song->timeline.find(id);
            error="Reading streamed source failed for track " + juce::String(region != nullptr ? region->row + 1 : 0) + ".";
            return false;
        }
        const int start=static_cast<int>(std::clamp<std::int64_t>(skip-offset,0,count));
        if ((capture || options.consolidate || batch || live) && engine->plugins->faultCount.load() != faultsBefore) {
            error=live ? "A plugin failed during the export; no output published." : "Plugin failed during offline capture; no output published."; return false;
        }
        // A plugin reported more latency than its alignment stage held (T1-04 D): this pass is out of step. The stem capture's
        // own lines count the same way (D20).
        if (engine->plugins->alignmentShortfalls() != shortfallsBefore || (capture && engine->stemCapture->shortfalls != 0)) {
            error="A plugin's latency grew during export, so the tracks were not lined up; no output published. Export again.";
            return false;
        }
        if (measureTail) {   // what this block wrote: the master, or every stem
            float level = 0;
            const auto louder = [&](const juce::AudioBuffer<float>& b) {
                for (int c = 0; c < 2; ++c) level = std::max(level, b.getMagnitude(c, start, count - start));
            };
            if (count > start) {
                if (options.stems) for (const int bus : stemBuses) louder(engine->stemCapture->buses[static_cast<std::size_t>(bus)]);
                else louder(buffer);
            }
            quietFor = offset + count <= renderedSongEnd ? 0 : !(level < exportSilence) ? 0 : quietFor + count;
        }
        rendered = offset + count;
        if (count > start) {
            const auto* mix = &buffer;
            if (delivery.mono) {
                const auto* left = buffer.getReadPointer(0);
                const auto* right = buffer.getReadPointer(1);
                auto* samples = mono.getWritePointer(0);
                for (int i = start; i < count; ++i) samples[i] = 0.5f * left[i] + 0.5f * right[i];
                mix = &mono;
            }
            if (options.stems) {
                for (std::size_t b=0; b<stemWriters.size(); ++b) {
                    const auto& source = engine->stemCapture->buses[static_cast<std::size_t>(stemBuses[b])];
                    if (!allFinite(source.getReadPointer(0)+start,count-start)
                        || !allFinite(source.getReadPointer(1)+start,count-start)
                        || !stemWriters[b]->writeFromAudioSampleBuffer(source,start,count-start)) {
                        error="Stem write failed (invalid audio or unavailable disk)."; return false;
                    }
                }
            } else {
                if (!stageMix && !writeOgg(*mix, start, count - start)) {
                    error = "Ogg write failed. Check available space and source audio.";
                    return false;
                }
                const auto* source = mix;
                if (dithering) {
                    for (int i = start; i < count; ++i)   // interleaved, so each channel's noise is its own
                        for (int c = 0; c < channels; ++c) dithered.setSample(c, i, mix->getSample(c, i) + dither.next());
                    source = &dithered;
                }
                if (((freezing || options.consolidate) && (!allFinite(buffer.getReadPointer(0)+start,count-start) || !allFinite(buffer.getReadPointer(1)+start,count-start)))
                    || !writer->writeFromAudioSampleBuffer(*source,start,count-start)) {
                    error="Audio write failed (check available space)."; return false;
                }
                written += count - start;
            }
            if (measureMaster && finiteMaster) {
                juce::ScopedNoDenormals noDenormals;
                const auto* left = mix->getReadPointer(0);
                const auto* right = channels == 2 ? mix->getReadPointer(1) : nullptr;
                for (int i = start; i < count; ++i) {
                    const double l = left[i], r = right ? right[i] : 0.0;
                    if (!std::isfinite(l) || !std::isfinite(r)) { finiteMaster = false; break; }
                    peak = std::max({peak, std::abs(l), std::abs(r)});
                    squares += l * l + r * r;
                    truePeak[0].push(l);
                    truePeak[1].push(r);
                    loudness.push(l, r);
                    balance.push(l, r);
                }
            }
        }
    }
    double gain = 1.0;   // what a normalized export scaled the render by
    if (options.stems) {
        for (auto& output : stemWriters) if (!output->flush()) { error="Stem flush failed."; return false; }
        stemWriters.clear();
        if (batch && !stemCopies(stemFiles, delivery, cancelled, error)) return false;
        if (!folder->staging.getChildFile("README.txt").replaceWithText(
            "Alien Studio stems: " + ExportFileSettings::rateName(options.file.sampleRate)
            + ", 24-bit stereo. All files share the same start and length.\n"
            + juce::String(batch ? "Each stem also has the compressed copies you chose (.ogg, .mp3, .m4a), made from the same render.\n" : "") +
            "Track files include track FX, faders, pan and volume/pan automation. Returns are separate files.\n"
            "Group buses are separate files (\"Bus N - name\") after their FX and fader. A track marked \"(into name)\" goes to that bus,\n"
            "so its sound is also inside the bus file; leave it out when summing.\n"
            "Channel Rack - Master contains channels routed directly to master. Muting/soloing follows the project.\n"
            "Master FX, master gain and final limiter are excluded. The sum of the bus files, the tracks not marked \"(into ...)\", the returns\n"
            "and Channel Rack - Master reconstructs the pre-master bus, subject to 24-bit quantization/clipping.\n"

            "Plugin tails use the host's existing 30-second maximum. Silence is retained for alignment.\n")) {
            error="Cannot write stem notes."; return false;
        }
    } else {
        if (stageMix) {   // Finish the requested files from the same floating-point mix.
            if (!writer->flush()) { error="Audio flush failed."; return false; }
            writer.reset();
            if (!finiteMaster) { error = "The rendered mix contains invalid audio."; return false; }
            if (normalizing) {
                gain = options.file.normalizeGain(std::max(truePeak[0].peak(), truePeak[1].peak()), loudness.lufs());
            }
            std::unique_ptr<juce::AudioFormatReader> reader(juce::WavAudioFormat().createReaderFor(staging->getFile().createInputStream().release(), true));
            if (!reader || reader->lengthInSamples != written || reader->numChannels != static_cast<unsigned>(channels)) {
                error = "Could not read the complete floating-point render.";
                return false;
            }
            writer = openExportWriter(losslessFile, options.file, channels, delivery);
            if (!writer) { error=juce::String("Cannot create the ")+options.file.formatName()+" writer."; return false; }
            constexpr int chunk = 4096;
            juce::AudioBuffer<float> scaled(channels, chunk);
            ExportDither scaleDither(options.file.bitDepth);
            written = 0;
            for (std::int64_t at = 0; at < reader->lengthInSamples; at += chunk) {
                if (cancelled.load()) { error = cancelMessage; return false; }
                const int n = static_cast<int>(std::min<std::int64_t>(chunk, reader->lengthInSamples - at));
                if (!reader->read(&scaled, 0, n, at, true, channels == 2)) { error="Could not read the floating-point render."; return false; }
                scaled.applyGain(0, n, static_cast<float>(gain));
                if (!writeOgg(scaled, 0, n)) { error = "Ogg write failed. Check available space."; return false; }
                if (options.file.dithered())
                    for (int i = 0; i < n; ++i) for (int c = 0; c < channels; ++c) scaled.setSample(c, i, scaled.getSample(c, i) + scaleDither.next());
                if (!writer->writeFromAudioSampleBuffer(scaled, 0, n)) { error="Audio write failed (check available space)."; return false; }
                written += n;
            }
            reader.reset();
            if (!external) staging.reset();
        }
        // FLAC and AIFF writers finish their file when destroyed and have no flush, so the finished file is read back instead.
        const bool wav = freezing || options.file.format == ExportFormat::wav;
        if(wav && !writer->flush()) { error="Audio flush failed.";return false; }
        writer.reset();
        if (!wav && exportedFrames(losslessFile, options.file.format) != written) {
            error=juce::String("Cannot finish the ")+options.file.formatName()+" file (check available space)."; return false;
        }
        if (delivery.splitMono && !splitIntoMonoFiles(losslessFile, options.file, delivery, cancelled, error)) return false;
    }
    if(cancelled.load()) {
        error = cancelMessage;return false;
    }
    if (ogg) {
        ogg.reset();  // Vorbis writes its final page when closed.
        auto encoded = oggFile.createInputStream();
        std::unique_ptr<juce::AudioFormatReader> reader(
            encoded ? juce::OggVorbisAudioFormat().createReaderFor(encoded.release(), true) : nullptr);
        if (!reader || reader->lengthInSamples != written || reader->numChannels != static_cast<unsigned>(channels)
            || reader->sampleRate != exportRate) {
            error = "Could not finish the Ogg file. No folder was published.";
            return false;
        }
    }
    if (external && !options.stems) {
        // Each copy has its own tag file: the tempo goes by a different key in MP3 (ID3 TBPM) and M4A (tmpo).
        const auto encode = [&](const char* extension, external_export::Codec codec) {
            std::unique_ptr<juce::TemporaryFile> tags;
            if (delivery.hasTags() || delivery.hasBpm()) {
                tags = std::make_unique<juce::TemporaryFile>(folder->staging.getChildFile(juce::String("tags") + extension + ".ffmeta"));
                const char* bpmKey = codec == external_export::Codec::mp3 ? "TBPM" : "tmpo";
                if (!tags->getFile().replaceWithText(external_export::metadataText(delivery.title, delivery.artist, delivery.album, delivery.copyright,
                                                                                   bpmKey, delivery.bpm), false, false, "\n")) {
                    error = "Could not store the export tags.";
                    return false;
                }
            }
            const auto metadata = tags ? tags->getFile() : juce::File{};
            const auto output = folder->staging.getChildFile(target.getFileName() + extension);
            return external_export::encode(delivery.ffmpeg, staging->getFile(), metadata, output, codec,
                                           options.file.sampleRate, channels, gain, cancelled, error, delivery.mp3Kbps, delivery.mp3Vbr);
        };
        if ((delivery.mp3Copy && !encode(".mp3", external_export::Codec::mp3))
            || (delivery.aacCopy && !encode(".m4a", external_export::Codec::aac))) return false;
        staging.reset();
    }
    if (cancelled.load()) { error = cancelMessage; return false; }
    if (folder ? !folder->publish() : !temporary->overwriteTargetFileWithTemporary()) {
        error = options.stems ? "Cannot publish stem folder; destination may already exist."
            : folder ? "Cannot publish the export folder. Choose a new folder." : "Cannot replace the destination file.";
        return false;
    }
    if (masterLevels && !capture && finiteMaster) {   // a normalized export reports the file it wrote (before dither)
        const double scale = normalizing ? gain : 1.0;
        auto lufs = loudness.lufs();
        if (lufs && scale > 0) *lufs += 20.0 * std::log10(scale);
        *masterLevels = MasterExportLevels{peak * scale, scale * std::sqrt(squares / (static_cast<double>(channels) * static_cast<double>(std::max<std::int64_t>(1, rendered - latency)))),
            scale * std::max(truePeak[0].peak(), truePeak[1].peak()), lufs, balance.levels()};
    }
    error.clear();return true;
}
} // namespace alien
