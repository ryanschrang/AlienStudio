// The Ctrl+K command palette overlay: open/close, ranking through typing, keyboard navigation over enabled rows,
// choosing, mouse, painting and focus. No audio device or window is needed (the focus check uses a real but
// off-screen desktop window only if the OS grants one).
#include "CommandPalette.h"
#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;

static void pump(int ms = 30) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

static const juce::ModifierKeys leftButton(juce::ModifierKeys::leftButtonModifier);

static juce::MouseEvent mouse(juce::Component& c, juce::Point<int> p) {
    const auto now = juce::Time::getCurrentTime();
    const auto pf = p.toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pf, leftButton, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, pf, now, 1, false);
}

static std::vector<palette::Entry> sampleEntries() {
    return {
        {10, "New project",  "File",          "Ctrl+N", true},
        {11, "Open project", "File",          "Ctrl+O", true},
        {12, "Save project", "File",          "Ctrl+S", false},   // disabled
        {20, "Undo",         "Edit",          "Ctrl+Z", true},
        {21, "Redo",         "Edit",          "Ctrl+Y", false},   // disabled
        {30, "Play",         "Transport",     "Space",  true},
    };
}

struct Rig {
    CommandPalette p;
    std::vector<int> chosen;
    int dismissed{0};
    Rig() {
        p.setSize(800, 600);
        p.setEntries(sampleEntries());
        p.onChoose = [this](int id) { chosen.push_back(id); };
        p.onDismiss = [this] { ++dismissed; };
    }
    bool key(const juce::KeyPress& k) { return p.handleKey(k); }
};

