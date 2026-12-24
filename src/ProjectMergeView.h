#pragma once
// PARITY-42: the Merge window. Choose the version both copies started from and the other copy; the changes are merged
// with the open project on a worker thread, everything both sides changed differently is listed with a choice of mine or
// theirs, and Save merged project writes a new project file. None of the three inputs is changed.
#include "ProjectMergeFiles.h"
#include "StudioTheme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>

namespace alien {

class ProjectMergeView final : public juce::Component {
public:
    // One row for each conflict: what it is, and which side's value to keep.
    struct ConflictRows final : juce::Component {
        explicit ConflictRows(const std::vector<project_merge::Conflict>& list) {
            for (const auto& c : list) {
                auto label = std::make_unique<juce::Label>(juce::String{}, c.label);
                label->setTooltip(c.label);
                auto choice = std::make_unique<juce::ComboBox>("Keep for " + c.label);
                choice->addItem("Mine: " + c.mine, 1);
                choice->addItem("Theirs: " + c.theirs, 2);
                choice->setSelectedId(1, juce::dontSendNotification);
                choice->onChange = [this] { if (changed) changed(); };
                choice->setTooltip("Mine: " + c.mine + "\nTheirs: " + c.theirs);
                addAndMakeVisible(*label); addAndMakeVisible(*choice);
                ids.push_back(c.id); labels.push_back(std::move(label)); boxes.push_back(std::move(choice));
            }
        }
        project_merge::Choices choices() const {
            project_merge::Choices out;
            for (std::size_t i = 0; i < ids.size(); ++i) if (boxes[i]->getSelectedId() == 2) out.insert(ids[i]);
            return out;
        }
        void setAll(bool theirs) {
            for (auto& box : boxes) box->setSelectedId(theirs ? 2 : 1, juce::dontSendNotification);
            if (changed) changed();
        }
        int heightNeeded() const { return static_cast<int>(ids.size()) * rowHeight; }
        void resized() override {
            for (std::size_t i = 0; i < boxes.size(); ++i) {
                auto row = getLocalBounds().withTrimmedTop(static_cast<int>(i) * rowHeight).removeFromTop(rowHeight).reduced(2);
                labels[i]->setBounds(row.removeFromLeft(row.getWidth() / 2));
                boxes[i]->setBounds(row);
            }
        }
        static constexpr int rowHeight = 30;
        std::function<void()> changed;   // a choice was made
        std::vector<juce::String> ids;
        std::vector<std::unique_ptr<juce::Label>> labels;
        std::vector<std::unique_ptr<juce::ComboBox>> boxes;
    };

    // `openProject` answers the open project as saved text and its file; empty text while it cannot be read.
    explicit ProjectMergeView(std::function<project_merge::Side()> openProject) : project(std::move(openProject)) {
        help.setText("Combine the open project with a copy somebody else changed. Your changes and theirs are both kept; "
                     "where both changed the same thing, you choose. The result is a new project file.", juce::dontSendNotification);
        help.setJustificationType(juce::Justification::topLeft);
        baseName.setText("Not chosen", juce::dontSendNotification);
        otherName.setText("Not chosen", juce::dontSendNotification);
        chooseBase.setTooltip("The project as it was before either of you changed it, such as one saved by Keep version history");
        chooseOther.setTooltip("The project file you got back");
        chooseBase.onClick = [this] { choose(true); };
        chooseOther.onClick = [this] { choose(false); };
        allMine.onClick = [this] { if (rows != nullptr) rows->setAll(false); };
        allTheirs.onClick = [this] { if (rows != nullptr) rows->setAll(true); };
        save.onClick = [this] { chooseTarget(); };
        viewport.setScrollBarsShown(true, false);
        missing.setMultiLine(true, false);
        missing.setReadOnly(true);
        missing.setTitle("Files that cannot be found");
        for (auto* c : std::initializer_list<juce::Component*>{&help, &chooseBase, &baseName, &chooseOther, &otherName, &viewport, &status, &allMine, &allTheirs, &save})
            addAndMakeVisible(c);
        status.setJustificationType(juce::Justification::topLeft);
        addChildComponent(missingTitle); addChildComponent(missing);
        missingTitle.setText("Files that cannot be found", juce::dontSendNotification);
        enable();
        setSize(760, 480);
    }
    ~ProjectMergeView() override { pool.removeAllJobs(true, 60000); }

    void setBase(const juce::File& file) { baseFile = file; baseName.setText(file.getFullPathName(), juce::dontSendNotification); check(); }
    void setOther(const juce::File& file) { otherFile = file; otherName.setText(file.getFullPathName(), juce::dontSendNotification); check(); }

