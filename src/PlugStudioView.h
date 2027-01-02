#pragma once
#include "PlugStudioModel.h"
#include "PlugStudioPatch.h"
#include "StudioTheme.h"
#include "UiDialogs.h"
#include <functional>
#include <memory>

// REQ-21 slice 1: the Plug Studio window. Left: Alien Studio's stock tools (searchable; double-click appends). Middle: the
// canvas, the device as a left-to-right list of blocks, each with bypass, a dry/wet mix, move left and right and remove.
// Right: the face, with the device's name, colour and eight macros (each pointed at block parameters). Bottom: New, Open
// from the library, Save, Undo, Manage (rename or delete a saved device), and Insert into the rack the Plugins page shows. Edits are undone in here until Save; after
// Save the project's Undo stack is untouched until Insert, which is one project Undo step. It arranges stock processors
// only. Tools are dragged onto the canvas and blocks are dragged to reorder them. Audition plays the shown track through
// the device without changing the project; edits are heard as they are made. EXT-01: "Wiring" swaps the list for a patch
// view (PlugStudioPatch.h), where the blocks can be wired in any order that does not loop.
namespace alien {

class PlugStudioView final : public juce::Component, public juce::DragAndDropContainer, private juce::ListBoxModel, private juce::Timer {
public:
    // `insertInto` puts the device on the shown rack and says what happened (empty on nothing to say).
    explicit PlugStudioView(std::function<juce::String(const user_device::Device&)> insertInto, std::function<juce::File()> folder = {})
        : insertCallback(std::move(insertInto)), folderCallback(std::move(folder)) {
        searchBox.setTextToShowWhenEmpty("Search stock tools", ui::colours::textFaint);
        searchBox.onTextChange = [this] { refilter(); };
        tools.setModel(this);
        tools.setRowHeight(24);
        tools.setTitle("Stock tools");
        nameBox.setTextToShowWhenEmpty("Device name", ui::colours::textFaint);
        nameBox.setTitle("Device name");
        nameBox.onTextChange = [this] { if (!refreshing) { model.setName(nameBox.getText()); refreshStatus(); } };
        for (int c = 0; c < colourCount; ++c) {
            auto& b = colourButtons[static_cast<std::size_t>(c)];
            b.setButtonText({});
            b.setColour(juce::TextButton::buttonColourId, juce::Colour(colours[c]));
            b.setTooltip("Device colour");
            b.onClick = [this, c] { model.setColour(colours[c]); refresh(); };
            addAndMakeVisible(b);
        }
        for (int m = 0; m < rackMacroCount; ++m) {
            auto& row = macroRows[static_cast<std::size_t>(m)];
            row.name.setTextToShowWhenEmpty("Macro " + juce::String(m + 1), ui::colours::textFaint);
            row.name.setTitle("Macro " + juce::String(m + 1) + " name");
            row.name.onTextChange = [this, m] { if (!refreshing) model.setMacroName(m, macroRows[static_cast<std::size_t>(m)].name.getText()); };
            row.map.setButtonText("Map...");
            row.map.onClick = [this, m] { showMapMenu(m); };
            row.value.setRange(0.0, 1.0, 0.001);
            row.value.setSliderStyle(juce::Slider::LinearHorizontal);
            row.value.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            row.value.setTitle("Macro " + juce::String(m + 1) + " value");
            row.value.onValueChange = [this, m] { if (!refreshing) model.setMacroValue(m, static_cast<float>(macroRows[static_cast<std::size_t>(m)].value.getValue())); followAudition(); };
            for (auto* c : std::array<juce::Component*, 3>{&row.name, &row.map, &row.value}) addAndMakeVisible(c);
        }
        buttons = {&newButton, &openButton, &saveButton, &undoButton, &insertButton, &auditionButton, &manageButton, &insertBlocksButton};
        manageButton.setButtonText("Manage...");
        manageButton.setTooltip("Rename or delete a saved device");
        manageButton.onClick = [this] { showManageMenu(); };
        auditionButton.setButtonText("Audition");
        auditionButton.setTooltip("Play the track shown in the Plugins workspace through this device. The project does not change.");
        auditionButton.onClick = [this] { if (auditioning) stopAudition(); else startAudition(); };
        auditionButton.setEnabled(false);
        canvas.onDrop = [this](const juce::String& what, int place) { dropped(what, place); };
        newButton.setButtonText("New"); openButton.setButtonText("Open..."); saveButton.setButtonText("Save");
        undoButton.setButtonText("Undo"); insertButton.setButtonText("Insert");
        newButton.onClick = [this] { model.clear(); refresh(); setStatus("Started an empty device."); };
        openButton.onClick = [this] { showLibrary(); };
        saveButton.onClick = [this] { save(); };
        undoButton.onClick = [this] { if (model.undo()) refresh(); };
        insertButton.onClick = [this] {
            const auto why = model.saveProblem();
            if (why.isNotEmpty() && model.device().rack.effects.empty()) { setStatus(why); return; }
            if (const auto problem = user_device::problem(model.device()); problem.isNotEmpty()) { setStatus(problem); return; }
            setStatus(insertCallback ? insertCallback(model.device()) : juce::String{});
        };
        insertButton.setTooltip("Add the device to the rack as one slot, with its macros as the slot's knobs");
        insertBlocksButton.setButtonText("Insert blocks");
        insertBlocksButton.setTooltip("Add each tool to the rack as an effect of its own");
        insertBlocksButton.onClick = [this] {
            if (const auto problem = user_device::problem(model.device()); problem.isNotEmpty()) { setStatus(problem); return; }
            setStatus(insertBlocksCallback ? insertBlocksCallback(model.device()) : juce::String{});
        };
        blocksViewport.setViewedComponent(&canvas, false);
        blocksViewport.setScrollBarsShown(true, false);
        for (auto* c : std::array<juce::Component*, 8>{&searchBox, &tools, &blocksViewport, &nameBox, &status, &blocksTitle, &toolsTitle, &faceTitle}) addAndMakeVisible(c);
        for (auto* b : buttons) addAndMakeVisible(b);
        for (auto* l : {&status, &blocksTitle, &toolsTitle, &faceTitle}) l->setColour(juce::Label::textColourId, ui::colours::text);
        toolsTitle.setText("Stock tools", juce::dontSendNotification);
        blocksTitle.setText("Canvas", juce::dontSendNotification);
        faceTitle.setText("Face", juce::dontSendNotification);
        wiringButton.setButtonText("Wiring");
        wiringButton.setClickingTogglesState(true);
        wiringButton.setTooltip("Show the blocks as boxes and choose what feeds what");
        wiringButton.onClick = [this] { showWiring(wiringButton.getToggleState()); };
        chainButton.setButtonText("Back to chain");
        chainButton.setTooltip("Drop the wiring: the blocks run one after another, as listed");
        chainButton.onClick = [this] { if (model.backToChain()) { refresh(); setStatus("The blocks run in a chain again. Undo brings the wiring back."); } };
        levelSlider.setRange(0.0, stock::wiring::maxLevel, 0.001);
        levelSlider.setSliderStyle(juce::Slider::LinearHorizontal);
        levelSlider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        levelSlider.setDoubleClickReturnValue(true, 1.0);
        levelSlider.setTitle("Wire level");
        levelSlider.onValueChange = [this] {
            const auto wire = patch.picked();
            if (refreshing || !wire || !model.setLevel(wire->first, wire->second, static_cast<float>(levelSlider.getValue()))) return;
            showPatch();
            refreshStatus();
        };
        levelLabel.setColour(juce::Label::textColourId, ui::colours::textDim);
        patch.onConnect = [this](int from, int to) { connect(from, to); };
        patch.onDisconnect = [this](int from, int to) { if (model.disconnect(from, to)) refresh(); };
        patch.onMenu = [this](int node, juce::Component& anchor) { showNodeMenu(node, anchor); };
        patch.onSelect = [this] { showPickedWire(); };
        addAndMakeVisible(wiringButton);
        for (auto* c : std::array<juce::Component*, 3>{&chainButton, &levelLabel, &levelSlider}) addChildComponent(c);
        refilter();
        refresh();
        setSize(1100, 560);   // room for In, two tools deep and Out in the wiring view
    }
    ~PlugStudioView() override { stopAudition(); }

