#pragma once
// PLUGMAN-01: the Plugin Library, shown in the Plugins panel.
//
// Top to bottom: search and filters; the folders that are searched (standard folders and the user's own);
// one list of every plugin file with its state; the scanner's explanation of the selected one; and what can
// be done to it. It only shows and asks: every action is a callback the main window carries out, and no
// plugin is ever loaded here.
#include "PluginLibrary.h"
#include "PluginVersions.h"
#include "StudioWidgets.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

namespace alien {

class PluginLibraryView final : public juce::Component, private juce::ListBoxModel {
public:
    PluginLibraryView() {
        setName("Plugin library");
        addAndMakeVisible(search); search.setName("Library search"); search.setTitle("Search the plugin library");
        search.setTextToShowWhenEmpty("Search by name, maker, format, folder or state", ui::colours::textFaint);
        search.onTextChange = [this] { rebuild(); };
        addAndMakeVisible(stateFilter); stateFilter.setName("Library state filter"); stateFilter.setTitle("Show all plugins or only those needing attention");
        stateFilter.addItem("All", 1); stateFilter.addItem("OK", 2); stateFilter.addItem("Needs attention", 3); stateFilter.addItem("Blocked", 4); stateFilter.addItem("Missing", 5);
        stateFilter.setSelectedId(1, juce::dontSendNotification); stateFilter.onChange = [this] { rebuild(); };
        addAndMakeVisible(kindFilter); kindFilter.setName("Library kind filter"); kindFilter.setTitle("Show all plugins, instruments or effects");
        kindFilter.addItem("Any kind", 1); kindFilter.addItem("Instruments", 2); kindFilter.addItem("Effects", 3);
        kindFilter.setSelectedId(1, juce::dontSendNotification); kindFilter.onChange = [this] { rebuild(); };
        addAndMakeVisible(sortBy); sortBy.setName("Library sort"); sortBy.setTitle("Sort the plugin library");
        sortBy.addItem("Sort: name", 1); sortBy.addItem("Sort: maker", 2); sortBy.addItem("Sort: folder", 3); sortBy.addItem("Sort: state", 4);
        sortBy.setSelectedId(1, juce::dontSendNotification); sortBy.onChange = [this] { rebuild(); };

        addAndMakeVisible(foldersTitle); foldersTitle.setText("Plugin folders", juce::dontSendNotification); foldersTitle.setFont(ui::font(11.0f, true));
        foldersTitle.setColour(juce::Label::textColourId, ui::colours::textFaint);
        addAndMakeVisible(standardToggle); standardToggle.setButtonText("Standard plugin folders"); standardToggle.setName("Include standard folders");
        standardToggle.setTooltip("Also search the folders plugins install to by default.");
        standardToggle.onClick = [this] { if (onSetIncludeStandard) onSetIncludeStandard(standardToggle.getToggleState()); };
        addAndMakeVisible(folderList); folderList.setName("Plugin folders"); folderList.setTitle("Folders searched for plugins");
        folderModel.owner = this;
        folderList.setModel(&folderModel); folderList.setRowHeight(24); folderList.setColour(juce::ListBox::backgroundColourId, ui::colours::inset);
        addAndMakeVisible(addFolder); addFolder.setButtonText("Add folder..."); addFolder.setName("Add plugin folder");
        addFolder.setTooltip("Remember a folder to search for plugins, including its subfolders. It is searched at startup and by Scan all.");
        addFolder.onClick = [this] { if (onAddFolder) onAddFolder(); };
        addAndMakeVisible(removeFolder); removeFolder.setButtonText("Remove folder"); removeFolder.setName("Remove plugin folder");
        removeFolder.setTooltip("Stop searching the selected folder. Plugins already found there stay in the list until their files are gone.");
        removeFolder.onClick = [this] { if (const auto* f = selectedFolder(); f != nullptr && onRemoveFolder) onRemoveFolder(f->path); };
        addAndMakeVisible(scanFolders); scanFolders.setButtonText("Scan folders now"); scanFolders.setName("Scan plugin folders");
        scanFolders.setTooltip("Search every folder in this list for new and updated plugins. Files that have not changed are not loaded again.");
        scanFolders.onClick = [this] { if (onScanFolders) onScanFolders(); };

        addAndMakeVisible(list); list.setName("Plugin library list"); list.setTitle("Plugins"); list.setModel(this); list.setRowHeight(34);
        list.setColour(juce::ListBox::backgroundColourId, ui::colours::inset);
        addAndMakeVisible(empty); empty.setText("No plugins match", juce::dontSendNotification); empty.setInterceptsMouseClicks(false, false);
        addAndMakeVisible(details); details.setName("Plugin details"); details.setFont(ui::font(11.0f)); details.setMinimumHorizontalScale(1.0f);
        details.setColour(juce::Label::textColourId, ui::colours::textFaint);
        addAndMakeVisible(projectNote); projectNote.setName("Project plugins missing"); projectNote.setFont(ui::font(11.0f));
        projectNote.setColour(juce::Label::textColourId, ui::colours::mute);

        const auto action = [this](juce::TextButton& b, const char* text, const char* tip, std::function<void(const plugin_library::Row&)> run) {
            addAndMakeVisible(b); b.setButtonText(text); b.setName(text); b.setTooltip(tip);
            b.onClick = [this, run = std::move(run)] { if (const auto* r = selected()) run(*r); };
        };
        action(reveal, "Show in folder", "Open the folder holding the selected plugin file.", [this](const auto& r) { if (onReveal) onReveal(r.path); });
        action(rescan, "Rescan", "Load the selected plugin file again in a separate process and update what is known about it.", [this](const auto& r) { if (onRescan) onRescan(r.path); });
        action(allow, "Allow", "Let a plugin that crashed while it was hosted load again. If it crashes again it is blocked again.", [this](const auto& r) { if (onAllow) onAllow(r.path); });
        action(copyPath, "Copy path", "Copy the selected plugin file's location.", [](const auto& r) { juce::SystemClipboard::copyTextToClipboard(r.path); });
        action(forget, "Remove from list", "Take the selected plugin out of the list. It comes back if a scan finds the file again.", [this](const auto& r) { if (onRemoveEntry) onRemoveEntry(r.path); });
        rebuild();
    }
    ~PluginLibraryView() override { list.setModel(nullptr); folderList.setModel(nullptr); }

