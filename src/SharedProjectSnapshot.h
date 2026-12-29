#pragma once

#include "PortableProject.h"
#include <filesystem>

namespace alien::project_sharing {

inline constexpr auto folderExtension = "aliensnapshot";
inline constexpr auto projectFilename = "Session.alienstudio";

inline bool isSnapshotFile(const juce::File& file) {
    return file.getFileName() == projectFilename && file.getParentDirectory().hasFileExtension(folderExtension);
}

// Worker thread. Stage beside the destination so publication is a directory rename.
inline juce::File publish(const juce::File& folder, const juce::String& name, const SessionProjectData& project,
                          juce::String& error) {
    if (!folder.isDirectory()) {
        error = "The shared folder is unavailable.";
        return {};
    }
    const auto id = juce::Uuid().toString();
    const auto basename = juce::File::createLegalFileName(name).substring(0, 48).trim();
    const auto displayName = basename.isEmpty() ? juce::String("Session") : basename;
    const auto timestamp = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S");
    const auto destination = folder.getChildFile(displayName + " " + timestamp + " " + id + "." + folderExtension);
    const auto staging = folder.getChildFile(".alien-upload-" + id);
    if (staging.exists() || destination.exists() || staging.createDirectory().failed()) {
        error = "Could not create a new shared snapshot folder.";
        return {};
    }
    auto collected = std::make_unique<SessionProjectData>();
    if (writeSessionProjectFile(staging.getChildFile(projectFilename), project, true, *collected, error)) {
        std::error_code renameError;
        std::filesystem::rename(std::filesystem::u8path(staging.getFullPathName().toRawUTF8()),
                                std::filesystem::u8path(destination.getFullPathName().toRawUTF8()), renameError);
        if (!renameError) return destination.getChildFile(projectFilename);
        error = "Could not publish the snapshot to the shared folder.";
    }
    staging.deleteRecursively();
    return {};
}

inline bool regularSharedEntry(const juce::File& file, bool directory) {
    std::error_code error;
    const auto type = std::filesystem::symlink_status(std::filesystem::u8path(file.getFullPathName().toRawUTF8()), error);
    return !error && (directory ? std::filesystem::is_directory(type) : std::filesystem::is_regular_file(type));
}

inline bool mediaAvailable(const juce::File& file, const SessionProjectData& project) {
    const auto folder = file.getParentDirectory();
    const auto check = [&](const juce::String& path) {
        if (path.isEmpty()) return true;
        if (!path.startsWith("Session_media_") || path.containsAnyOf(":\\") || path.indexOfChar('/') != path.lastIndexOfChar('/'))
            return false;
        const auto audio = resolveProjectAudio(file, path);
        return audio != juce::File{} && audio.getParentDirectory().getParentDirectory() == folder
            && regularSharedEntry(audio.getParentDirectory(), true) && regularSharedEntry(audio, false);
    };
    for (const auto& scene : project.clips)
        for (const auto& clip : scene)
            if (!check(clip.audioFilePath)) return false;
    for (const auto& playlist : project.sessionPlaylists)
        for (const auto& clip : playlist.column)
            if (!check(clip.audioFilePath)) return false;
    for (const auto& kit : project.drumPaths)
        for (const auto& path : kit)
            if (!check(path)) return false;
    for (int c = 0; c < project.channelRack.channelCount; ++c)
        for (const auto& path : project.channelRack.info[static_cast<std::size_t>(c)].files())
            if (!check(juce::String::fromUTF8(path.c_str(), static_cast<int>(path.size())))) return false;
    return true;
}

} // namespace alien::project_sharing
