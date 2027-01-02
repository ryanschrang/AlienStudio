#pragma once
// PARITY-35: the stem model is not shipped with the app. It is downloaded after the user agrees, into the user's
// application data, and a file is kept only when its size and SHA-256 match the values compiled in here.
#include "StemSeparation.h"
#include <array>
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
using Files = std::array<File, 4>;

// Meta's Stem Fission v1-Small (MIT), converted to 16-bit ONNX by johannhartmann (MIT). See THIRD_PARTY_NOTICES.md.
// Each .onnx file loads its weights from the .data file beside it.
inline constexpr Files files{{
    {"encoder.onnx", 616954, "69e866719a56271c86ae28b917261903b7332b97dc9861a053ea8ba22d687278"},
    {"encoder.onnx.data", 807012864, "42abbabca7f230ea12e134e99a25bf2ece0c181d95420d20c7b24bdf2c62d6c8"},
    {"separator.onnx", 673782, "777961ba61fae54f5f525bd3e532528fe99d12fe0189467a5cf46a6ca25902c7"},
    {"separator.onnx.data", 81019648, "8fa790a0259fd3973f42fe80ab046c9eb8a0e92a14dfbb35a002943db8445ccc"},
}};
inline constexpr const char* source = "huggingface.co/johannhartmann/stem-fission-onnx";
// A fixed revision, so the files behind these addresses cannot change.
inline constexpr const char* baseUrl =
    "https://huggingface.co/johannhartmann/stem-fission-onnx/resolve/3618a311068537e2f158dd112db80fee1873e01f/v1-small-fp16/";

inline juce::int64 totalBytes(const Files& set = files) {
    juce::int64 total = 0;
    for (const auto& file : set) total += file.bytes;
    return total;
}

inline juce::File defaultFolder() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("Models").getChildFile("stem-fission-v1-small");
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

// The file from byte `offset` on, or nothing if it cannot be served from there.
using Open = std::function<std::unique_ptr<juce::InputStream>(const juce::String& name, juce::int64 offset)>;

inline std::unique_ptr<juce::InputStream> openFromWeb(const juce::String& name, juce::int64 offset) {
    int status = 0;
    // The options cannot be assigned, only chained. A Range header of "bytes=0-" would answer 206, so none is sent at 0.
    const auto range = offset > 0 ? "Range: bytes=" + juce::String(offset) + "-" : juce::String();
    const auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
        .withConnectionTimeoutMs(30000).withNumRedirectsToFollow(8).withStatusCode(&status).withExtraHeaders(range);
    auto stream = juce::URL(juce::String(baseUrl) + name).createInputStream(options);
    if (status != (offset > 0 ? 206 : 200)) return nullptr;
    return stream;
}

struct DownloadResult {
    juce::String error;
    bool cancelled{};
    explicit operator bool() const noexcept { return error.isEmpty() && !cancelled; }
};

// Fetches the files that are missing or wrong. A file is written beside its final name and moved there only after its
// size and hash match, so a stopped download never leaves a file that passes for the model. What was fetched of a
// stopped download is kept, and the next one carries on from there.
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
        auto received = part.existsAsFile() ? part.getSize() : juce::int64{0};
        if (received > file.bytes) { part.deleteFile(); received = 0; }
        if (received < file.bytes) {
            auto input = open ? open(file.name, received) : nullptr;
            if (!input && received > 0) {   // the server will not resume: start this file again
                part.deleteFile();
                received = 0;
                input = open(file.name, 0);
            }
            if (!input) return {"Could not download " + juce::String(file.name) + ". Check the internet connection and try again."};
            juce::FileOutputStream output(part);   // appends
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
        if (received < file.bytes)
            return {"The download of " + juce::String(file.name) + " stopped part way. Try again to carry on."};
        if (!matches(part, file)) {
            part.deleteFile();
            return {"The download of " + juce::String(file.name) + " did not match its checksum. Try again."};
        }
        if (!part.moveFileTo(target)) return {"Could not save " + juce::String(file.name) + "."};
        done += file.bytes;
    }
    return {};
}

} // namespace alien::stem_separation::model