    // What the main window carries out. Paths are full file or folder paths.
    std::function<void()> onAddFolder, onScanFolders;
    std::function<void(const juce::String&)> onRemoveFolder, onReveal, onRescan, onAllow, onRemoveEntry;
    std::function<void(const juce::String&, bool)> onSetFolderEnabled;
    std::function<void(bool)> onSetIncludeStandard;
    std::function<void()> onSelectionChanged;

    // Message thread: the current rows, folders and project report.
    void setData(std::vector<plugin_library::Row> newRows, std::vector<PluginLibrarySettings::Folder> newFolders, bool includeStandard,
                 std::vector<plugin_library::ProjectPlugin> missingFromProject, std::vector<plugin_versions::Change> versionChanges = {}) {
        projectVersions = std::move(versionChanges);
        const auto kept = selected() != nullptr ? selected()->path : juce::String();
        rows = std::move(newRows);
        folders = std::move(newFolders);
        projectMissing = std::move(missingFromProject);
        standardToggle.setToggleState(includeStandard, juce::dontSendNotification);
        folderList.updateContent(); folderList.repaint();
        rebuild(kept);
    }
    const plugin_library::Row* selected() const {
        const int row = list.getSelectedRow();
        return row >= 0 && row < static_cast<int>(matches.size()) ? &rows[static_cast<std::size_t>(matches[static_cast<std::size_t>(row)])] : nullptr;
    }
    int resultCount() const noexcept { return static_cast<int>(matches.size()); }
    const plugin_library::Row& result(int i) const { return rows[static_cast<std::size_t>(matches[static_cast<std::size_t>(i)])]; }
    int folderCount() const noexcept { return static_cast<int>(folders.size()); }
    int projectMissingCount() const noexcept { return static_cast<int>(projectMissing.size()); }
    // TextEditor posts its change message asynchronously, so a typed query rebuilds here, at once (as the plugin browser does).
    void setQuery(const juce::String& text) { search.setText(text, false); rebuild(); }
    void setStateFilter(plugin_library::StateFilter f) { stateFilter.setSelectedId(static_cast<int>(f) + 1, juce::sendNotificationSync); }
    bool select(const juce::String& path) {
        for (std::size_t i = 0; i < matches.size(); ++i)
            if (juce::File(rows[static_cast<std::size_t>(matches[i])].path) == juce::File(path)) { list.selectRow(static_cast<int>(i)); return true; }
        return false;
    }
    void focusSearch() { search.grabKeyboardFocus(); }
    // Which of the action buttons can be used on the selected plugin (what the buttons' enabled state shows).
    bool canReveal() const { return reveal.isEnabled(); }
    bool canRescan() const { return rescan.isEnabled(); }
    bool canAllow() const { return allow.isEnabled(); }
    juce::String detailsText() const { return details.getText(); }
    juce::String projectText() const { return projectNote.getText(); }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }
    void resized() override {
        auto r = getLocalBounds();
        auto top = r.removeFromTop(26);
        sortBy.setBounds(top.removeFromRight(110)); top.removeFromRight(6);
        kindFilter.setBounds(top.removeFromRight(110)); top.removeFromRight(6);
        stateFilter.setBounds(top.removeFromRight(130)); top.removeFromRight(6);
        search.setBounds(top);
        r.removeFromTop(8);
        auto head = r.removeFromTop(20);
        standardToggle.setBounds(head.removeFromRight(190));
        foldersTitle.setBounds(head);
        auto block = r.removeFromTop(juce::jlimit(48, 120, 24 * juce::jmax(2, juce::jmin(5, folderCount() + 1))));
        auto side = block.removeFromRight(130); block.removeFromRight(6);
        folderList.setBounds(block);
        addFolder.setBounds(side.removeFromTop(26)); side.removeFromTop(4);
        removeFolder.setBounds(side.removeFromTop(26)); side.removeFromTop(4);
        scanFolders.setBounds(side.removeFromTop(26));
        r.removeFromTop(8);
        auto bottom = r.removeFromBottom(30);
        r.removeFromBottom(4);
        projectNote.setBounds(r.removeFromBottom(18));
        details.setBounds(r.removeFromBottom(34));
        r.removeFromBottom(4);
        int x = 0;
        for (auto* b : {&reveal, &rescan, &allow, &copyPath, &forget}) {
            const int w = b == &forget ? 130 : 110;
            b->setBounds(bottom.getX() + x, bottom.getY(), w, bottom.getHeight()); x += w + 8;
        }
        list.setBounds(r); empty.setBounds(r.reduced(8));
    }

private:
    struct FolderModel final : juce::ListBoxModel {
        PluginLibraryView* owner{};
        int getNumRows() override { return owner->folderCount(); }
        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override {
            if (row < 0 || row >= owner->folderCount()) return;
            const auto& f = owner->folders[static_cast<std::size_t>(row)];
            if (selected) g.fillAll(ui::colours::accent.withAlpha(.2f));
            const bool reachable = juce::File(f.path).isDirectory();
            auto area = juce::Rectangle<int>(0, 0, width, height).reduced(8, 2);
            auto box = area.removeFromLeft(16).withSizeKeepingCentre(12, 12); area.removeFromLeft(6);
            g.setColour(ui::colours::textFaint); g.drawRect(box, 1);
            if (f.enabled) { g.setColour(ui::colours::accent); g.fillRect(box.reduced(3)); }
            auto badge = area.removeFromRight(70);
            if (!reachable) { g.setColour(ui::colours::mute); g.setFont(ui::font(9.5f, true)); g.drawText("NOT FOUND", badge, juce::Justification::centredRight); }
            g.setColour(f.enabled ? ui::colours::text : ui::colours::textFaint); g.setFont(ui::font(11.5f));
            g.drawText(f.path, area, juce::Justification::centredLeft, true);
        }
        juce::String getNameForRow(int row) override {
            if (row < 0 || row >= owner->folderCount()) return {};
            const auto& f = owner->folders[static_cast<std::size_t>(row)];
            return f.path + (f.enabled ? ", searched" : ", not searched");
        }
        void listBoxItemClicked(int row, const juce::MouseEvent& e) override {
            if (row < 0 || row >= owner->folderCount() || e.x > 30 || !owner->onSetFolderEnabled) return;   // the box at the left toggles
            const auto& f = owner->folders[static_cast<std::size_t>(row)];
            owner->onSetFolderEnabled(f.path, !f.enabled);
        }
        void returnKeyPressed(int row) override {
            if (row < 0 || row >= owner->folderCount() || !owner->onSetFolderEnabled) return;
            const auto& f = owner->folders[static_cast<std::size_t>(row)];
            owner->onSetFolderEnabled(f.path, !f.enabled);
        }
    };
    const PluginLibrarySettings::Folder* selectedFolder() const {
        const int row = folderList.getSelectedRow();
        return row >= 0 && row < folderCount() ? &folders[static_cast<std::size_t>(row)] : nullptr;
    }
    void rebuild(const juce::String& keepPath = {}) {
        const auto previous = keepPath.isNotEmpty() ? keepPath : selected() != nullptr ? selected()->path : juce::String();
        plugin_library::Query q;
        q.text = search.getText();
        q.state = static_cast<plugin_library::StateFilter>(stateFilter.getSelectedId() - 1);
        q.kind = static_cast<plugin_library::KindFilter>(kindFilter.getSelectedId() - 1);
        q.sort = static_cast<plugin_library::SortKey>(sortBy.getSelectedId() - 1);
        matches = plugin_library::select(rows, q);
        list.updateContent();
        int row = -1;
        for (std::size_t i = 0; i < matches.size(); ++i) if (previous.isNotEmpty() && juce::File(rows[static_cast<std::size_t>(matches[i])].path) == juce::File(previous)) row = static_cast<int>(i);
        if (matches.empty()) list.deselectAllRows(); else list.selectRow(row >= 0 ? row : 0);
        empty.setVisible(matches.empty());
        empty.setText(rows.empty() ? "No plugins yet. Add a folder or use Scan plugins." : "No plugins match", juce::dontSendNotification);
        juce::StringArray notes;
        if (!projectMissing.empty()) {
            juce::StringArray names; for (const auto& p : projectMissing) names.add(p.name);
            notes.add("This project uses " + juce::String(static_cast<int>(projectMissing.size())) + " plugin(s) the library cannot find: " + names.joinIntoString(", ")
                      + ". Add the folder they were installed in.");
        }
        if (!projectVersions.empty()) {   // REQ-31; one line, so the whole list is in the tip too
            juce::StringArray changed; for (const auto& c : projectVersions) changed.add(plugin_versions::describe(c));
            notes.add(plugin_versions::summary(projectVersions) + ": " + changed.joinIntoString("; ") + ".");
        }
        projectNote.setText(notes.joinIntoString(" "), juce::dontSendNotification);
        projectNote.setTooltip(notes.joinIntoString("\n"));
        updateActions();
        resized(); repaint();
    }
    void updateActions() {
        const auto* r = selected();
        const bool file = r != nullptr && r->path.isNotEmpty() && juce::File::isAbsolutePath(r->path);
        reveal.setEnabled(file && (juce::File(r->path).exists() || juce::File(r->path).getParentDirectory().isDirectory()));
        rescan.setEnabled(file && juce::File(r->path).exists());
        allow.setEnabled(r != nullptr && r->state == plugin_library::State::blocked);
        copyPath.setEnabled(file);
        forget.setEnabled(r != nullptr);
        if (r == nullptr) { details.setText({}, juce::dontSendNotification); }
        else {
            auto text = r->name + "  -  " + plugin_library::stateLabel(r->state) + "  -  " + r->path;
            if (const auto note = r->detail.isNotEmpty() ? r->detail : plugin_library::adviceFor(r->state); note.isNotEmpty()) text += "\n" + note;
            details.setText(text, juce::dontSendNotification);
        }
        if (onSelectionChanged) onSelectionChanged();
    }
    int getNumRows() override { return resultCount(); }
    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool isSelected) override {
        if (row < 0 || row >= resultCount()) return;
        const auto& e = result(row);
        if (isSelected) g.fillAll(ui::colours::accent.withAlpha(.2f));
        auto area = juce::Rectangle<int>(0, 0, width, height).reduced(8, 3);
        auto badge = area.removeFromRight(96);
        g.setColour(e.state == plugin_library::State::ok ? (e.instrument ? ui::colours::accent : ui::colours::solo) : ui::colours::mute);
        g.setFont(ui::font(9.5f, true));
        g.drawText(e.state == plugin_library::State::ok ? juce::String(e.choice == 0 ? "PLUGIN" : e.instrument ? "INSTRUMENT" : "FX") : juce::String(plugin_library::stateLabel(e.state)),
                   badge, juce::Justification::centredRight);
        g.setColour(e.state == plugin_library::State::ok ? ui::colours::text : ui::colours::textFaint);
        g.setFont(ui::font(12.0f));
        g.drawText(e.name, area.removeFromTop(area.getHeight() / 2 + 2), juce::Justification::centredLeft, true);
        juce::StringArray bits;
        for (const auto& part : {e.maker, e.format, e.folder}) if (part.isNotEmpty()) bits.add(part);
        g.setColour(ui::colours::textFaint); g.setFont(ui::font(10.5f));
        g.drawText(bits.joinIntoString("  -  "), area, juce::Justification::centredLeft, true);
    }
    juce::String getNameForRow(int row) override {
        if (row < 0 || row >= resultCount()) return {};
        const auto& e = result(row);
        return e.name + ", " + plugin_library::stateLabel(e.state) + (e.maker.isNotEmpty() ? ", " + e.maker : juce::String());
    }
    void selectedRowsChanged(int) override { updateActions(); }

    juce::TextEditor search;
    juce::ComboBox stateFilter, kindFilter, sortBy;
    juce::Label foldersTitle, empty, details, projectNote;
    juce::ToggleButton standardToggle;
    juce::ListBox folderList, list;
    juce::TextButton addFolder, removeFolder, scanFolders, reveal, rescan, allow, copyPath, forget;
    FolderModel folderModel;
    std::vector<plugin_library::Row> rows;
    std::vector<int> matches;
    std::vector<PluginLibrarySettings::Folder> folders;
    std::vector<plugin_library::ProjectPlugin> projectMissing;
    std::vector<plugin_versions::Change> projectVersions;   // REQ-31
};

} // namespace alien
