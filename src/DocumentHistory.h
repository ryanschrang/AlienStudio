#pragma once
#include "ProjectDocument.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <set>
#include <cstdint>
#include <vector>

// Project-wide undo/redo. Every committed edit stores a complete snapshot of
// the ProjectDocument. Snapshots share their (immutable) clip contents, so a
// snapshot costs roughly the size of the track/scene/clip tables, not the
// notes or audio. Message thread only.
//
// REQ-26: the states form a tree. Editing after an Undo starts a new branch and keeps the old one; any state can be
// jumped to, and a named one (a snapshot) is never pruned before the unnamed ones. It lasts for the session.
namespace alien {

class DocumentHistory {
public:
    static constexpr std::size_t limit = 200;
    // Rapid repeats of the same continuous edit (mouse wheel on a fader,
    // typing a value) merge into one undo step within this window.
    static constexpr juce::uint32 coalesceMilliseconds = 1500;

    struct Step {
        juce::String label;
        int focusTrack{-1}, focusScene{-1}; // Clip to show when this step is undone/redone.
        int undoTrack{-1}, undoScene{-1}; // Optional different focus when undoing creation/copy.
    };

    static constexpr int maxNamed = 100;

    // One state, for a history list. Rows are in the order the states were made.
    struct Row {
        std::uint64_t node{};
        juce::String label, name;
        bool current{};
        bool side{};   // not on the way back from the current state: another branch
    };

    void reset(const ProjectDocument& document) {
        entries.clear();
        entries.push_back({document, {}, {}, nextId++, 0, nextNode++, 0, 0, {}});
        position = 0;
    }

    // Record the document as it is after an edit. A continuous gesture supplies
    // a unique key so its updates merge even after a pause. Other edits or an
    // undo still break adjacency; a later gesture must use a new key.
    void record(const ProjectDocument& after, const juce::String& label, int focusTrack = -1, int focusScene = -1,
                const juce::String& coalesceKey = {}, bool continuous = false, int undoTrack = -1, int undoScene = -1) {
        if (entries.empty()) { reset(after); return; }
        // Nothing actually changed (e.g. a click that did not move a control).
        if (sameContent(entries[position].document, after)) return;
        const auto now = juce::Time::getMillisecondCounter();
        auto& top = entries[position];
        if (coalesceKey.isNotEmpty() && top.parent != 0 && top.redoChild == 0 && top.name.isEmpty()
            && top.coalesceKey == coalesceKey && (continuous || now - top.time < coalesceMilliseconds)) {
            top.document = after;
            if(undoTrack>=0) {top.step.focusTrack=focusTrack;top.step.focusScene=focusScene;}
            top.time = now;
            top.id = nextId++;
            return;
        }
        const auto node = nextNode++;
        const auto parent = top.node;
        top.redoChild = node;
        entries.push_back({after, {label, focusTrack, focusScene, undoTrack, undoScene}, coalesceKey, nextId++, now, node, parent, 0, {}});
        position = entries.size() - 1;
        if (entries.size() > limit + 1) prune();
    }

    // Media relocation is storage metadata, not an undoable edit. Apply it to
    // every state without changing their content identities.
    template<class Fn> void relocateMedia(Fn&& relocate) {
        for (auto& entry : entries) relocate(entry.document);
    }

    // The state the history stands on: what the document was after the last recorded edit, undo or redo.
    // Invalid after the next record(), undo(), redo() or jumpTo().
    const ProjectDocument* current() const noexcept { return entries.empty() ? nullptr : &entries[position].document; }

    bool canUndo() const noexcept { return !entries.empty() && indexOf(entries[position].parent) >= 0; }
    bool canRedo() const noexcept { return !entries.empty() && indexOf(entries[position].redoChild) >= 0; }
    juce::String undoLabel() const { return canUndo() ? entries[position].step.label : juce::String{}; }
    juce::String redoLabel() const {
        return canRedo() ? entries[static_cast<std::size_t>(indexOf(entries[position].redoChild))].step.label : juce::String{};
    }

    // Move back one step. Returns the document to restore and the step undone.
    const ProjectDocument* undo(Step& undone) {
        if (!canUndo()) return nullptr;
        undone = entries[position].step;
        if(undone.undoTrack>=0)undone.focusTrack=undone.undoTrack;
        if(undone.undoScene>=0)undone.focusScene=undone.undoScene;
        const auto from = entries[position].node;
        position = static_cast<std::size_t>(indexOf(entries[position].parent));
        entries[position].redoChild = from;
        return &entries[position].document;
    }

    const ProjectDocument* redo(Step& redone) {
        if (!canRedo()) return nullptr;
        position = static_cast<std::size_t>(indexOf(entries[position].redoChild));
        redone = entries[position].step;
        return &entries[position].document;
    }