    // REQ-21: hears the device on a track. `play` starts it, or follows an edit, and answers why it cannot (empty when it
    // plays). It is also asked a few times a second while it plays, so it can end one whose track has gone.
    struct Audition {
        std::function<juce::String(const user_device::Device&, bool starting)> play;
        std::function<void()> stop;
    };
    // "Insert blocks": the device's tools as effects of their own.
    void setInsertBlocks(std::function<juce::String(const user_device::Device&)> insert) { insertBlocksCallback = std::move(insert); }
    void setAudition(Audition hooks) { audition = std::move(hooks); refreshStatus(); }
    bool isAuditioning() const noexcept { return auditioning; }
    void stopAudition() {
        if (!auditioning) return;
        auditioning = false;
        stopTimer();
        auditionButton.setButtonText("Audition");
        if (audition.stop) audition.stop();
        setStatus("Audition stopped.");
    }
    // What is dragged: "tool:" and its place in stock::catalog, or "block:" and its place on the canvas. `place` is the gap
    // it is dropped in: 0 before the first block.
    void dropped(const juce::String& what, int place) {
        const int index = what.fromFirstOccurrenceOf(":", false, false).getIntValue();
        if (what.startsWith("tool:")) {
            if (!model.addTool(index, place)) { setStatus("That tool cannot go in a user device, or the canvas is full."); return; }
        } else if (!what.startsWith("block:") || !model.move(index, place > index ? place - 1 : place)) return;
        refresh();
    }

