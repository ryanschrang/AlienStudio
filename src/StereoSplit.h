#pragma once
#include "ProjectDocument.h"
#include "TrackStructureCommands.h"
#include "DiskAudioStream.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>

// REQ-03: a stereo Song clip becomes two mono tracks, panned hard left and right, and the original clip is muted.
namespace alien::stereo_split {
struct Request {
    std::uint32_t region{};
    std::array<juce::File, 2> files;
    std::array<std::shared_ptr<SessionAudioClip>, 2> clips;
};

inline juce::String refusal(const ProjectDocument& d, std::uint32_t id) {
    const auto* r = d.timeline.find(id);
    if (!r || r->row < 0 || r->row >= d.trackCount()) return "Choose an audio clip on a track.";
    if (d.tracks[static_cast<std::size_t>(r->row)].settings.frozen()) return "Unfreeze the track before splitting its clip.";
    const auto content = d.placementContent(*r);
    if (content.audioOffline()) return "The clip's audio file is missing.";
    if (!content.hasAudio()) return "Only audio clips can be split.";
    if (content.audio->channels != 2) return "The clip is already mono.";
    if (d.trackCount() + 2 > maxSessionTracks) return "Splitting needs two free tracks.";
    return {};
}

// One channel of `source` as a 32-bit float WAV, so the split plays back the same samples. Worker thread only.
inline bool writeChannel(const juce::File& target, const SessionAudioClip& source, int channel, juce::String& error) {
    juce::TemporaryFile temp(target);
    std::unique_ptr<juce::OutputStream> stream = temp.getFile().createOutputStream();
    if (!stream) { error = "Cannot create audio file."; return false; }
    juce::WavAudioFormat format;
    auto writer = format.createWriterFor(stream, juce::AudioFormatWriterOptions{}.withSampleRate(source.sampleRate).withNumChannels(1)
        .withBitsPerSample(32).withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (!writer) { error = "Cannot create WAV writer."; return false; }
    std::unique_ptr<DiskAudioReader> reader;
    if (source.streamed()) reader = source.streamSource->open();
    if (source.streamed() && !reader) { error = "Cannot read the source audio."; return false; }
    std::array<float, 4096> left{}, right{};
    for (std::size_t offset = 0; offset < source.frames; offset += left.size()) {
        const int count = static_cast<int>(std::min(left.size(), source.frames - offset));
        if (reader) {
            if (!reader->read(static_cast<std::int64_t>(offset), left.data(), right.data(), count)) { error = "Cannot read the source audio."; return false; }
        } else {
            for (int i = 0; i < count; ++i)
                (channel == 1 ? right : left)[static_cast<std::size_t>(i)] = source.sampleAt(channel, offset + static_cast<std::size_t>(i));
        }
        const float* data[]{(channel == 1 ? right : left).data()};
        if (!writer->writeFromFloatArrays(data, 1, count)) { error = "Audio write failed."; return false; }
    }
    if (!writer->flush()) { error = "Audio flush failed."; return false; }
    writer.reset();
    if (!temp.overwriteTargetFileWithTemporary()) { error = "Cannot save the split audio."; return false; }
    return true;
}

// Pure: adds the two tracks and their clips to `d`, or leaves it untouched and says why.
inline juce::String apply(ProjectDocument& d, const Request& request) {
    if (const auto why = refusal(d, request.region); why.isNotEmpty()) return why;
    if (!request.clips[0] || !request.clips[1]) return "There is no split audio.";
    auto next = d;
    const auto original = *next.timeline.find(request.region);
    const auto from = static_cast<std::size_t>(original.row);
    const auto content = next.placementContent(original);
    const int scene = next.isValidCell(original.row, original.source) ? original.source : 0;
    for (int side = 0; side < 2; ++side) {
        if (const auto why = track_structure::apply(next, {track_structure::Kind::create}); why.isNotEmpty()) return why;
        const int row = next.trackCount() - 1;
        const auto source = next.tracks[from].settings;
        auto& track = next.tracks[static_cast<std::size_t>(row)];
        track.name = next.tracks[from].name + (side == 0 ? " L" : " R");
        track.settings = source;
        // The strip's pan is a balance, so the old pan becomes a level on each side.
        track.settings.gain = source.gain * (side == 0 ? 1.0f - std::max(0.0f, source.pan) : 1.0f + std::min(0.0f, source.pan));
        track.settings.pan = side == 0 ? -1.0f : 1.0f;
        track.settings.splitPan = {};
        track.settings.stereoWidth = 1.0f;
        track.settings.solo = false;
        track.settings.armed = false;

        auto cell = next.clip(row, scene);
        const auto k = static_cast<std::size_t>(side);
        cell.audio = request.clips[k];
        cell.audioFileName = request.files[k].getFileName();
        cell.audioFilePath = request.files[k].getFullPathName();
        next.setClip(row, scene, cell);

        auto region = original;
        region.row = row; region.source = scene; region.clip = 0; region.group = 0;
        auto song = next.timeline;
        song.tempo = next.bpm;
        if (!song.place(region) || !song.valid(next.trackCount(), next.sceneCount(), next.channelRack.patternCount))
            return "The split clips could not be placed.";
        next.timeline = std::move(song);
    }
    next.timeline.find(request.region)->muted = true;
    d = std::move(next);
    return {};
}
} // namespace alien::stereo_split
