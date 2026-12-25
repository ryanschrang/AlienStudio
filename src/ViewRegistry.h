#pragma once
#include <array>
#include <deque>
#include <string>
#include <string_view>

// The main window's workspace views, named by a stable id instead of by tab position.
// The id is what callers show, test and save; where a view sits among the tabs is only
// the order it was registered in, so a view can be added or moved without renumbering.
namespace alien::views {

using Id = std::string_view;   // empty: no view

inline constexpr Id steps{"steps"}, pianoRoll{"pianoRoll"}, session{"session"}, mixer{"mixer"}, drums{"drums"},
                    song{"song"}, audioLab{"audioLab"}, plugins{"plugins"}, rack{"rack"};

// The tab numbers views had before they had ids. Only for reading settings that hold a number.
inline constexpr std::array<Id, 9> legacyTabOrder{steps, pianoRoll, session, mixer, drums, song, audioLab, plugins, rack};
constexpr Id idForLegacyIndex(int index) noexcept {
    return index >= 0 && index < static_cast<int>(legacyTabOrder.size()) ? legacyTabOrder[static_cast<std::size_t>(index)] : Id{};
}

// Each view is registered once with its id, the name shown for it and its component.
// Registration order is display order. Entries never move, so an Id or Entry stays valid.
template <typename View>
class Registry {
public:
    struct Entry {
        std::string id, name;
        View* view{};
    };

    // False, changing nothing, for an empty id or one already registered.
    bool add(Id id, std::string name, View& view) {
        if (id.empty() || contains(id)) return false;
        entries.push_back({std::string(id), std::move(name), &view});
        return true;
    }

    int size() const noexcept { return static_cast<int>(entries.size()); }
    bool contains(Id id) const noexcept { return indexOf(id) >= 0; }

    // The view's place in display order, or -1 for an id that is not registered.
    int indexOf(Id id) const noexcept {
        for (std::size_t i = 0; i < entries.size(); ++i)
            if (entries[i].id == id) return static_cast<int>(i);
        return -1;
    }
    // The id at a place in display order, or the empty id outside it.
    Id idAt(int index) const noexcept {
        return index >= 0 && index < size() ? Id{entries[static_cast<std::size_t>(index)].id} : Id{};
    }
    const Entry* find(Id id) const noexcept {
        const int index = indexOf(id);
        return index >= 0 ? &entries[static_cast<std::size_t>(index)] : nullptr;
    }
    View* view(Id id) const noexcept {
        const auto* entry = find(id);
        return entry != nullptr ? entry->view : nullptr;
    }

    auto begin() const noexcept { return entries.begin(); }
    auto end() const noexcept { return entries.end(); }

private:
    std::deque<Entry> entries;
};

} // namespace alien::views
