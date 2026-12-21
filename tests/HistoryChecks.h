#pragma once
#include "DocumentHistory.h"
#include "HistoryPanel.h"

// REQ-26: the undo history branches, can be searched and holds named snapshots.
static void historyChecks() {
    using alien::DocumentHistory;
    auto doc = alien::ProjectDocument::createDefault();
    DocumentHistory history;
    DocumentHistory::Step step;
    history.reset(doc);
    const auto edit = [&](double bpm, const char* label) { doc.bpm = bpm; history.record(doc, label); };
    const auto nodeOf = [&](const juce::String& label) {
        for (const auto& row : history.rows()) if (row.label == label || row.name == label) return row.node;
        return std::uint64_t{0};
    };
    edit(100, "first");
    edit(110, "second");
    require(history.undo(step) != nullptr, "back to first");
    edit(120, "other");
    require(history.rows().size() == 4, "editing after Undo keeps the old branch");
    const auto* state = history.jumpTo(nodeOf("second"), step);
    require(state != nullptr && state->bpm == 110.0 && step.label == "second", "and it can be jumped to");
    require(history.undo(step)->bpm == 100.0 && history.redo(step)->bpm == 110.0, "Undo and Redo follow the branch you are on");
    require(history.jumpTo(9999, step) == nullptr, "an unknown state is refused");

    history.nameCurrent("Verse done");
    for (int i = 0; i < static_cast<int>(DocumentHistory::limit) + 20; ++i) edit(130 + i % 50, ("step " + std::to_string(i)).c_str());
    require(history.size() <= DocumentHistory::limit + 1, "the history stays bounded");
    require(nodeOf("other") == 0, "old unnamed states go first");
    const auto* kept = history.jumpTo(nodeOf("Verse done"), step);
    require(kept != nullptr && kept->bpm == 110.0, "a named snapshot is kept");
    require(history.canRedo(), "with the way forward again");
    int seen = 0;
    history.forEachDocument([&](const alien::ProjectDocument&) { ++seen; });
    require(seen == static_cast<int>(history.size()), "every branch is visited for its media");

    edit(300, "after the snapshot");
    require(history.undo(step) != nullptr, "step back");
    edit(301, "a new way");
    history.dropSideBranches();
    require(nodeOf("after the snapshot") == 0 && nodeOf("Verse done") != 0, "dropping branches keeps the path and the snapshots");

    alien::HistoryPanel panel;
    std::uint64_t jumped = 0;
    juce::String named;
    panel.rows = [&] { return history.rows(); };
    panel.jump = [&](std::uint64_t node) { jumped = node; };
    panel.name = [&](const juce::String& text) { named = text; };
    panel.refresh();
    require(panel.getNumRows() == static_cast<int>(history.size()), "the panel lists every state");
    panel.search("verse");
    require(panel.getNumRows() == 1 && panel.rowText(0).contains("Verse done"), "and searches names and labels");
    panel.open(0);
    require(jumped == nodeOf("Verse done"), "opening a row jumps to it");
    panel.nameEditor().setText("Chorus");
    panel.nameButton().onClick();
    require(named == "Chorus", "the current state can be named");
    std::puts("PASS: the undo history branches, searches and keeps named snapshots");
}