int main() {
    juce::ScopedJuceInitialiser_GUI gui;

    {   // Closed by default; invisible.
        Rig r;
        require(!r.p.isOpen(), "closed by default");
        require(!r.p.isVisible(), "invisible by default");
    }
    {   // open(): visible, all rows, first enabled selected, editor empty.
        Rig r;
        r.p.open();
        require(r.p.isOpen() && r.p.isVisible(), "open shows");
        require(r.p.results().size() == 6, "open lists every entry");
        require(r.p.selectedRow() == 0, "first enabled row selected");
        require(r.p.rowText(0) == "New project", "rowText of row 0");
        require(r.p.rowText(99) == juce::String(), "rowText out of range is empty");
        require(r.p.getEditor().getText().isEmpty(), "editor empty after open");
    }
    {   // First entry disabled: first ENABLED row is selected.
        Rig r;
        auto e = sampleEntries();
        e[0].enabled = false;
        r.p.setEntries(e);
        r.p.open();
        require(r.p.selectedRow() == 1, "selection skips a disabled first row");
    }
    {   // Typing filters and ranks, through both setQuery and the editor.
        Rig r;
        r.p.open();
        r.p.setQuery("proj");
        require(r.p.results().size() == 3, "setQuery filters");
        require(r.p.getEditor().getText() == "proj", "setQuery mirrors into the editor");
        r.p.getEditor().setText("undo", juce::sendNotificationSync);
        pump();   // TextEditor delivers text changes through a posted command message
        require(r.p.results().size() == 1 && r.p.rowText(0) == "Undo", "editor text change re-ranks like setQuery");
        require(r.p.selectedRow() == 0, "selection reset to the first enabled row after typing");
        r.p.setQuery("");
        require(r.p.results().size() == 6, "clearing the query lists everything");
    }
    {   // Ranking order comes from palette::rank: prefix match first.
        Rig r;
        r.p.open();
        r.p.setQuery("pl");
        require(r.p.results().size() >= 1 && r.p.rowText(0) == "Play", "prefix match ranks first");
    }
    {   // Down/Up skip disabled rows and wrap.
        Rig r;
        r.p.open();                       // rows: New(0) Open(1) Save(2,off) Undo(3) Redo(4,off) Play(5)
        require(r.key(juce::KeyPress(juce::KeyPress::downKey)), "Down is handled");
        require(r.p.selectedRow() == 1, "Down -> Open");
        r.key(juce::KeyPress(juce::KeyPress::downKey));
        require(r.p.selectedRow() == 3, "Down skips disabled Save");
        r.key(juce::KeyPress(juce::KeyPress::downKey));
        require(r.p.selectedRow() == 5, "Down skips disabled Redo");
        r.key(juce::KeyPress(juce::KeyPress::downKey));
        require(r.p.selectedRow() == 0, "Down wraps to the first enabled row");
        r.key(juce::KeyPress(juce::KeyPress::upKey));
        require(r.p.selectedRow() == 5, "Up wraps to the last enabled row");
        r.key(juce::KeyPress(juce::KeyPress::upKey));
        require(r.p.selectedRow() == 3, "Up skips disabled Redo");
        require(!r.key(juce::KeyPress('x')), "other keys are not handled");
    }
    {   // Return chooses exactly once, by Entry id, closing first.
        Rig r;
        bool closedWhenChosen = false;
        r.p.onChoose = [&](int id) { closedWhenChosen = !r.p.isOpen(); r.chosen.push_back(id); };
        r.p.open();
        r.key(juce::KeyPress(juce::KeyPress::downKey));   // Open project, id 11
        require(r.key(juce::KeyPress(juce::KeyPress::returnKey)), "Return handled");
        require(r.chosen.size() == 1 && r.chosen[0] == 11, "onChoose receives the Entry id, not the row index");
        require(closedWhenChosen && !r.p.isOpen() && !r.p.isVisible(), "palette closes before onChoose");
        r.key(juce::KeyPress(juce::KeyPress::returnKey));
        require(r.chosen.size() == 1, "a second Return on a closed palette chooses nothing");
    }
    {   // Disabled entries are never chosen: a query matching only a disabled row.
        Rig r;
        r.p.open();
        r.p.setQuery("redo");
        require(r.p.results().size() == 1, "disabled entry still listed");
        require(r.p.selectedRow() == -1, "nothing selectable -> -1");
        r.key(juce::KeyPress(juce::KeyPress::returnKey));
        r.key(juce::KeyPress(juce::KeyPress::downKey));
        require(r.p.selectedRow() == -1, "Down cannot select a disabled row");
        r.key(juce::KeyPress(juce::KeyPress::returnKey));
        require(r.chosen.empty() && r.p.isOpen(), "Return chooses nothing and stays open");
    }
    {   // No match at all.
        Rig r;
        r.p.open();
        r.p.setQuery("zzzzqq");
        require(r.p.results().empty() && r.p.selectedRow() == -1, "no matches -> -1");
        r.key(juce::KeyPress(juce::KeyPress::returnKey));
        r.key(juce::KeyPress(juce::KeyPress::upKey));
        require(r.chosen.empty(), "Return with no match chooses nothing");
    }
    {   // Escape closes and dismisses once; close() when closed fires nothing.
        Rig r;
        r.p.close();
        require(r.dismissed == 0, "close() when not open fires nothing");
        r.p.open();
        require(r.key(juce::KeyPress(juce::KeyPress::escapeKey)), "Escape handled");
        require(!r.p.isOpen() && !r.p.isVisible() && r.dismissed == 1, "Escape closes, onDismiss once");
        r.key(juce::KeyPress(juce::KeyPress::escapeKey));
        r.p.close();
        require(r.dismissed == 1, "no further dismiss when already closed");
        require(r.chosen.empty(), "Escape chooses nothing");
    }
    {   // open() twice resets the query and selection.
        Rig r;
        r.p.open();
        r.p.setQuery("undo");
        r.p.open();
        require(r.p.results().size() == 6 && r.p.getEditor().getText().isEmpty(), "second open() resets the query");
        require(r.p.selectedRow() == 0, "second open() reselects the first enabled row");
        require(r.dismissed == 0, "re-opening is not a dismissal");
    }
    {   // Keys typed in the editor reach handleKey (the editor's own keyPressed is intercepted).
        Rig r;
        r.p.open();
        auto& ed = r.p.getEditor();
        require(ed.keyPressed(juce::KeyPress(juce::KeyPress::downKey)), "editor routes Down to the palette");
        require(r.p.selectedRow() == 1, "Down typed in the editor moves the selection");
        require(ed.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)), "editor routes Return to the palette");
        require(r.chosen.size() == 1 && r.chosen[0] == 11, "Return typed in the editor chooses");
        r.p.open();
        require(ed.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !r.p.isOpen(), "Escape typed in the editor closes");
    }
    {   // Mouse: a click on an enabled row chooses it, on a disabled row nothing, outside dismisses.
        Rig r;
        r.p.open();
        const auto row1 = r.p.rowBounds(1);
        require(!row1.isEmpty(), "row bounds exist");
        r.p.mouseDown(mouse(r.p, row1.getCentre()));
        require(r.chosen.size() == 1 && r.chosen[0] == 11 && !r.p.isOpen(), "click on an enabled row chooses its id and closes");

        r.p.open();
        r.p.mouseDown(mouse(r.p, r.p.rowBounds(2).getCentre()));   // Save project, disabled
        require(r.chosen.size() == 1 && r.p.isOpen(), "click on a disabled row chooses nothing");

        const int before = r.dismissed;
        r.p.mouseDown(mouse(r.p, {2, 2}));                          // outside the panel
        require(!r.p.isOpen() && r.dismissed == before + 1 && r.chosen.size() == 1, "click outside dismisses");
        require(!r.p.hitTest(5, 5), "closed palette does not intercept the mouse");
        r.p.open();
        require(r.p.hitTest(2, 2), "open palette intercepts the whole area");
    }
    {   // Paint: open draws something non-transparent; closed is invisible.
        Rig r;
        require(!r.p.isVisible(), "closed palette is invisible");
        r.p.open();
        juce::Image img(juce::Image::ARGB, r.p.getWidth(), r.p.getHeight(), true);
        {
            juce::Graphics g(img);
            r.p.paintEntireComponent(g, false);
        }
        int opaque = 0;
        for (int y = 0; y < img.getHeight(); y += 4)
            for (int x = 0; x < img.getWidth(); x += 4)
                if (img.getPixelAt(x, y).getAlpha() > 0) ++opaque;
        require(opaque > 100, "open palette paints visible pixels");
        // The panel itself is more opaque than the dimmed backdrop.
        require(img.getPixelAt(400, 80).getAlpha() > img.getPixelAt(2, 590).getAlpha(), "panel is drawn over the backdrop");
    }
    {   // Focus: typing goes to the palette's editor, not the on-screen typing piano.
        // TypingPianoRouter lives in juce_audio_basics, which this target does not link, so it is not built
        // here; instead the editor must be the focused component after open() (a TextEditor keeps typing keys).
        Rig r;
        juce::Component host;
        host.setSize(800, 600);
        host.addAndMakeVisible(r.p);
        r.p.setBounds(host.getLocalBounds());
        host.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        host.setVisible(true);
        pump();
        r.p.open();
        pump();
        if (host.getPeer() != nullptr) {
            require(juce::Component::getCurrentlyFocusedComponent() == &r.p.getEditor()
                    || r.p.getEditor().hasKeyboardFocus(true),
                    "the editor holds keyboard focus after open()");
        } else {
            std::cout << "NOTE: no desktop peer; focus check skipped\n";
        }
        require(r.p.getEditor().getWantsKeyboardFocus() || r.p.getEditor().isTextInputActive(), "editor accepts typing");
        host.removeFromDesktop();
    }

    {   // UISCALE-05: rows built from a command registry; choosing one reports the command's number.
        commands::Registry registry;
        bool canSave = false;
        const auto add = [&](const char* id, int number, const char* label) {
            commands::Command c;
            c.id = id; c.number = number;
            c.label = [label] { return juce::String(label); };
            c.category = [] { return juce::String("File"); };
            if (number == 12) c.isEnabled = [&] { return canSave; };
            registry.add(std::move(c));
        };
        add("new", 10, "New project"); add("open", 11, "Open project"); add("save", 12, "Save project");
        Rig r;
        r.p.setCommands(registry, [](const juce::String& id) { return id == "new" ? juce::String("Ctrl+N") : juce::String(); });
        r.p.open();
        require(r.p.results().size() == 3 && r.p.rowText(0) == "New project" && r.p.rowText(2) == "Save project",
                "registry commands are listed in registration order");
        r.p.setQuery("save");
        require(r.p.results().size() == 1 && r.p.selectedRow() == -1, "a disabled command is listed but cannot be selected");
        r.key(juce::KeyPress(juce::KeyPress::returnKey));
        require(r.chosen.empty(), "and cannot be chosen");
        canSave = true;
        r.p.setCommands(registry);
        r.p.setQuery("save");
        r.key(juce::KeyPress(juce::KeyPress::returnKey));
        require(r.chosen == std::vector<int>{12}, "an enabled registry command is chosen by its number");
    }

    std::cout << "CommandPaletteTests: all passed\n";
    return 0;
}