    // Go to any state, on any branch. Undo then walks back from it.
    const ProjectDocument* jumpTo(std::uint64_t node, Step& step) {
        const int found = indexOf(node);
        if (found < 0 || static_cast<std::size_t>(found) == position) return nullptr;
        position = static_cast<std::size_t>(found);
        for (int child = found, parent = indexOf(entries[position].parent); parent >= 0;
             child = parent, parent = indexOf(entries[static_cast<std::size_t>(parent)].parent))
            entries[static_cast<std::size_t>(parent)].redoChild = entries[static_cast<std::size_t>(child)].node;
        step = entries[position].step;
        return &entries[position].document;
    }

    // Name the current state (a snapshot), or clear its name. False when there are already `maxNamed`.
    bool nameCurrent(const juce::String& name) {
        if (entries.empty()) return false;
        auto& entry = entries[position];
        if (name.trim().isNotEmpty() && entry.name.isEmpty()
            && std::count_if(entries.begin(), entries.end(), [](const Entry& e) { return e.name.isNotEmpty(); }) >= maxNamed)
            return false;
        entry.name = name.trim();
        return true;
    }

    std::vector<Row> rows() const {
        std::vector<bool> path(entries.size());
        for (int i = entries.empty() ? -1 : static_cast<int>(position); i >= 0; i = indexOf(entries[static_cast<std::size_t>(i)].parent))
            path[static_cast<std::size_t>(i)] = true;
        std::vector<Row> out;
        for (std::size_t i = 0; i < entries.size(); ++i)
            out.push_back({entries[i].node, entries[i].step.label, entries[i].name, i == position, !path[i]});
        return out;
    }

    // Forget the unnamed states that Undo and Redo do not reach from here (old branches), so what only they keep
    // alive can be freed.
    void dropSideBranches() {
        if (entries.empty()) return;
        std::set<std::uint64_t> keep;
        for (int i = static_cast<int>(position); i >= 0; i = indexOf(entries[static_cast<std::size_t>(i)].parent))
            keep.insert(entries[static_cast<std::size_t>(i)].node);
        for (int i = indexOf(entries[position].redoChild); i >= 0; i = indexOf(entries[static_cast<std::size_t>(i)].redoChild))
            keep.insert(entries[static_cast<std::size_t>(i)].node);
        for (std::size_t i = entries.size(); i-- > 0;)
            if (entries[i].name.isEmpty() && keep.count(entries[i].node) == 0) remove(i);
    }

    // Every state the history can return to, the current one included (oldest first).
    template<class Fn> void forEachDocument(Fn&& visit) const {
        for (const auto& entry : entries) visit(entry.document);
    }

    void breakCoalescing() { if (!entries.empty()) entries[position].coalesceKey.clear(); }

    // Identifies the current state; equal ids mean identical documents.
    std::uint64_t currentId() const noexcept { return entries.empty() ? 0 : entries[position].id; }
    std::size_t size() const noexcept { return entries.size(); }

private:
    struct Entry {
        ProjectDocument document;
        Step step;
        juce::String coalesceKey;
        std::uint64_t id{};        // of the content: changes when a gesture merges into it
        juce::uint32 time{};
        std::uint64_t node{};      // of the state in the tree
        std::uint64_t parent{};    // 0: a first state
        std::uint64_t redoChild{}; // where Redo goes
        juce::String name;         // a snapshot's name
    };

    int indexOf(std::uint64_t node) const noexcept {
        if (node == 0) return -1;
        for (std::size_t i = 0; i < entries.size(); ++i) if (entries[i].node == node) return static_cast<int>(i);
        return -1;
    }

    // Drop one state: the oldest unnamed one off the current branch, else the oldest unnamed one behind it, else the
    // oldest of all. What followed it now follows what came before it.
    void prune() {
        std::vector<bool> path(entries.size());
        for (int i = static_cast<int>(position); i >= 0; i = indexOf(entries[static_cast<std::size_t>(i)].parent))
            path[static_cast<std::size_t>(i)] = true;
        std::size_t victim = entries.size();
        for (std::size_t i = 0; i < entries.size() && victim == entries.size(); ++i)
            if (!path[i] && entries[i].name.isEmpty()) victim = i;
        for (std::size_t i = 0; i < entries.size() && victim == entries.size(); ++i)
            if (i != position && entries[i].name.isEmpty()) victim = i;
        if (victim == entries.size()) victim = position == 0 ? 1 : 0;
        remove(victim);
    }

    void remove(std::size_t victim) {
        const auto gone = entries[victim].node, before = entries[victim].parent, onward = entries[victim].redoChild;
        for (auto& entry : entries) {
            if (entry.parent == gone) entry.parent = before;
            if (entry.redoChild == gone) entry.redoChild = onward;
        }
        entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(victim));
        if (position > victim) --position;
    }

    std::vector<Entry> entries;
    std::size_t position{};
    std::uint64_t nextId{1}, nextNode{1};
};

} // namespace alien
