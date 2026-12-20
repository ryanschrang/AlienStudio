#pragma once

#include <juce_core/juce_core.h>
#include <atomic>

namespace alien::external_export {

inline juce::File findFfmpeg() {
   #if JUCE_WINDOWS
    constexpr auto executable = "ffmpeg.exe";
    constexpr auto separator = ";";
   #else
    constexpr auto executable = "ffmpeg";
    constexpr auto separator = ":";
   #endif
    for (const auto& entry : juce::StringArray::fromTokens(juce::SystemStats::getEnvironmentVariable("PATH", {}), separator, {})) {
        const auto path = entry.trim().unquoted();
        if (!juce::File::isAbsolutePath(path)) continue;
        const auto file = juce::File(path).getChildFile(executable);
        if (file.existsAsFile()) return file;
    }
    return {};
}

inline juce::String metadataText(const juce::String& title, const juce::String& artist,
                                 const juce::String& album = {}, const juce::String& copyright = {}) {
    const auto escaped = [](const juce::String& value) {
        return value.replace("\\", "\\\\").replace("=", "\\=").replace(";", "\\;").replace("#", "\\#")
            .replace("\r\n", "\n").replaceCharacter('\r', '\n').replace("\n", "\\\n");
    };
    return ";FFMETADATA1\n" + (title.isEmpty() ? juce::String{} : "title=" + escaped(title) + "\n")
        + (artist.isEmpty() ? juce::String{} : "artist=" + escaped(artist) + "\n")
        + (album.isEmpty() ? juce::String{} : "album=" + escaped(album) + "\n")
        + (copyright.isEmpty() ? juce::String{} : "copyright=" + escaped(copyright) + "\n");
}

inline bool canLaunchEncoder(const juce::File& file) {
   #if JUCE_WINDOWS
    // Reject damaged executables before CreateProcess can show a Windows loader dialog.
    auto stream = file.createInputStream();
    if (!stream || stream->readShort() != 0x5a4d || !stream->setPosition(0x3c)) return false;
    const auto header = stream->readInt();
    return header >= 64 && header <= stream->getTotalLength() - 4
        && stream->setPosition(header) && stream->readInt() == 0x4550;
   #else
    return file.existsAsFile();
   #endif
}

enum class Codec { mp3, aac };

inline int mp3SampleRate(int renderRate) noexcept {
    return renderRate > 48000 ? renderRate / 2 : renderRate;
}

// Worker thread only. Pass arguments directly to the child process. Tags travel
// in an FFmetadata input file so punctuation in a title cannot change arguments.
inline bool encode(const juce::File& ffmpeg, const juce::File& input, const juce::File& tags,
                   const juce::File& output, Codec codec, int renderRate, int channels, double gain,
                   const std::atomic<bool>& cancelled, juce::String& error, int mp3Kbps = 320) {
    const bool mp3 = codec == Codec::mp3;
    const auto format = juce::String(mp3 ? "MP3" : "M4A/AAC");
    if (cancelled.load()) {
        error = "Export cancelled. No folder was published.";
        return false;
    }
    juce::StringArray args{ffmpeg.getFullPathName(), "-hide_banner", "-nostdin", "-nostats", "-loglevel", "error",
                          "-xerror", "-n", "-f", "wav", "-i", input.getFullPathName()};
    if (tags != juce::File{}) args.addArray({"-f", "ffmetadata", "-i", tags.getFullPathName()});
    args.addArray({"-map", "0:a:0", "-map_metadata", tags != juce::File{} ? "1" : "-1"});
    if (gain != 1.0) args.addArray({"-af", "volume=" + juce::String(gain, 17) + ":precision=float"});
    if (mp3) {
        args.addArray({"-c:a", "libmp3lame", "-b:a", juce::String(mp3Kbps) + "k", "-ar", juce::String(mp3SampleRate(renderRate)),
                       "-id3v2_version", "3", "-f", "mp3"});
    } else {
        args.addArray({"-c:a", "aac", "-profile:a", "aac_low", "-b:a", channels == 1 ? "128k" : "256k",
                       "-movflags", "+faststart", "-f", "ipod"});
    }
    args.add(output.getFullPathName());

    juce::ChildProcess process;
    if (!canLaunchEncoder(ffmpeg) || !process.start(args, 0)) {
        error = "Could not start FFmpeg. Choose a working FFmpeg executable.";
        return false;
    }
    while (!process.waitForProcessToFinish(50)) {
        if (cancelled.load()) {
            process.kill();
            process.waitForProcessToFinish(2000);
            error = "Export cancelled. No folder was published.";
            return false;
        }
    }
    if (process.getExitCode() != 0 || !output.existsAsFile() || output.getSize() == 0) {
        error = "FFmpeg could not encode " + format + ". Check available space and use a build with the "
            + (mp3 ? "libmp3lame" : "AAC") + " encoder.";
        return false;
    }
    return true;
}

} // namespace alien::external_export