    // Opens a chain already built (Save rack as user device).
    void startFrom(user_device::Device device) { model.startFrom(std::move(device)); refresh(); }
    plug_studio::Model& studio() noexcept { return model; }
    // EXT-01: the patch view, and whether it is the one shown.
    PlugStudioPatch& wiring() noexcept { return patch; }
    void showWiring(bool on) {
        wiringButton.setToggleState(on, juce::dontSendNotification);
        if (wiringShown == on) return;
        wiringShown = on;
        wiringButton.setButtonText(on ? "Blocks" : "Wiring");   // the button names the view it goes to
        blocksViewport.setViewedComponent(on ? static_cast<juce::Component*>(&patch) : &canvas, false);
        blocksViewport.setScrollBarsShown(true, on);
        refresh();
        resized();
    }
    // Tests replace these: the pop-up, the name prompt, and how a deleted device's file goes (to the recycle bin).
    std::function<void(juce::PopupMenu, std::function<void(int)>)> menuLauncher;
    std::function<void(const juce::String& title, const juce::String& initial, std::function<void(const juce::String&)>)> textPrompt;
    std::function<bool(const juce::File&)> discardFile = [](const juce::File& file) { return file.moveToTrash(); };
    void setStatus(const juce::String& text) { status.setText(text, juce::dontSendNotification); }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }
    void resized() override {
        auto area = getLocalBounds().reduced(8);
        auto bottom = area.removeFromBottom(30);
        status.setBounds(area.removeFromBottom(22));
        for (auto* b : buttons) b->setBounds(bottom.removeFromLeft(90).reduced(2));
        auto left = area.removeFromLeft(220);
        toolsTitle.setBounds(left.removeFromTop(22));
        searchBox.setBounds(left.removeFromTop(26).reduced(0, 1));
        tools.setBounds(left);
        auto right = area.removeFromRight(300);
        faceTitle.setBounds(right.removeFromTop(22));
        nameBox.setBounds(right.removeFromTop(26).reduced(0, 1));
        auto swatches = right.removeFromTop(28);
        for (auto& b : colourButtons) b.setBounds(swatches.removeFromLeft(34).reduced(2));
        for (auto& row : macroRows) {
            auto r = right.removeFromTop(30).reduced(0, 2);
            row.map.setBounds(r.removeFromRight(60));
            row.name.setBounds(r.removeFromLeft(110));
            row.value.setBounds(r);
        }
        auto header = area.removeFromTop(22);
        wiringButton.setBounds(header.removeFromRight(88).reduced(8, 0));
        blocksTitle.setBounds(header.withTrimmedLeft(8));
        if (wiringShown) {
            auto wire = area.removeFromBottom(28).reduced(8, 2);
            chainButton.setBounds(wire.removeFromLeft(104));
            levelLabel.setBounds(wire.removeFromLeft(170).withTrimmedLeft(8));
            levelSlider.setBounds(wire);
        }
        blocksViewport.setBounds(area.withTrimmedLeft(8).withTrimmedRight(8));
        layoutCanvas();
    }

private:
    static constexpr int colourCount = 6;
    static constexpr juce::uint32 colours[colourCount] = {0xff4aa3df, 0xff5fbf7f, 0xffe0b04a, 0xffd9695f, 0xffa77bd6, 0xff8a9199};
    static constexpr int rowHeight = 34;
#if JUCE_WINDOWS
    static constexpr const char* trashName = "Recycle Bin";
#else
    static constexpr const char* trashName = "Trash";
#endif