    // Writes the merge with the choices now shown. The open project may have moved on since it was read: it is then read
    // again first, and the choices still stand if both sides changed the same things as before. Otherwise nothing is
    // written and the new choices are shown.
    void saveTo(juce::File target) {
        if (working || prepared == nullptr) return;
        if (target.getFileExtension().isEmpty()) target = target.withFileExtension("alienstudio");
        const auto mine = project();
        if (mine.text.isEmpty()) { status.setText(waitText, juce::dontSendNotification); return; }
        const bool moved = mine.text != openText;
        openText = mine.text;
        const auto choices = rows != nullptr ? rows->choices() : project_merge::Choices{};
        const auto shown = rows != nullptr ? rows->ids : std::vector<juce::String>{};
        run("Saving...", [input = prepared, choices, shown, target, moved, mine, first = baseFile, other = otherFile](Outcome& out) {
            auto from = input;
            if (moved) {
                compare(mine, first, other, out);
                if (out.prepared == nullptr) return;
                std::vector<juce::String> now;
                for (const auto& c : out.conflicts) now.push_back(c.id);
                if (now != shown) {
                    out.message = "The open project changed, so it was merged again. Look at the choices and save once more.";
                    return;
                }
                from = out.prepared;
                out.keepChoices = true;
            }
            const auto merged = project_merge::merge(*from, choices);
            out.missing = merged.ok ? project_merge::missingFiles(*from, merged.project) : juce::StringArray{};
            out.listed = true;
            int copied = 0;
            if (!merged.ok) out.message = merged.error;
            else if (project_merge::write(*from, merged.project, target, copied, out.message))
                out.message = "Saved " + target.getFileName() + (copied > 0 ? " with " + juce::String(copied) + (copied == 1 ? " audio file" : " audio files") + " from the other copy" : juce::String{})
                            + ". Open it with File > Open to hear it. The project you have open is unchanged."
                            + (out.missing.isEmpty() ? juce::String{} : juce::String(" Some of its files cannot be found."));
        });
    }

    bool busy() const noexcept { return working || listedRequest != request; }
    juce::String missingText() const { return missing.getText(); }
    bool canSave() const { return save.isEnabled(); }
    juce::String statusText() const { return status.getText(); }
    ConflictRows* conflictRows() const noexcept { return rows; }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }
    void resized() override {
        auto area = getLocalBounds().reduced(14);
        help.setBounds(area.removeFromTop(42));
        for (auto [button, name] : {std::pair{&chooseBase, &baseName}, std::pair{&chooseOther, &otherName}}) {
            auto row = area.removeFromTop(30);
            button->setBounds(row.removeFromLeft(220));
            row.removeFromLeft(8);
            name->setBounds(row);
            area.removeFromTop(6);
        }
        auto buttons = area.removeFromBottom(30);
        save.setBounds(buttons.removeFromRight(190));
        allMine.setBounds(buttons.removeFromLeft(110));
        buttons.removeFromLeft(8);
        allTheirs.setBounds(buttons.removeFromLeft(110));
        area.removeFromBottom(8);
        status.setBounds(area.removeFromTop(46));
        area.removeFromTop(4);
        if (missing.isVisible()) {
            missing.setBounds(area.removeFromBottom(80));
            missingTitle.setBounds(area.removeFromBottom(22));
        }
        viewport.setBounds(area);
        layoutRows();
    }

private:
    struct Outcome {
        juce::String message;
        std::shared_ptr<const project_merge::Prepared> prepared;   // set by a check that worked
        std::vector<project_merge::Conflict> conflicts;
        bool checked{};
        bool listed{};        // `missing` is for the choices now shown
        bool keepChoices{};   // the same conflicts as shown, so the rows stay
        juce::StringArray missing;   // files the merge as chosen names that cannot be found
    };

