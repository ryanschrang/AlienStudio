#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

// UISCALE-07: what changed in the project, told to the views that show it.
//
// ProjectController publishes a ChangeSet after every finished edit, undo, redo and project load. A view
// registers a ProjectChangeListener and refreshes only for the kinds it shows, instead of the main window
// rebuilding every view after any edit.
//
// Message thread only. Nothing here is read or written by the audio thread, and a listener must not be
// added, removed or told from any other thread.
namespace alien {

enum class Change : std::uint32_t {
    tracks        = 1u << 0,    // Session tracks added, removed, reordered, renamed, recoloured; folders, playlists
    scenes        = 1u << 1,    // scenes added, removed, reordered, renamed; their follow actions
    clips         = 1u << 2,    // which cell holds which clip; a clip's audio, launch and follow settings, links
    notes         = 1u << 3,    // the notes inside a clip
    mixer         = 1u << 4,    // levels, pans, mutes, solos, sends, routing; returns, buses, VCAs, the master
    devices       = 1u << 5,    // instruments, sounds, plug-in racks, macros, drum pads, MIDI effects
    tempo         = 1u << 6,    // the project tempo
    settings      = 1u << 7,    // project settings: recording, sync, key and tuning, export, mastering, launch timing, controller mappings
    song          = 1u << 8,    // the Song timeline: placements, regions, automation, tempo and meter maps
    rack          = 1u << 9,    // the Channel Rack: channels, patterns, which pattern is selected
    steps         = 1u << 10,   // the 16-step sequence
    selection     = 1u << 11,   // the selected track or scene
    restored      = 1u << 12,   // the document was put back whole (undo, redo, revert): controls re-read their values
    projectLoaded = 1u << 13,   // another project replaced this one (new, open, recover)
};

class ChangeSet {
public:
    constexpr ChangeSet() noexcept = default;
    constexpr ChangeSet(Change kind) noexcept : bits(static_cast<std::uint32_t>(kind)) {}

    // Every kind a document can change in, without the two that say how it changed.
    static constexpr ChangeSet content() noexcept { return fromBits((1u << 12) - 1u); }
    // Undo, redo or revert with nothing known about what differs.
    static constexpr ChangeSet restoredEverything() noexcept { return content() | Change::restored; }
    // A whole project was loaded: every kind.
    static constexpr ChangeSet everything() noexcept { return fromBits((1u << 14) - 1u); }

    constexpr bool empty() const noexcept { return bits == 0; }
    constexpr bool has(Change kind) const noexcept { return (bits & static_cast<std::uint32_t>(kind)) != 0; }
    constexpr bool any(ChangeSet of) const noexcept { return (bits & of.bits) != 0; }
    constexpr std::uint32_t mask() const noexcept { return bits; }

    constexpr ChangeSet operator|(ChangeSet other) const noexcept { return fromBits(bits | other.bits); }
    constexpr ChangeSet& operator|=(ChangeSet other) noexcept { bits |= other.bits; return *this; }
    constexpr bool operator==(const ChangeSet&) const noexcept = default;

private:
    static constexpr ChangeSet fromBits(std::uint32_t value) noexcept { ChangeSet set; set.bits = value; return set; }
    std::uint32_t bits{};
};

constexpr ChangeSet operator|(Change a, Change b) noexcept { return ChangeSet(a) | ChangeSet(b); }
constexpr ChangeSet operator|(Change a, ChangeSet b) noexcept { return ChangeSet(a) | b; }

class ProjectChangeListener {
public:
    virtual ~ProjectChangeListener() = default;
    virtual void projectChanged(ChangeSet changes) = 0;
};

// The listener list and the pending set. publish() tells the listeners at once, unless a Hold is open: then the
// kinds collect and go out as one notification when the last Hold closes, so an edit made of several steps
// refreshes each view once.
class ProjectChanges {
public:
    void add(ProjectChangeListener* listener) {
        if (listener != nullptr && std::find(listeners.begin(), listeners.end(), listener) == listeners.end())
            listeners.push_back(listener);
    }
    void remove(ProjectChangeListener* listener) {
        // A listener removed while a notification is going round is skipped by deliver(): the slot is cleared,
        // never erased, while a delivery is running.
        const auto found = std::find(listeners.begin(), listeners.end(), listener);
        if (found == listeners.end()) return;
        if (delivering > 0) *found = nullptr;
        else listeners.erase(found);
    }
    int listenerCount() const noexcept {
        return static_cast<int>(std::count_if(listeners.begin(), listeners.end(), [](auto* l) { return l != nullptr; }));
    }

    void publish(ChangeSet changes) {
        if (changes.empty()) return;
        pending |= changes;
        if (holds == 0) deliver();
    }
    bool held() const noexcept { return holds > 0; }
    ChangeSet waiting() const noexcept { return pending; }

    class Hold {
    public:
        explicit Hold(ProjectChanges& owner) noexcept : changes(owner) { ++changes.holds; }
        ~Hold() { if (--changes.holds == 0) changes.deliver(); }
        Hold(const Hold&) = delete;
        Hold& operator=(const Hold&) = delete;
    private:
        ProjectChanges& changes;
    };

private:
    void deliver() {
        // A listener may publish again while it is being told (its refresh ran a command): that set goes round
        // after this one, to every listener, rather than inside it.
        if (delivering > 0) return;
        while (!pending.empty()) {
            const auto changes = pending;
            pending = {};
            ++delivering;
            for (std::size_t i = 0; i < listeners.size(); ++i)   // by index: a listener may add another
                if (auto* listener = listeners[i]) listener->projectChanged(changes);
            --delivering;
            std::erase(listeners, nullptr);
        }
    }

    std::vector<ProjectChangeListener*> listeners;
    ChangeSet pending;
    int holds{};
    int delivering{};
};

} // namespace alien
