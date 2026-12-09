# PARITY-23: Command palette (Ctrl+K) and hint bar — interface contract

Goal: a fuzzy command palette over the app's menu actions and a bottom hint bar that shows the hovered control's
description. Zero project-format change. The audit's "203 commands" are document edits that need arguments, so the
palette indexes what a person can run with no arguments: every File/Edit/View/Transport/Options/Help menu item
(enabled state and shortcut included). Argument-taking commands stay out.

## Files (one owner each)
- `src/CommandPaletteSearch.h` + `tests/CommandPaletteSearchTests.cpp` — pure ranking.
- `src/CommandPalette.h` + `tests/CommandPaletteTests.cpp` — the overlay component.
- `src/HintBar.h` + `tests/HintBarTests.cpp` — hint text, bar component, hover tracker.
- `src/ApplicationToolbar.h` + `tests/ApplicationToolbarTests.h` — menu entries for the palette, a menu item that opens it.
- `src/MainComponent.h`, `docs/changes/PARITY-23-command-palette.md` — wiring (last).

## Contract (namespace `alien::palette`)
```cpp
struct Entry { int id{0}; juce::String label, group, shortcut; bool enabled{true}; };   // group e.g. "File" or "File > Open recent"
struct Match { int index{0}; int score{0}; };                                           // index into the entries given to rank()
std::vector<Match> rank(const std::vector<Entry>& entries, const juce::String& query, int limit = 50);
```
- Case-insensitive. Empty/blank query: every entry, original order, score 0 (limit applies).
- The query is split on whitespace; every word must match `label + " " + group` as a subsequence, else the entry is dropped.
- Higher score: label prefix > start of a label word > contiguous run > scattered letters; shorter label breaks near-ties.
- An enabled entry ranks above a disabled one of the same score; equal scores keep original order. Result is sorted best first.

```cpp
class CommandPalette : public juce::Component {            // CommandPalette.h
public:
    void setEntries(std::vector<palette::Entry>);
    void open();                         // visible, query cleared, editor focused, first enabled row selected
    void close();                        // hidden; onDismiss fires only when it was open
    bool isOpen() const noexcept;
    void setQuery(const juce::String&);  // what typing does
    const std::vector<palette::Match>& results() const noexcept;
    int selectedRow() const noexcept;    // -1 when nothing is selectable
    bool handleKey(const juce::KeyPress&); // Up/Down move over ENABLED rows (wrap), Return chooses, Escape closes
    juce::String rowText(int row) const;   // "label" for tests
    std::function<void(int id)> onChoose;  // id of the chosen enabled entry; palette closes first
    std::function<void()> onDismiss;
};
class HintBar : public juce::Component {                   // HintBar.h
public:
    static constexpr const char* idleText = "Hover over a control for a hint.  Ctrl+K opens the command palette.";
    void setHint(const juce::String&);   // empty -> idle text
    juce::String hint() const;           // what is shown
    static juce::String hintFor(juce::Component*);  // nearest component (itself or a parent) with a non-empty TooltipClient text, else {}
};
class HintTracker : private juce::MouseListener {          // HintBar.h
public:
    HintTracker(HintBar&, juce::Component& root);   // root->addMouseListener(this, true)
    ~HintTracker() override;
};
// ApplicationToolbar additions:  std::vector<palette::Entry> paletteEntries() const;   enum id `commandPalette`
```
Rules: no audio-thread code; colours/fonts from `StudioTheme.h` (`ui::colours::*`); no literal colours. The palette must
not let typing reach the on-screen typing piano (a TextEditor focus already does; test it). Build with
`bash <scratchpad>/pbuild.sh <Target>` only (serialised, low load).