    // Under the blocks; shows the gap a dragged tool or block would go in.
    struct Canvas final : juce::Component, juce::DragAndDropTarget {
        std::function<void(const juce::String&, int)> onDrop;
        int blocks{}, gap{-1};
        int gapAt(int y) const { return juce::jlimit(0, blocks, (y + rowHeight / 2) / rowHeight); }
        static bool ours(const juce::var& what) { return what.toString().startsWith("tool:") || what.toString().startsWith("block:"); }
        bool isInterestedInDragSource(const SourceDetails& drag) override { return ours(drag.description); }
        void itemDragMove(const SourceDetails& drag) override { const int now = gapAt(drag.localPosition.y); if (now != gap) { gap = now; repaint(); } }
        void itemDragExit(const SourceDetails&) override { gap = -1; repaint(); }
        void itemDropped(const SourceDetails& drag) override {
            const auto what = drag.description.toString();
            const int place = gapAt(drag.localPosition.y);
            gap = -1; repaint();
            // Later: the drop rebuilds the rows, and one of them may be what is being dragged.
            juce::Component::SafePointer<Canvas> safe(this);
            juce::MessageManager::callAsync([safe, what, place] { if (safe != nullptr && safe->onDrop) safe->onDrop(what, place); });
        }
        void paintOverChildren(juce::Graphics& g) override {
            if (gap < 0) return;
            g.setColour(ui::colours::accent);
            g.fillRect(0, juce::jlimit(0, std::max(0, getHeight() - 3), gap * rowHeight - 2), getWidth(), 3);
        }
    };
    struct BlockRow final : juce::Component {
        int place{};
        void mouseDrag(const juce::MouseEvent& e) override {
            if (e.getDistanceFromDragStart() < 6) return;
            if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this); container && !container->isDragAndDropActive())
                container->startDragging("block:" + juce::String(place), this);
        }
        juce::Label name; juce::ToggleButton bypass{"Off"}; juce::Slider mix; juce::TextButton edit{"Edit"}, left{"<"}, right{">"}, remove{"x"};
        // Click a block, then Delete or Backspace takes it off the canvas.
        void mouseDown(const juce::MouseEvent&) override { grabKeyboardFocus(); }
        bool keyPressed(const juce::KeyPress& key) override {
            if (key != juce::KeyPress::deleteKey && key != juce::KeyPress::backspaceKey) return false;
            remove.triggerClick();   // it runs after this key has been handled: it deletes this row
            return true;
        }
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override { repaint(); }
        BlockRow() {
            setWantsKeyboardFocus(true);
            mix.setRange(0.0, 1.0, 0.01); mix.setSliderStyle(juce::Slider::LinearHorizontal); mix.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
            mix.setTitle("Dry/wet mix"); edit.setTitle("Edit this tool's settings"); left.setTitle("Move earlier"); right.setTitle("Move later"); remove.setTitle("Remove");
            name.setColour(juce::Label::textColourId, ui::colours::text);
            name.setInterceptsMouseClicks(false, false);   // the name is where a block is dragged by
            for (auto* c : std::array<juce::Component*, 7>{&name, &bypass, &mix, &edit, &left, &right, &remove}) addAndMakeVisible(c);
        }
        void resized() override {
            auto r = getLocalBounds().reduced(2);
            remove.setBounds(r.removeFromRight(28)); right.setBounds(r.removeFromRight(28)); left.setBounds(r.removeFromRight(28));
            edit.setBounds(r.removeFromRight(46)); bypass.setBounds(r.removeFromRight(52)); mix.setBounds(r.removeFromRight(110)); name.setBounds(r);
        }
        void paint(juce::Graphics& g) override { g.setColour(ui::colours::raised); g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1), 4.0f);
            if (hasKeyboardFocus(false)) { g.setColour(ui::colours::accent); g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.5f), 4.0f, 1.0f); }
        }
    };
    struct MacroRow { juce::TextEditor name; juce::TextButton map; juce::Slider value; };

    // juce::ListBoxModel: the stock tool list.
    int getNumRows() override { return static_cast<int>(shown.size()); }
    void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override {
        if (row < 0 || row >= static_cast<int>(shown.size())) return;
        if (selected) g.fillAll(ui::colours::hover);
        g.setColour(ui::colours::text);
        g.drawText(stock::catalog[static_cast<std::size_t>(shown[static_cast<std::size_t>(row)])].name, 6, 0, w - 8, h, juce::Justification::centredLeft, true);
    }
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override {
        if (row < 0 || row >= static_cast<int>(shown.size())) return;
        const auto index = shown[static_cast<std::size_t>(row)];
        if (!model.addTool(index)) { setStatus("That tool cannot go in a user device, or the canvas is full."); return; }
        refresh();
    }
    juce::var getDragSourceDescription(const juce::SparseSet<int>& picked) override {
        const int row = picked.size() > 0 ? picked[0] : -1;
        return row >= 0 && row < static_cast<int>(shown.size()) ? juce::var("tool:" + juce::String(shown[static_cast<std::size_t>(row)])) : juce::var();
    }
    juce::String getNameForRow(int row) override {
        return row >= 0 && row < static_cast<int>(shown.size()) ? juce::String(stock::catalog[static_cast<std::size_t>(shown[static_cast<std::size_t>(row)])].name) : juce::String{};
    }

    void refilter() {
        shown.clear();
        const auto filter = searchBox.getText().trim();
        for (int i = 0; i < static_cast<int>(stock::catalog.size()); ++i) {
            const juce::String name = stock::catalog[static_cast<std::size_t>(i)].name;
            if (std::string_view(stock::catalog[static_cast<std::size_t>(i)].id) == "external") continue;
            if (filter.isEmpty() || name.containsIgnoreCase(filter)) shown.push_back(i);
        }
        tools.updateContent(); tools.repaint();
    }

    juce::String blockName(int block) const {
        return pluginDisplayName(model.device().rack.effects[static_cast<std::size_t>(block)]);
    }
    juce::String nodeName(int node) const {
        if (node == stock::wiring::input) return "In";
        if (node == stock::wiring::output) return "Out";
        return juce::String(node + 1) + ". " + blockName(node);
    }
    void showPatch() {
        juce::StringArray names;
        std::vector<bool> off;
        for (int b = 0; b < model.blockCount(); ++b) {
            names.add(blockName(b));
            off.push_back(model.device().rack.effects[static_cast<std::size_t>(b)].bypass);
        }
        patch.show(names, off, model.wires());
    }
    void showPickedWire() {
        const juce::ScopedValueSetter<bool> guard(refreshing, true);
        const auto wire = patch.picked();
        chainButton.setVisible(wiringShown);
        chainButton.setEnabled(model.wired());
        levelLabel.setVisible(wiringShown);
        levelSlider.setVisible(wiringShown && wire.has_value());
        levelSlider.setValue(patch.pickedLevel(), juce::dontSendNotification);
        levelLabel.setText(wire ? "Wire level " + PlugStudioPatch::levelText(patch.pickedLevel()) : juce::String("Click a wire to set it"),
                           juce::dontSendNotification);
    }
    void connect(int from, int to) {
        if (const auto why = model.connectProblem(from, to); why.isNotEmpty()) { setStatus(why); return; }
        if (!model.connect(from, to)) return;
        refresh();
        patch.pick(from, to);
    }
    // A box's menu: what feeds it (or, for In, what it feeds), how loud, and for a block its settings.
    void showNodeMenu(int node, juce::Component& anchor) {
        juce::PopupMenu menu;
        auto actions = std::make_shared<std::vector<std::function<void()>>>();
        const auto add = [&actions](juce::PopupMenu& to, const juce::String& text, bool enabled, bool ticked, std::function<void()> action) {
            actions->push_back(std::move(action));
            to.addItem(static_cast<int>(actions->size()), text, enabled, ticked);
        };
        const auto wires = model.wires();
        const auto wired = [&wires](int from, int to) {
            return std::any_of(wires.begin(), wires.end(), [=](const stock::wiring::Wire& w) { return w.from == from && w.to == to; });
        };
        const auto toggle = [&](juce::PopupMenu& to, int from, int dest, const juce::String& text) {
            const bool on = wired(from, dest);
            add(to, text, on || model.connectProblem(from, dest).isEmpty(), on,
                [this, from, dest, on] { if (on) { if (model.disconnect(from, dest)) refresh(); } else connect(from, dest); });
        };
        juce::PopupMenu ends;
        if (node == stock::wiring::input) {
            for (int b = 0; b < model.blockCount(); ++b) toggle(ends, node, b, nodeName(b));
            toggle(ends, node, stock::wiring::output, "Out (the dry signal)");
            menu.addSubMenu("Feeds", ends);
        } else {
            toggle(ends, stock::wiring::input, node, "In");
            for (int b = 0; b < model.blockCount(); ++b)
                if (b != node) toggle(ends, b, node, nodeName(b));
            menu.addSubMenu("Inputs", ends);
            juce::PopupMenu levels;
            for (const auto& w : wires) {
                if (w.to != node) continue;
                juce::PopupMenu choices;
                for (const int db : {6, 0, -6, -12, -18}) {
                    const float level = db == 0 ? 1.0f : std::min(stock::wiring::maxLevel, juce::Decibels::decibelsToGain(static_cast<float>(db)));
                    add(choices, juce::String(db) + " dB", true, std::abs(w.level - level) < 0.001f,
                        [this, from = w.from, node, level] { if (model.setLevel(from, node, level)) refresh(); });
                }
                levels.addSubMenu("From " + nodeName(w.from), choices);
            }
            menu.addSubMenu("Level", levels, levels.getNumItems() > 0);
        }
        if (node >= 0) {
            const bool off = model.device().rack.effects[static_cast<std::size_t>(node)].bypass;
            juce::Component::SafePointer<juce::Component> at(&anchor);
            menu.addSeparator();
            add(menu, "Edit settings...", true, false, [this, node, at] { if (at != nullptr) editBlock(node, *at); });
            add(menu, "Off", true, off, [this, node, off] { if (model.setBypass(node, !off)) refresh(); });
            add(menu, "Remove", true, false, [this, node] { if (model.remove(node)) refresh(); });
        }
        juce::Component::SafePointer<PlugStudioView> safe(this);
        std::function<void(int)> done = [safe, actions](int id) {
            if (safe != nullptr && id > 0 && id <= static_cast<int>(actions->size())) (*actions)[static_cast<std::size_t>(id - 1)]();
        };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&anchor), std::move(done));
    }

    void refresh() {
        const juce::ScopedValueSetter<bool> guard(refreshing, true);
        const auto& device = model.device();
        if (nameBox.getText() != device.name) nameBox.setText(device.name, false);
        for (int m = 0; m < rackMacroCount; ++m) {
            const auto& macro = std::as_const(device.rack.macros)[static_cast<std::size_t>(m)];
            auto& row = macroRows[static_cast<std::size_t>(m)];
            if (row.name.getText() != macro.name) row.name.setText(macro.name, false);
            row.value.setValue(macro.value, juce::dontSendNotification);
            row.map.setButtonText(macro.targets.empty() ? "Map..." : "Map (" + juce::String(macro.targets.size()) + ")");
        }
        rows.clear();
        for (int i = 0; i < model.blockCount(); ++i) {
            auto row = std::make_unique<BlockRow>();
            row->place = i;
            const auto& e = device.rack.effects[static_cast<std::size_t>(i)];
            row->name.setText(juce::String(i + 1) + ". " + pluginDisplayName(e), juce::dontSendNotification);
            row->bypass.setToggleState(e.bypass, juce::dontSendNotification);
            row->mix.setValue(e.wet, juce::dontSendNotification);
            row->bypass.onClick = [this, i, r = row.get()] { if (model.setBypass(i, r->bypass.getToggleState())) refreshStatus(); };
            row->mix.onValueChange = [this, i, r = row.get()] { if (!refreshing) model.setWet(i, static_cast<float>(r->mix.getValue())); followAudition(); };
            row->edit.onClick = [this, i, r = row.get()] { editBlock(i, r->edit); };
            row->left.onClick = [this, i] { if (model.move(i, i - 1)) refresh(); };
            row->right.onClick = [this, i] { if (model.move(i, i + 1)) refresh(); };
            row->remove.onClick = [this, i] { if (model.remove(i)) refresh(); };
            row->left.setEnabled(i > 0); row->right.setEnabled(i + 1 < model.blockCount());
            canvas.addAndMakeVisible(row.get());
            rows.push_back(std::move(row));
        }
        for (auto& b : colourButtons) b.setToggleState(false, juce::dontSendNotification);
        undoButton.setEnabled(model.canUndo());
        layoutCanvas();
        blocksTitle.setText(wiringShown ? (model.wired() ? "Wiring" : "Wiring (a chain so far)") : (model.wired() ? "Canvas (the wiring sets the order)" : "Canvas"),
                            juce::dontSendNotification);
        if (wiringShown) showPatch();
        showPickedWire();
        refreshStatus();
    }
    // REQ-21 slice 2: a pop-up of sliders, one per parameter of the block, that sets the block's own settings.
    struct ParameterPanel final : juce::Component {
        struct Row { juce::Label name; juce::Slider value; juce::String id; };
        std::vector<std::unique_ptr<Row>> rows;
        ParameterPanel(plug_studio::Model& model, int block, std::function<void()> changed) {
            for (const auto& p : model.parameters(block)) {
                auto row = std::make_unique<Row>();
                row->id = p.id;
                row->name.setText(p.name, juce::dontSendNotification);
                row->name.setColour(juce::Label::textColourId, ui::colours::text);
                row->value.setRange(0.0, 1.0, 0.001); row->value.setSliderStyle(juce::Slider::LinearHorizontal);
                row->value.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0); row->value.setTitle(p.name);
                row->value.setValue(p.value, juce::dontSendNotification);
                row->value.onValueChange = [&model, block, changed, r = row.get()] {
                    if (model.setParameter(block, r->id, static_cast<float>(r->value.getValue()))) changed();
                };
                addAndMakeVisible(row->name); addAndMakeVisible(row->value);
                rows.push_back(std::move(row));
                if (rows.size() >= 24) break;
            }
            setSize(340, std::max(40, static_cast<int>(rows.size()) * 26 + 8));
        }
        void resized() override {
            auto r = getLocalBounds().reduced(4);
            for (auto& row : rows) { auto line = r.removeFromTop(26); row->name.setBounds(line.removeFromLeft(130)); row->value.setBounds(line); }
        }
    };
    void editBlock(int block, juce::Component& anchor) {
        auto panel = std::make_unique<ParameterPanel>(model, block, [this] { refreshStatus(); });
        if (panel->rows.empty()) { setStatus("This tool has no settings to edit."); return; }
        juce::CallOutBox::launchAsynchronously(std::move(panel), anchor.getScreenBounds(), this);
    }
    void refreshStatus() {
        undoButton.setEnabled(model.canUndo());
        auditionButton.setEnabled(audition.play != nullptr && (auditioning || model.blockCount() > 0));
        const auto why = model.saveProblem();
        // EXT-01: a block with nothing wired into it makes no sound, which is easy to miss in the patch view.
        int unfed = -1;
        if (model.wired()) {
            const auto wires = model.wires();
            for (int b = model.blockCount() - 1; b >= 0; --b)
                if (std::none_of(wires.begin(), wires.end(), [b](const stock::wiring::Wire& w) { return w.to == b; })) unfed = b;
        }
        setStatus(why.isNotEmpty() ? why : unfed >= 0 ? "Nothing is wired into " + nodeName(unfed) + " yet."
                                         : (model.dirty() ? "Ready to save or insert." : "Saved."));
        followAudition();
    }
    void startAudition() {
        if (!audition.play || model.blockCount() == 0) return;
        if (const auto why = audition.play(model.device(), true); why.isNotEmpty()) { setStatus(why); return; }
        auditioning = true;
        auditionButton.setButtonText("Stop");
        setStatus("Auditioning on the track shown in the Plugins workspace. Play it to hear the device.");
        startTimerHz(4);
    }
    void followAudition() {
        if (!auditioning) return;
        const auto why = model.blockCount() == 0 ? juce::String("The canvas is empty.") : audition.play(model.device(), false);
        if (why.isNotEmpty()) { stopAudition(); setStatus(why); }
    }
    void timerCallback() override { followAudition(); }
    void layoutCanvas() {
        const int width = std::max(100, blocksViewport.getMaximumVisibleWidth());
        for (std::size_t i = 0; i < rows.size(); ++i) rows[i]->setBounds(0, static_cast<int>(i) * rowHeight, width, rowHeight - 2);
        canvas.blocks = static_cast<int>(rows.size());
        canvas.setSize(width, std::max(blocksViewport.getHeight(), static_cast<int>(rows.size()) * rowHeight));
        if (wiringShown) patch.fit({blocksViewport.getMaximumVisibleWidth(), blocksViewport.getMaximumVisibleHeight()});
    }

    void showMapMenu(int macro) {
        juce::PopupMenu menu;
        struct Choice { int block; juce::String parameter; };
        auto choices = std::make_shared<std::vector<Choice>>();
        for (int b = 0; b < model.blockCount(); ++b) {
            juce::PopupMenu sub;
            for (const auto& p : model.parameters(b)) {
                choices->push_back({b, p.id});
                sub.addItem(static_cast<int>(choices->size()), p.name, true, model.isMapped(macro, b, p.id));
            }
            menu.addSubMenu(juce::String(b + 1) + ". " + pluginDisplayName(model.device().rack.effects[static_cast<std::size_t>(b)]), sub);
        }
        if (choices->empty()) { setStatus("Add a tool to the canvas first."); return; }
        juce::Component::SafePointer<PlugStudioView> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&macroRows[static_cast<std::size_t>(macro)].map), [safe, macro, choices](int id) {
            if (safe == nullptr || id <= 0 || id > static_cast<int>(choices->size())) return;
            const auto& c = (*choices)[static_cast<std::size_t>(id - 1)];
            auto& m = safe->model;
            if (!m.unmapMacro(macro, c.block, c.parameter)) {
                if (!m.mapMacro(macro, c.block, c.parameter)) { safe->setStatus("A macro moves at most " + juce::String(maxMacroTargets) + " parameters."); return; }
            }
            safe->refresh();
        });
    }

    void save() {
        const auto folder = folderCallback ? folderCallback() : user_device::libraryFolder();
        juce::File written; juce::String error;
        if (!model.save(folder, written, error)) { setStatus(error); return; }
        refresh();
        setStatus("Saved " + written.getFileNameWithoutExtension() + " in the User Devices folder.");
    }
    void showLibrary() {
        const auto folder = folderCallback ? folderCallback() : user_device::libraryFolder();
        const auto files = plug_studio::Model::library(folder);
        juce::PopupMenu menu;
        for (int i = 0; i < files.size(); ++i) menu.addItem(i + 1, files[i].getFileNameWithoutExtension());
        if (files.isEmpty()) menu.addItem(-1, "No saved devices yet", false);
        juce::Component::SafePointer<PlugStudioView> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&openButton), [safe, files](int id) {
            if (safe == nullptr || id <= 0 || id > files.size()) return;
            juce::String error;
            if (!safe->model.load(files[id - 1], error)) { safe->setStatus(error); return; }
            safe->refresh();
        });
    }

    // Each saved device has a submenu: Rename, and Delete behind a second step, as the project's Undo does not cover files.
    void showManageMenu() {
        const auto folder = folderCallback ? folderCallback() : user_device::libraryFolder();
        const auto files = plug_studio::Model::library(folder);
        juce::PopupMenu menu;
        for (int i = 0; i < files.size(); ++i) {
            const auto name = files[i].getFileNameWithoutExtension();
            juce::PopupMenu device, remove;
            device.addItem(2 * i + 1, "Rename...");
            remove.addItem(2 * i + 2, "Move \"" + name + "\" to the " + trashName);
            device.addSubMenu("Delete", remove);
            menu.addSubMenu(name, device);
        }
        if (files.isEmpty()) menu.addItem(-1, "No saved devices yet", false);
        juce::Component::SafePointer<PlugStudioView> safe(this);
        std::function<void(int)> done = [safe, files](int id) {
            if (safe == nullptr || id <= 0 || id > 2 * files.size()) return;
            const auto file = files[(id - 1) / 2];
            if (id % 2 == 0) safe->deleteSaved(file);
            else safe->askNewName(file);
        };
        if (menuLauncher) { menuLauncher(std::move(menu), std::move(done)); return; }
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&manageButton), std::move(done));
    }
    void askNewName(const juce::File& file) {
        juce::Component::SafePointer<PlugStudioView> safe(this);
        std::function<void(const juce::String&)> accept = [safe, file](const juce::String& text) { if (safe != nullptr) safe->renameSaved(file, text); };
        const auto name = file.getFileNameWithoutExtension();
        if (textPrompt) textPrompt("Rename device", name, std::move(accept));
        else ui::promptText("Rename device", "Name", name, this, std::move(accept), user_device::maxNameChars);
    }
    void renameSaved(const juce::File& file, const juce::String& name) {
        juce::File renamed; juce::String error;
        if (!model.renameSaved(file, name, renamed, error)) { setStatus(error); return; }
        refresh();
        setStatus("Renamed " + file.getFileNameWithoutExtension() + " to " + renamed.getFileNameWithoutExtension() + ".");
    }
    void deleteSaved(const juce::File& file) {
        juce::String error;
        if (!model.removeSaved(file, discardFile, error)) { setStatus(error); return; }
        refresh();
        setStatus("Moved " + file.getFileNameWithoutExtension() + " to the " + trashName + ".");
    }

    plug_studio::Model model;
    std::function<juce::String(const user_device::Device&)> insertCallback, insertBlocksCallback;
    std::function<juce::File()> folderCallback;
    std::vector<int> shown;
    bool refreshing{false};
    juce::TextEditor searchBox, nameBox;
    juce::ListBox tools;
    juce::Label status, blocksTitle, toolsTitle, faceTitle;
    juce::Viewport blocksViewport;
    Canvas canvas;
    PlugStudioPatch patch;
    bool wiringShown{};
    juce::TextButton wiringButton, chainButton;
    juce::Slider levelSlider;
    juce::Label levelLabel;
    Audition audition;
    bool auditioning{};
    std::vector<std::unique_ptr<BlockRow>> rows;
    std::array<juce::TextButton, colourCount> colourButtons;
    std::array<MacroRow, rackMacroCount> macroRows;
    juce::TextButton newButton, openButton, saveButton, undoButton, insertButton, auditionButton, manageButton, insertBlocksButton;
    std::array<juce::TextButton*, 8> buttons{};
};

} // namespace alien
