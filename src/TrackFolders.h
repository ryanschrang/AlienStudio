#pragma once
// PARITY-32 part 3: collapsible track folders. A folder names a set of tracks by
// stable TrackId (never by slot), so moving or deleting other tracks cannot
// change which tracks it holds. A collapsed folder hides every member except its
// first, which stays in the arrangement as the folder's visible row.
// Message-thread only; nothing here is touched by the audio callback.
#include "TrackRegistry.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace alien {

inline constexpr std::size_t maxTrackFolders = 64;
inline constexpr std::size_t maxFolderNameLength = 64;

struct TrackFolder {
    std::uint32_t id{};                // nonzero, unique within a project
    std::string name;
    bool collapsed{};
    std::vector<TrackId> members;      // in arrangement order; members.front() is the visible row

    // REQ-07: a parameter turned by hand on one member's plugin is set on the same plugin of the others.
    bool linkParameters{};
    bool operator==(const TrackFolder&) const = default;
};

class TrackFolders {
public:
    const std::vector<TrackFolder>& all() const noexcept { return folders; }
    bool empty() const noexcept { return folders.empty(); }

    const TrackFolder* find(std::uint32_t id) const noexcept {
        for (const auto& f : folders) if (f.id == id) return &f;
        return nullptr;
    }
    const TrackFolder* folderOf(TrackId track) const noexcept {
        for (const auto& f : folders)
            if (std::find(f.members.begin(), f.members.end(), track) != f.members.end()) return &f;
        return nullptr;
    }

    // Returns the new folder's id, or 0 when refused: no members, a member already
    // in a folder, a repeated or empty member, or the folder limit reached.
    std::uint32_t create(std::string name, std::vector<TrackId> members) {
        if (folders.size() >= maxTrackFolders || members.empty() || nextId == 0) return 0;
        for (std::size_t i = 0; i < members.size(); ++i) {
            if (!members[i] || folderOf(members[i])) return 0;
            for (std::size_t j = 0; j < i; ++j) if (members[j] == members[i]) return 0;
        }
        if (name.size() > maxFolderNameLength) name.resize(maxFolderNameLength);
        const auto id = nextId++;
        folders.push_back({id, std::move(name), false, std::move(members)});
        return id;
    }
    bool remove(std::uint32_t id) {
        const auto before = folders.size();
        std::erase_if(folders, [&](const TrackFolder& f) { return f.id == id; });
        return folders.size() != before;
    }
    bool rename(std::uint32_t id, std::string name) {
        auto* f = mutableFind(id);
        if (!f) return false;
        if (name.size() > maxFolderNameLength) name.resize(maxFolderNameLength);
        f->name = std::move(name);
        return true;
    }
    bool setCollapsed(std::uint32_t id, bool collapsed) {
        auto* f = mutableFind(id);
        if (!f) return false;
        f->collapsed = collapsed;
        return true;
    }
    bool setLinkParameters(std::uint32_t id, bool link) {
        auto* f = mutableFind(id);
        if (!f) return false;
        f->linkParameters = link;
        return true;
    }
    bool toggle(std::uint32_t id) {
        auto* f = mutableFind(id);
        if (!f) return false;
        f->collapsed = !f->collapsed;
        return true;
    }
    // Put a track at the end of an existing folder; refused if it is already in one.
    bool addMember(std::uint32_t id, TrackId track) {
        auto* f = mutableFind(id);
        if (!f || !track || folderOf(track)) return false;
        f->members.push_back(track);
        return true;
    }
    // Take one track out of its folder; a folder left empty goes with it.
    bool removeTrack(TrackId track) {
        for (auto& f : folders) {
            const auto at = std::find(f.members.begin(), f.members.end(), track);
            if (at == f.members.end()) continue;
            f.members.erase(at);
            std::erase_if(folders, [](const TrackFolder& g) { return g.members.empty(); });
            return true;
        }
        return false;
    }

    // True when the track's row is hidden by a collapsed folder.
    bool hidden(TrackId track) const noexcept {
        const auto* f = folderOf(track);
        return f && f->collapsed && f->members.front() != track;
    }

    // Drop members the project no longer has (after a track is deleted) and any
    // folder left empty. `exists` decides whether a TrackId is still live.
    template <typename Exists>
    bool prune(Exists&& exists) {
        bool changed = false;
        for (auto& f : folders) {
            const auto before = f.members.size();
            std::erase_if(f.members, [&](TrackId id) { return !exists(id); });
            changed = changed || f.members.size() != before;
        }
        const auto before = folders.size();
        std::erase_if(folders, [](const TrackFolder& f) { return f.members.empty(); });
        return changed || folders.size() != before;
    }

    bool valid() const noexcept {
        if (folders.size() > maxTrackFolders) return false;
        std::vector<TrackId> seen;
        for (std::size_t i = 0; i < folders.size(); ++i) {
            const auto& f = folders[i];
            if (f.id == 0 || f.id >= nextId || f.members.empty() || f.name.size() > maxFolderNameLength) return false;
            for (std::size_t j = 0; j < i; ++j) if (folders[j].id == f.id) return false;
            for (auto id : f.members) {
                if (!id || std::find(seen.begin(), seen.end(), id) != seen.end()) return false;
                seen.push_back(id);
            }
        }
        return true;
    }

    std::uint32_t nextFolderId() const noexcept { return nextId; }
    // Rebuild from saved state; refuses (and keeps the current state) if invalid.
    bool restore(std::vector<TrackFolder> saved, std::uint32_t next) {
        TrackFolders candidate;
        candidate.folders = std::move(saved);
        candidate.nextId = next;
        if (next == 0 || !candidate.valid()) return false;
        *this = std::move(candidate);
        return true;
    }
    bool operator==(const TrackFolders&) const = default;

private:
    TrackFolder* mutableFind(std::uint32_t id) noexcept {
        for (auto& f : folders) if (f.id == id) return &f;
        return nullptr;
    }
    std::vector<TrackFolder> folders;
    std::uint32_t nextId{1};
};

} // namespace alien
