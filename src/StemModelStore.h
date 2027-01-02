#pragma once
// PARITY-35: the stem model is not shipped with the app. It is downloaded after the user agrees, into the user's
// application data, and a file is kept only when its size and SHA-256 match the values compiled in here.
#include "StemSeparation.h"
#include <juce_core/juce_core.h>
#include <juce_cryptography/juce_cryptography.h>
#include <array>
#include <functional>
#include <memory>

namespace alien::stem_separation::model {

struct File {
    const char* name;
    juce::int64 bytes;
    const char* sha256;
};
using Files = std::array<File, stemCount>;   // in Stem order

// Spleeter 4stems by Deezer (MIT), converted to ONNX by Best-Practice (Apache-2.0). See THIRD_PARTY_NOTICES.md.
inline constexpr Files files{{
    {"drums.fp16.onnx", 19714140, "7ae4002e5633634674f74dc3356d5875b0da894d59ce0f60e844bb8f9cb8aa92"},
    {"bass.fp16.onnx", 19714139, "ba4c4949a27222492cca49859901a873b4b71461dc48c7c5a51f93d31eb11f55"},
    {"other.fp16.onnx", 19714140, "3cc59116cb7195946ab9596d8ca25984d09c0f8a70db8cf85d063132f97bc61d"},
    {"vocals.fp16.onnx", 19714141, "db47148ab1c52709ce694893f532c91abfe3edc4d46238939570e036a22878ca"},
}};
inline constexpr const char* source = "huggingface.co/Best-Practice/spleeter-4stems-onnx";
// A fixed revision, so the files behind these addresses cannot change.
inline constexpr const char* baseUrl =
    "https://huggingface.co/Best-Practice/spleeter-4stems-onnx/resolve/486643021f18a4d057d282fff1d11b89a30e9887/";

inline juce::int64 totalBytes(const Files& set = files) {
    juce::int64 total = 0;
    for (const auto& file : set) total += file.bytes;
    return total;
}

inline juce::File defaultFolder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Models").getChildFile("spleeter-4stems");
}

inline bool matches(const juce::File& file, const File& expected) {
    if (!file.existsAsFile() || file.getSize() != expected.bytes) return false;
    return juce::SHA256(file).toHexString().equalsIgnoreCase(expected.sha256);
}

// Cheap: sizes only. The hashes are checked when a file is downloaded and again before the model is opened.
inline bool present(const juce::File& folder, const Files& set = files) {
    for (const auto& file : set) {
        const auto path = folder.getChildFile(file.name);
        if (!path.existsAsFile() || path.getSize() != file.bytes) return false;
    }
    return true;
}

// Empty when every file is there and unchanged; otherwise what is wrong.
inline juce::String verify(const juce::File& folder, const Files& set = files) {
    for (const auto& file : set) {
        const auto path = folder.getChildFile(file.name);
        if (!path.existsAsFile()) return "The stem model is not downloaded.";
        if (!matches(path, file)) return "The stem model file " + juce::String(file.name) + " is damaged. Download the model again.";
    }
    return {};
}

using Open = std::function<std::unique_ptr<juce::InputStream>(const juce::String& name)>;

inline std::unique_ptr<juce::InputStream> openFromWeb(const juce::String& name) {
    int status = 0;
    auto stream = juce::URL(juce::String(baseUrl) + name).createInputStream(
        juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
            .withConnectionTimeoutMs(30000).withNumRedirectsToFollow(8).withStatusCode(&status));
    if (status != 200) return nullptr;
    return stream;
}

struct DownloadResult {
    juce::String error;
    bool cancelled{};
    explicit operator bool() const noexcept { return error.isEmpty() && !cancelled; }
};

// Fetches the files that are missing or wrong. A file is written beside its final name and moved there only after its
// size and hash match, so a stopped or failed download never leaves a file that passes for the model.
inline DownloadResult download(const juce::File& folder, const Open& open, const Cancel& cancelled = {},
                               const Progress& progress = {}, const Files& set = files) {
    if (folder.createDirectory().failed()) return {"Could not create the model folder " + folder.getFullPathName() + "."};
    const auto total = static_cast<double>(totalBytes(set));
    juce::int64 done = 0;
    for (const auto& file : set) {
        const auto target = folder.getChildFile(file.name);
        if (matches(target, file)) { done += file.bytes; continue; }
        if (cancelled && cancelled()) return {{}, true};
        const auto part = folder.getChildFile(juce::String(file.name) + ".part");
        part.deleteFile();
        struct Remove { juce::File file; ~Remove() { file.deleteFile(); } } remove{part};
        auto input = open ? open(file.name) : nullptr;
        if (!input) return {"Could not download " + juce::String(file.name) + ". Check the internet connection and try again."};
        juce::int64 received = 0;
        {
            juce::FileOutputStream output(part);
            if (!output.openedOk()) return {"Could not write to " + folder.getFullPathName() + "."};
            juce::HeapBlock<char> buffer(65536);
            for (;;) {
                if (cancelled && cancelled()) return {{}, true};
                const int count = input->read(buffer, 65536);
                if (count <= 0) break;
                received += count;
                if (received > file.bytes) break;
                if (!output.write(buffer, static_cast<size_t>(count))) return {"Could not write the model file. Check the free disk space."};
                if (progress) progress(static_cast<double>(done + received) / total);
            }
            output.flush();
            if (output.getStatus().failed()) return {"Could not write the model file. Check the free disk space."};
        }
        if (received != file.bytes)
            return {"The download of " + juce::String(file.name) + " was the wrong size. Try again."};
        if (!matches(part, file))
            return {"The download of " + juce::String(file.name) + " did not match its checksum. Try again."};
        if (!part.moveFileTo(target)) return {"Could not save " + juce::String(file.name) + "."};
        done += file.bytes;
    }
    return {};
}

} // namespace alien::stem_separation::model
