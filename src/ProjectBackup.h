#pragma once
// CLOUD-01: a copy of each saved project in a folder the person chose: a synced folder, a network share or a USB
// drive. No account and no network code. Nothing here asks anything or touches the open project; it runs on a worker.
//
//   <backup folder>/<Project name>/backup.json                                  whose folder this is, and what was copied
//                                 /<Project name> 2026-12-23 14-03-22.alienstudio   the newest `maxBackups` saves
//                                 /media/<content key>_<file name>              each sound once, shared by those saves
//
// A backup opens like any other project, on another computer too. Every file is written beside its place under another
// name and then moved there, so a drive that is pulled out leaves no half file under a real name.
#include "PortableProject.h"
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace alien::project_backup {
inline constexpr int maxBackups = 20;
using Cancelled = std::function<bool()>;

struct Result {
    juce::File file;             // the backup of this save: a new one, or the newest when nothing had changed
    int copied{};                // media files that were new to the backup
    juce::StringArray missing;   // sounds the project names that could not be read
    juce::String error;          // empty when the backup is complete but for `missing`
    bool inside{};               // the project lives in the backup folder: nothing to do
    bool cancelled{};
};

namespace detail {
inline constexpr const char* recordName = "backup.json";
inline constexpr const char* mediaName = "media";
inline constexpr const char* partSuffix = ".part";
inline constexpr int keyLength = 33;   // 16 hex digits of length, '-', 16 of hash

// "<Name> yyyy-mm-dd hh-mm-ss[ (n)]" as something to sort by, or empty when the file is not one of our backups.
inline juce::String orderOf(const juce::String& name, const juce::File& file) {
    const auto stem = file.getFileNameWithoutExtension();
    if (!file.hasFileExtension("alienstudio") || !stem.startsWith(name + " ")) return {};
    const auto rest = stem.substring(name.length() + 1), stamp = rest.substring(0, 19), suffix = rest.substring(19);
    if (stamp.length() != 19 || !stamp.containsOnly("0123456789- ")) return {};
    if (suffix.isEmpty()) return stamp + " 0001";
    const auto count = suffix.fromFirstOccurrenceOf(" (", false, false).upToLastOccurrenceOf(")", false, false);
    if (suffix != " (" + count + ")" || count.isEmpty() || count.length() > 4 || !count.containsOnly("0123456789")) return {};
    return stamp + " " + count.paddedLeft('0', 4);
}
inline bool isOurMedia(const juce::String& name) {
    return name.length() > keyLength + 1 && name[16] == '-' && name[keyLength] == '_'
        && name.substring(0, 16).containsOnly("0123456789abcdef") && name.substring(17, keyLength).containsOnly("0123456789abcdef");
}
inline bool sameBytes(const juce::File& a, const juce::File& b) {
    juce::FileInputStream x(a), y(b);
    if (!x.openedOk() || !y.openedOk() || x.getTotalLength() != y.getTotalLength()) return false;
    std::vector<char> one(1u << 16), two(1u << 16);
    for (;;) {
        const int n = x.read(one.data(), static_cast<int>(one.size())), m = y.read(two.data(), static_cast<int>(two.size()));
        if (n != m || n < 0) return false;
        if (n == 0) return x.isExhausted() && y.isExhausted();
        if (!std::equal(one.begin(), one.begin() + n, two.begin())) return false;
    }
}
enum class Copy { done, unreadable, failed, cancelled };
// Copies `source` to `part` and gives the key of what was read.
inline Copy copyTo(const juce::File& source, const juce::File& part, juce::String& key, const Cancelled& cancelled) {
    juce::FileInputStream in(source);
    if (!in.openedOk()) return Copy::unreadable;
    part.deleteFile();
    juce::FileOutputStream out(part);
    if (!out.openedOk()) return Copy::failed;
    const auto length = in.getTotalLength();
    std::vector<char> block(1u << 18);
    std::uint64_t hash = 14695981039346656037ull;
    juce::int64 total = 0;
    for (;;) {
        if (cancelled && cancelled()) return Copy::cancelled;
        const int n = in.read(block.data(), static_cast<int>(block.size()));
        if (n <= 0) break;
        for (int i = 0; i < n; ++i) hash = (hash ^ static_cast<unsigned char>(block[static_cast<std::size_t>(i)])) * 1099511628211ull;
        if (!out.write(block.data(), static_cast<std::size_t>(n))) return Copy::failed;
        total += n;
    }
    if (total != length || in.getStatus().failed()) return Copy::unreadable;
    out.flush();
    if (out.getStatus().failed()) return Copy::failed;
    key = juce::String::toHexString(total).paddedLeft('0', 16) + "-" + juce::String::toHexString(static_cast<juce::int64>(hash)).paddedLeft('0', 16);
    return Copy::done;
}
struct Known { juce::int64 size{}, modified{}; juce::String name; };
struct Record { juce::String source; std::map<juce::String, Known> media; };
inline std::unique_ptr<Record> readRecord(const juce::File& folder) {
    const auto json = juce::JSON::parse(folder.getChildFile(recordName).loadFileAsString());
    if (json.getDynamicObject() == nullptr || json["project"].toString().isEmpty()) return {};
    auto record = std::make_unique<Record>();
    record->source = json["project"].toString();
    if (const auto* list = json["media"].getArray())
        for (const auto& m : *list) record->media[m["from"].toString()] = {static_cast<juce::int64>(m["size"]), static_cast<juce::int64>(m["modified"]), m["name"].toString()};
    return record;
}
inline bool writeRecord(const juce::File& folder, const Record& record) {
    auto root = std::make_unique<juce::DynamicObject>();
    root->setProperty("project", record.source);
    juce::Array<juce::var> list;
    for (const auto& [from, known] : record.media) {
        auto entry = std::make_unique<juce::DynamicObject>();
        entry->setProperty("from", from); entry->setProperty("size", known.size); entry->setProperty("modified", known.modified); entry->setProperty("name", known.name);
        list.add(juce::var(entry.release()));
    }
    root->setProperty("media", list);
    juce::TemporaryFile temporary(folder.getChildFile(recordName));
    return temporary.getFile().replaceWithText(juce::JSON::toString(juce::var(root.release()))) && temporary.overwriteTargetFileWithTemporary();
}
} // namespace detail

// The backups in one project's folder, newest first.
inline std::vector<juce::File> backupsIn(const juce::File& folder, const juce::String& projectName) {
    std::vector<std::pair<juce::String, juce::File>> found;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.alienstudio"))
        if (const auto order = detail::orderOf(projectName, file); order.isNotEmpty()) found.emplace_back(order, file);
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<juce::File> files;
    for (auto& f : found) files.push_back(std::move(f.second));
    return files;
}
// This project's folder in the backup folder: "<Name>", or "<Name> (2)" and so on when another project has that name.
// A folder that is not one of ours is never used, unless it is empty. None when no name is left.
inline juce::File folderFor(const juce::File& backups, const juce::File& project) {
    const auto name = project.getFileNameWithoutExtension();
    for (int n = 1; n <= 1000; ++n) {
        const auto folder = backups.getChildFile(n == 1 ? name : name + " (" + juce::String(n) + ")");
        if (!folder.exists()) return folder;
        if (!folder.isDirectory()) continue;
        if (const auto record = detail::readRecord(folder); record ? juce::File::isAbsolutePath(record->source) && juce::File(record->source) == project
                                                                   : folder.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 0) return folder;
    }
    return {};
}
// Deletes media no kept backup names. If one of them cannot be read, nobody knows what it names, so nothing goes.
inline void removeUnusedMedia(const juce::File& folder, const std::vector<juce::File>& kept) {
    std::set<juce::String> used;
    for (const auto& file : kept) {
        SessionProjectData data; juce::String error;
        if (!parseSessionProject(file.loadFileAsString(), data, error)) return;
        const auto prefix = juce::String(detail::mediaName) + "/";
        forEachProjectFile(data, [&](juce::String& path) { if (path.startsWith(prefix)) used.insert(path.substring(prefix.length())); return true; });
    }
    for (const auto& file : folder.getChildFile(detail::mediaName).findChildFiles(juce::File::findFiles, false))
        if (const auto name = file.getFileName(); (detail::isOurMedia(name) && used.count(name) == 0) || (name.endsWith(detail::partSuffix) && name.length() == 32 + 5))
            file.deleteFile();
}

// Backs up the project as it is on disk. Worker thread.
inline Result run(const juce::File& backups, const juce::File& project, const Cancelled& cancelled = {}, int keep = maxBackups) {
    Result result;
    const auto fail = [&](const juce::String& why) { result.error = why; return result; };
    if (!backups.isDirectory()) return fail("The backup folder is not available: " + backups.getFullPathName());
    if (project.isAChildOf(backups)) { result.inside = true; return result; }
    SessionProjectData data; juce::String error;
    if (!project.existsAsFile() || !parseSessionProject(project.loadFileAsString(), data, error))
        return fail("The saved project could not be read" + (error.isNotEmpty() ? ": " + error : juce::String(".")));
    const auto folder = folderFor(backups, project);
    const auto media = folder.getChildFile(detail::mediaName);
    if (folder == juce::File{} || folder.createDirectory().failed() || media.createDirectory().failed())
        return fail("Could not create this project's folder in " + backups.getFullPathName());
    auto record = detail::readRecord(folder);
    if (!record) {
        record = std::make_unique<detail::Record>();
        record->source = project.getFullPathName();
        if (!detail::writeRecord(folder, *record)) return fail("Could not write to " + folder.getFullPathName());
    }
    std::map<juce::String, juce::String> done;   // where a sound is -> what the backup calls it (empty: missing)
    bool recordChanged = false;
    const auto store = [&](const juce::File& source) -> bool {   // false stops the backup
        const auto from = source.getFullPathName();
        if (done.count(from) != 0) return true;
        auto& name = done[from];
        const juce::int64 size = source.getSize(), modified = source.getLastModificationTime().toMilliseconds();
        if (const auto known = record->media.find(from); known != record->media.end() && source.existsAsFile() && known->second.size == size && known->second.modified == modified
            && detail::isOurMedia(known->second.name) && media.getChildFile(known->second.name).getSize() == size && media.getChildFile(known->second.name).existsAsFile()) {
            name = known->second.name;
            return true;
        }
        const auto part = media.getChildFile(juce::Uuid().toString() + detail::partSuffix);
        juce::String key;
        const auto copied = source.existsAsFile() ? detail::copyTo(source, part, key, cancelled) : detail::Copy::unreadable;
        if (copied != detail::Copy::done) part.deleteFile();
        if (copied == detail::Copy::cancelled) { result.cancelled = true; return false; }
        if (copied == detail::Copy::failed) { result.error = "Could not copy " + source.getFileName() + " to " + media.getFullPathName() + ". Is the drive full?"; return false; }
        if (copied == detail::Copy::unreadable) { result.missing.add(from); return true; }
        // The same content is kept once, whatever its file is called. A match is compared byte by byte.
        for (const auto& same : media.findChildFiles(juce::File::findFiles, false, key + "_*"))
            if (detail::sameBytes(same, part)) { name = same.getFileName(); break; }
        if (name.isNotEmpty()) part.deleteFile();
        else {
            const auto legal = juce::File::createLegalFileName(source.getFileNameWithoutExtension()).substring(0, 80) + source.getFileExtension();
            auto target = media.getChildFile(key + "_" + legal);
            for (int n = 2; target.exists() && n < 1000; ++n) target = media.getChildFile(key + "_" + juce::String(n) + " " + legal);
            if (target.exists() || !part.moveFileTo(target)) { part.deleteFile(); result.error = "Could not write to " + media.getFullPathName(); return false; }
            name = target.getFileName();
            ++result.copied;
        }
        record->media[from] = {size, modified, name};
        recordChanged = true;
        return true;
    };
    const bool stored = forEachProjectFile(data, [&](juce::String& path) {
        if (path.isEmpty()) return true;
        const auto source = resolveProjectAudio(project, path);
        if (source == juce::File{}) { result.error = "The project names a sound in a place that is not valid: " + path; return false; }
        if (!store(source)) return false;
        const auto& name = done[source.getFullPathName()];
        path = name.isNotEmpty() ? juce::String(detail::mediaName) + "/" + name : source.getFullPathName();
        return true;
    });
    if (recordChanged && !detail::writeRecord(folder, *record) && result.error.isEmpty()) return fail("Could not write to " + folder.getFullPathName());
    if (!stored) return result;
    if (cancelled && cancelled()) { result.cancelled = true; return result; }

    const auto name = project.getFileNameWithoutExtension();
    const auto before = backupsIn(folder, name);
    auto stamp = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S");
    // Within one second the newest so far has the highest number; one freed by pruning must not be used again. When the
    // clock was put back (summer time, another time zone) this one follows the newest too, or it would be the first to go.
    int n = 1;
    if (!before.empty()) if (const auto newest = detail::orderOf(name, before.front()); newest.substring(0, 19) >= stamp) { stamp = newest.substring(0, 19); n = newest.substring(20).getIntValue() + 1; }
    stamp = name + " " + stamp;
    const auto target = folder.getChildFile(n == 1 ? stamp + ".alienstudio" : stamp + " (" + juce::String(n) + ").alienstudio");
    SessionProjectData written;
    if (target.exists() || !writeSessionProjectFile(target, data, false, written, error)) return fail("Could not write the backup: " + error);
    if (!before.empty() && before.front().loadFileAsString() == target.loadFileAsString()) {   // nothing changed since
        target.deleteFile();
        result.file = before.front();
        return result;
    }
    result.file = target;
    auto kept = backupsIn(folder, name);
    if (static_cast<int>(kept.size()) > std::max(1, keep)) {
        for (std::size_t i = static_cast<std::size_t>(std::max(1, keep)); i < kept.size(); ++i) kept[i].deleteFile();
        removeUnusedMedia(folder, backupsIn(folder, name));   // one that could not be deleted still counts
    }
    return result;
}
} // namespace alien::project_backup