    void layoutRows() {
        if (rows != nullptr) rows->setSize(std::max(0, viewport.getWidth() - viewport.getScrollBarThickness()), rows->heightNeeded());
    }
    void enable() {
        chooseBase.setEnabled(!working);
        chooseOther.setEnabled(!working);
        viewport.setEnabled(!working);   // the choices being saved stay as they are
        save.setEnabled(!working && prepared != nullptr);
        const bool some = !working && rows != nullptr && !rows->ids.empty();
        allMine.setEnabled(some); allTheirs.setEnabled(some);
    }
    void run(const juce::String& doing, std::function<void(Outcome&)> work) {
        working = true;
        status.setText(doing, juce::dontSendNotification);
        enable();
        pool.addJob([work = std::move(work), safe = juce::Component::SafePointer<ProjectMergeView>(this)] {
            auto out = std::make_shared<Outcome>();
            work(*out);
            juce::MessageManager::callAsync([safe, out] { if (safe) safe->finish(*out); });
        });
    }
    void finish(const Outcome& out) {
        working = false;
        if (out.checked) {
            prepared = out.prepared;
            if (!out.keepChoices) { viewport.setViewedComponent(nullptr); rows = nullptr; }
            if (prepared != nullptr && !out.keepChoices) {
                rows = new ConflictRows(out.conflicts);
                rows->changed = [this] { listMissing(); };
                viewport.setViewedComponent(rows, true);
                layoutRows();
            }
        }
        if (out.checked || out.listed) {
            listedRequest = ++request;   // an older list still on its way is out of date
            showMissing(out.missing);
        }
        status.setText(out.message, juce::dontSendNotification);
        enable();
    }
    void showMissing(const juce::StringArray& files) {
        missing.setText(files.joinIntoString("\n"), false);
        missing.setVisible(!files.isEmpty());
        missingTitle.setVisible(!files.isEmpty());
        resized();
    }
    // A choice changed, so the merge may point at other files. Only the last request's answer is shown.
    void listMissing() {
        if (prepared == nullptr) return;
        pool.addJob([input = prepared, choices = rows->choices(), number = ++request,
                     safe = juce::Component::SafePointer<ProjectMergeView>(this)] {
            const auto merged = project_merge::merge(*input, choices);
            const auto files = merged.ok ? project_merge::missingFiles(*input, merged.project) : juce::StringArray{};
            juce::MessageManager::callAsync([safe, files, number] {
                if (!safe || number != safe->request) return;
                safe->listedRequest = number;
                safe->showMissing(files);
            });
        });
    }
    static constexpr const char* waitText = "Wait for the project operation or recording to finish, then try again.";
    void check() {
        if (working || baseFile == juce::File{} || otherFile == juce::File{}) return;
        const auto mine = project();
        if (mine.text.isEmpty()) { finish({waitText, {}, {}, true}); return; }
        openText = mine.text;
        run("Comparing the three projects...", [mine, first = baseFile, other = otherFile](Outcome& out) { compare(mine, first, other, out); });
    }
    static void compare(const project_merge::Side& mine, const juce::File& first, const juce::File& other, Outcome& out) {
        out.checked = true;
        project_merge::Side base, theirs;
        auto ready = std::make_shared<project_merge::Prepared>();
        if (!project_merge::readSide(first, "The version you both started from", base, out.message)
            || !project_merge::readSide(other, "The other copy", theirs, out.message)
            || !project_merge::prepare(base, mine, theirs, *ready, out.message)) return;
        auto merged = project_merge::merge(*ready);
        // Choosing sides can also solve a merge that does not fit as it stands, so its conflicts are still shown.
        if (!merged.ok && merged.conflicts.empty()) { out.message = merged.error; return; }
        if (merged.ok) out.missing = project_merge::missingFiles(*ready, merged.project);
        out.prepared = std::move(ready);
        out.conflicts = std::move(merged.conflicts);
        const auto count = static_cast<int>(out.conflicts.size());
        out.message = !merged.ok ? merged.error + " Try other choices below."
            : count == 0 ? juce::String("Nothing was changed on both sides. Save the merged project.")
            : juce::String(count) + (count == 1 ? " thing was" : " things were") + " changed on both sides. Choose which to keep, then save.";
    }
    void choose(bool base) {
        if (working) return;
        chooser = std::make_unique<juce::FileChooser>(base ? "Choose the version you both started from" : "Choose the other person's copy",
                                                      project().file.getParentDirectory(), "*.alienstudio");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [safe = juce::Component::SafePointer<ProjectMergeView>(this), base](const juce::FileChooser& dialog) {
                const auto file = dialog.getResult();
                if (!safe || file == juce::File{}) return;
                if (base) safe->setBase(file); else safe->setOther(file);
            });
    }
    void chooseTarget() {
        if (working || prepared == nullptr) return;
        const auto open = project().file;
        const auto start = open == juce::File{} ? otherFile : open;
        chooser = std::make_unique<juce::FileChooser>("Save the merged project",
            start.getSiblingFile(start.getFileNameWithoutExtension() + " merged.alienstudio"), "*.alienstudio");
        chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe = juce::Component::SafePointer<ProjectMergeView>(this)](const juce::FileChooser& dialog) {
                if (safe && dialog.getResult() != juce::File{}) safe->saveTo(dialog.getResult());
            });
    }

    std::function<project_merge::Side()> project;
    juce::File baseFile, otherFile;
    juce::String openText;   // the open project as last merged
    std::shared_ptr<const project_merge::Prepared> prepared;
    bool working{};
    int request{}, listedRequest{};   // lists of missing files asked for and shown
    juce::Label help, baseName, otherName, status, missingTitle;
    juce::TextEditor missing;
    juce::TextButton chooseBase{"Version you both started from..."}, chooseOther{"The other copy..."}, allMine{"Keep all mine"}, allTheirs{"Use all theirs"}, save{"Save merged project..."};
    juce::Viewport viewport;
    ConflictRows* rows{};   // owned by the viewport
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ThreadPool pool{1};
};

} // namespace alien
