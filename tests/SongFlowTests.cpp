// The Song tab and the "Song mode" switch: which tab plays what, the top bar's six
// view buttons, the More... list, the switch's own button, and the layout at the
// smallest, a middle and a wide window. No audio device or window is needed.
#include "TopBar.h"
#include "ViewModes.h"
#include "StudioTheme.h"
#include <algorithm>
#include <optional>
#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

using namespace alien;

// Button::triggerClick() posts a message; running the message loop delivers it.
static void clickButton(juce::Button& button) {
    button.triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(30);
}

static std::vector<juce::TextButton*> viewButtons(TopBar& bar) {
    std::vector<juce::TextButton*> views;
    for (auto* child : bar.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->getName().startsWith("Show ")) views.push_back(b);
    std::sort(views.begin(), views.end(), [](auto* a, auto* b) { return a->getX() < b->getX(); });
    return views;
}

static juce::TextButton* named(TopBar& bar, const juce::String& name) {
    for (auto* child : bar.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->getName() == name) return b;
    return nullptr;
}

static juce::ComboBox* moreList(TopBar& bar) {
    for (auto* child : bar.getChildren())
        if (auto* c = dynamic_cast<juce::ComboBox*>(child)) return c;
    return nullptr;
}

// ---- which tab plays what ----------------------------------------------------------------
static void viewModes() {
    for (const auto view : views::legacyTabOrder)
        for (int mode = 0; mode <= 3; ++mode)
            require(patternModeForView(view, mode, false) == patternModeForView(view, mode),
                    "with Song mode off, every tab plays exactly what it always did");
    require(patternModeForView(views::song, 0) == songMode, "the Song tab plays the song with the switch off");
    for (const auto view : {views::steps, views::pianoRoll, views::session, views::song, views::rack})
        for (int mode = 0; mode <= 3; ++mode)
            require(patternModeForView(view, mode, true) == songMode, "with Song mode on, Steps, Piano Roll, Session, Song and Rack all play the song");
    for (const auto view : {views::mixer, views::drums, views::audioLab, views::plugins, views::Id{"not a view"}, views::Id{}})
        for (int mode = 0; mode <= 3; ++mode)
            require(patternModeForView(view, mode, true) == mode, "Mixer, Drums, Audio lab and Plugins play nothing of their own, so the mode stays");
    std::cout << "PASS: Song mode picks the song on every playing tab\n";
}

// ---- the six view buttons ------------------------------------------------------------------
static void viewSwitch() {
    TopBar bar;
    bar.setSize(1400, TopBar::height);
    alien::views::Id chosen;
    bar.onViewSelected = [&](alien::views::Id view) { chosen = view; };
    const auto buttons = viewButtons(bar);
    require(buttons.size() == 5, "the top bar has five view buttons");
    const std::array<std::pair<const char*, alien::views::Id>, 5> expected{{{"Piano Roll", alien::views::pianoRoll},
        {"Session", alien::views::session}, {"Song", alien::views::song}, {"Mixer", alien::views::mixer}, {"Rack", alien::views::rack}}};
    for (std::size_t i = 0; i < expected.size(); ++i) {
        require(buttons[i]->getButtonText() == expected[i].first, "the buttons read Piano Roll, Session, Song, Mixer, Rack from left to right");
        chosen = {};
        clickButton(*buttons[i]);
        require(chosen == expected[i].second, "each button opens its own view, by id");
    }
    bar.setActiveView(alien::views::song);
    for (auto* b : buttons) require(b->getToggleState() == (b->getButtonText() == "Song"), "the Song button lights while the Song is shown");
    bar.setActiveView(alien::views::rack);
    for (auto* b : buttons) require(b->getToggleState() == (b->getButtonText() == "Rack"), "and the Rack button for the rack");
    bar.setActiveView({});
    for (auto* b : buttons) require(!b->getToggleState(), "no button is lit while the devices are shown");
    std::cout << "PASS: five view buttons in order, with the Song after Session\n";
}

// ---- tempo range, Tap and nudge (PARITY-24) --------------------------------------------------
static juce::Button* namedButton(TopBar& bar, const char* name) {
    for (auto* child : bar.getChildren())
        if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && b->getName() == name) return b;
    return nullptr;
}
// PARITY-24: a typed tempo may have two decimals; anything that is not a number changes nothing.
static void typedTempo() {
    TopBar bar;
    double changed = 0;
    bar.onTempoChanged = [&](double bpm) { changed = bpm; };
    require(bar.typeTempo(" 174.5 ") && bar.tempoValue() == 174.5 && changed == 174.5, "a typed fraction sets the tempo");
    require(!bar.typeTempo("fast") && !bar.typeTempo("") && !bar.typeTempo("12x") && bar.tempoValue() == 174.5, "text that is not a number is refused");
    require(!bar.typeTempo("1000") && !bar.typeTempo("19") && bar.tempoValue() == 174.5, "a tempo outside 20 to 999 is refused");
    std::cout << "PASS: typed tempo\n";
}
// TEMPO-01: dragging the tempo field moves it about one BPM per pixel from where it was. It must not jump to
// the value under the pointer: the field is about 24 pixels tall, so that would be some 40 BPM per pixel.
static void tempoDrag() {
    TopBar bar;
    bar.setSize(1400, TopBar::height);
    juce::Slider* field = nullptr;
    const std::function<void(juce::Component&)> find = [&](juce::Component& parent) {
        for (auto* child : parent.getChildren()) {
            if (auto* slider = dynamic_cast<juce::Slider*>(child); slider != nullptr && slider->getName() == "Tempo") field = slider;
            find(*child);
        }
    };
    find(bar);
    require(field != nullptr && field->getHeight() > 8, "the tempo field is on the bar");
    const auto event = [&](float y, float downY, bool dragged) {
        const auto now = juce::Time::getCurrentTime();
        const float x = static_cast<float>(field->getWidth()) * 0.5f;
        const auto mods = juce::ModifierKeys::currentModifiers.withoutMouseButtons().withFlags(juce::ModifierKeys::leftButtonModifier);
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {x, y}, mods,
                                1.0f, 0.0f, 0.0f, 0.0f, 0.0f, field, field, now, {x, downY}, now, 1, dragged);
    };
    const auto drag = [&](double start, float downY, float pixelsUp) {
        bar.setTempo(start);
        field->mouseDown(event(downY, downY, false));
        if (pixelsUp != 0.0f) field->mouseDrag(event(downY - pixelsUp, downY, true));
        const double reached = bar.tempoValue();
        field->mouseUp(event(downY - pixelsUp, downY, pixelsUp != 0.0f));
        std::cout << "tempo drag: " << start << " BPM, pressed at y " << downY << " of " << field->getHeight() << ", " << pixelsUp << " px up -> " << reached << '\n';
        return reached;
    };
    const float bottom = static_cast<float>(field->getHeight()) - 2.0f;
    for (const float y : {2.0f, bottom * 0.5f, bottom}) {
        const double still = drag(120.0, y, 0.0f), up = drag(120.0, y, 10.0f), down = drag(120.0, y, -10.0f);
        require(still == 120.0, "pressing the tempo field without moving leaves the tempo alone");
        require(up >= 128.0 && up <= 133.0, "dragging up ten pixels raises the tempo by about ten");
        require(down >= 107.0 && down <= 112.0, "dragging down ten pixels lowers the tempo by about ten");
    }
    require(drag(174.5, 2.0f, 0.0f) == 174.5, "pressing the field keeps a typed fraction");
    require(drag(120.0, 2.0f, 5000.0f) == 999.0 && drag(120.0, 2.0f, -5000.0f) == 20.0, "a long drag stops at the ends of the range");
    {   // One gesture: a fraction comes back when the pointer does, and Ctrl moves in hundredths from the tempo on show.
        int commits = 0; bar.onTempoCommitted = [&] { ++commits; };
        bar.setTempo(174.5);
        const auto move = [&](float up, bool ctrl) {
            const auto before = juce::ModifierKeys::currentModifiers;
            const juce::ModifierKeys held(juce::ModifierKeys::leftButtonModifier | (ctrl ? juce::ModifierKeys::commandModifier : 0));
            juce::ModifierKeys::currentModifiers = held;
            field->mouseDrag(event(12.0f - up, 12.0f, true));
            juce::ModifierKeys::currentModifiers = before;
            return bar.tempoValue();
        };
        field->mouseDown(event(12.0f, 12.0f, false));
        const double away = move(10.0f, false), back = move(0.0f, false), coarse = move(10.0f, false), fine = move(20.0f, true), after = move(21.0f, false);
        field->mouseUp(event(-9.0f, 12.0f, true));
        std::cout << "tempo gesture from 174.5: " << away << ' ' << back << ' ' << coarse << ", Ctrl " << fine << ", after Ctrl " << after << '\n';
        require(away == 185.0 && back == 174.5, "dragging away and back returns the typed fraction");
        require(std::abs(fine - 185.1) < 0.001, "ten pixels with Ctrl held move the tempo by a tenth");
        require(std::abs(after - fine) < 2.0, "letting go of Ctrl carries on from the tempo reached");
        require(commits == 1, "one drag is one tempo change");
        bar.setTempo(120.0);
        field->mouseDown(event(12.0f, 12.0f, false));
        const double longFine = move(-300.0f, true), floorReached = move(-600.0f, false), leftFloor = move(-590.0f, false);
        field->mouseUp(event(602.0f, 12.0f, true));
        std::cout << "tempo gesture from 120: Ctrl 300 px down " << longFine << ", then plain " << floorReached << ", 10 px back up " << leftFloor << '\n';
        require(std::abs(longFine - 117.0) < 0.001, "a long Ctrl drag does not run out");
        bar.setTempo(150.0);
        const auto plainKeys = juce::ModifierKeys::currentModifiers;
        juce::ModifierKeys::currentModifiers = juce::ModifierKeys(juce::ModifierKeys::altModifier);
        field->mouseDown(event(12.0f, 12.0f, false));
        field->mouseDrag(event(9.0f, 12.0f, true));
        field->mouseUp(event(9.0f, 12.0f, true));
        juce::ModifierKeys::currentModifiers = plainKeys;
        require(bar.tempoValue() == 120.0, "an Alt+click resets to 120 and a small movement after it does not undo that");
        require(floorReached == 20.0 && leftFloor == 30.0, "a drag past the end of the range turns back at once");
    }
    {   // The field's other gestures still work.
        bar.setTempo(150.0);
        field->mouseDoubleClick(event(12.0f, 12.0f, false));
        require(bar.tempoValue() == 120.0, "a double-click resets the tempo to 120");
    }
    std::cout << "PASS: tempo drag\n";
}
// TEMPO-01: one wheel notch over the tempo field is one BPM, or a hundredth with Ctrl held.
static void tempoWheel() {
    TopBar bar;
    bar.setSize(1400, TopBar::height);
    juce::Slider* field = nullptr;
    const std::function<void(juce::Component&)> find = [&](juce::Component& parent) {
        for (auto* child : parent.getChildren()) {
            if (auto* slider = dynamic_cast<juce::Slider*>(child); slider != nullptr && slider->getName() == "Tempo") field = slider;
            find(*child);
        }
    };
    find(bar);
    require(field != nullptr, "the tempo field is on the bar");
    int changes = 0;
    bar.onTempoChanged = [&](double) { ++changes; };
    constexpr float notch = 60.0f / 256.0f;   // what JUCE reports for one notch on Windows
    const auto now = juce::Time::getCurrentTime();   // the same for every event: quick notches can share a time stamp
    const auto turn = [&](float deltaX, float deltaY, bool ctrl = false, bool smooth = false, bool reversed = false, bool pressed = false) {
        const auto before = juce::ModifierKeys::currentModifiers;
        const juce::ModifierKeys held((ctrl ? juce::ModifierKeys::commandModifier : 0) | (pressed ? juce::ModifierKeys::leftButtonModifier : 0));
        juce::ModifierKeys::currentModifiers = held;
        field->mouseWheelMove(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {5.0f, 12.0f}, held, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                               field, field, now, {5.0f, 12.0f}, now, 1, false),
                              {deltaX, deltaY, reversed, smooth, false});
        juce::ModifierKeys::currentModifiers = before;
        return bar.tempoValue();
    };
    const auto leave = [&] {
        field->mouseExit(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), {-5.0f, 12.0f}, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                          field, field, now, {-5.0f, 12.0f}, now, 1, false));
    };
    const auto from = [&](double bpm) { leave(); bar.setTempo(bpm); changes = 0; };   // leaving drops any part of a notch
    const auto closeTo = [](double a, double b) { return std::abs(a - b) < 0.0001; };

    from(120.0);
    const double up = turn(0, notch), upTwice = turn(0, notch), down = turn(0, -notch);
    const int threeNotches = changes;
    from(120.0);
    const double fineUp = turn(0, notch, true), fineTwice = turn(0, notch, true), fineDown = turn(0, -notch, true), coarse = turn(0, notch);
    from(174.5);
    const double fraction = turn(0, notch), fractionBack = turn(0, -notch);
    from(999.0);
    const double top = turn(0, notch); const int atTop = changes;
    from(20.0);
    const double floor = turn(0, -notch); const int atFloor = changes;
    from(120.0);
    const double sideways = turn(-notch, 0), reversed = turn(0, notch, false, false, true), pressed = turn(0, notch, false, false, false, true);
    std::cout << "tempo wheel from 120: " << up << ' ' << upTwice << ' ' << down << " in " << threeNotches << " changes; Ctrl " << fineUp << ' ' << fineTwice << ' '
              << fineDown << ", then plain " << coarse << "; from 174.5: " << fraction << ' ' << fractionBack << "; ends " << top << ' ' << floor
              << "; sideways " << sideways << ", reversed " << reversed << ", button held " << pressed << '\n';
    require(up == 121.0 && upTwice == 122.0 && down == 121.0, "each notch is one BPM, up or down");
    require(threeNotches == 3, "and each notch is one change");
    require(closeTo(fineUp, 120.01) && closeTo(fineTwice, 120.02) && closeTo(fineDown, 120.01), "with Ctrl held a notch is a hundredth");
    require(closeTo(coarse, 121.01), "letting go of Ctrl goes back to one BPM a notch");
    require(closeTo(fraction, 175.5) && closeTo(fractionBack, 174.5), "a typed fraction is kept, as the + and - buttons keep it");
    require(top == 999.0 && floor == 20.0 && atTop == 0 && atFloor == 0, "the wheel stops at the ends of the range");
    require(sideways == 121.0 && reversed == 120.0, "a sideways or reversed wheel moves the way other sliders do");
    require(pressed == 120.0, "the wheel does nothing while a button is held");

    // A trackpad sends many small movements: they add up to a step instead of each being one.
    from(120.0);
    std::array<double, 5> smooth{};
    for (auto& reached : smooth) reached = turn(0, 5.0f / 256.0f, false, true);
    const double turnedBack = turn(0, -5.0f / 256.0f, false, true);
    std::cout << "tempo wheel, small movements:";
    for (const double reached : smooth) std::cout << ' ' << reached;
    std::cout << ", back " << turnedBack << '\n';
    require(smooth[2] == 120.0 && smooth[3] == 121.0 && smooth[4] == 121.0 && turnedBack == 121.0, "four quarter steps make one step");
    from(120.0);
    double pixels = 0.0;
    for (int i = 0; i < 40; ++i) pixels = turn(0, 0.5f / 256.0f, false, true);   // not exact in binary, so the parts fall just short of one
    for (int i = 0; i < 3; ++i) turn(0, 5.0f / 256.0f, true, true);
    const double ctrlLetGo = turn(0, 5.0f / 256.0f, false, true);
    for (int i = 0; i < 2; ++i) turn(0, 5.0f / 256.0f, false, true);
    leave();
    const double cameBack = turn(0, 5.0f / 256.0f, false, true);
    std::cout << "tempo wheel, forty pixels " << pixels << ", Ctrl let go part way " << ctrlLetGo << ", left and came back " << cameBack << '\n';
    require(pixels == 121.0, "forty pixels of scrolling make one step");
    require(ctrlLetGo == 121.0, "part of a step with Ctrl held is not carried into a whole BPM");
    require(cameBack == 121.0, "and leaving the field drops it");
#if JUCE_WINDOWS
    from(120.0);
    double twelfths = 0.0;
    for (int i = 0; i < 12; ++i) twelfths = turn(0, 5.0f / 256.0f);
    std::cout << "tempo wheel, twelve twelfths of a notch " << twelfths << '\n';
    require(twelfths == 121.0, "a notch sent in twelve parts is one BPM");
    // A wheel that reports parts of a notch, and two notches that arrive as one event.
    from(120.0);
    double quarters = 0.0;
    for (int i = 0; i < 4; ++i) { require(i == 0 || quarters == 120.0, "part of a notch changes nothing yet"); quarters = turn(0, notch * 0.25f); }
    const double both = turn(0, notch * 2.0f);
    std::cout << "tempo wheel, four quarter notches " << quarters << ", then two notches at once " << both << '\n';
    require(quarters == 121.0 && both == 123.0, "parts of a notch add up, and two at once count as two");
#endif
    from(120.0);
    ui::wheelMovesControls = false;
    const double locked = turn(0, notch);
    ui::wheelMovesControls = true;
    require(locked == 120.0 && changes == 0, "the wheel leaves the tempo alone when the Appearance option is off");
    field->setEnabled(false);
    const double disabled = turn(0, notch);
    field->setEnabled(true);
    require(disabled == 120.0, "and while the field is disabled");
    std::cout << "PASS: tempo wheel\n";
}
static void tempoControls() {
    TopBar bar;
    bar.setSize(1400, TopBar::height);
    int last = -1, changes = 0;
    bar.onTempoChanged = [&](int bpm) { last = bpm; ++changes; };
    auto* down = namedButton(bar, "Tempo nudge down");
    auto* up = namedButton(bar, "Tempo nudge up");
    auto* tap = namedButton(bar, "Tap tempo");
    require(down != nullptr && up != nullptr && tap != nullptr, "the top bar has Tap and nudge buttons");
    require(down->isShowing() || down->isVisible(), "the nudge buttons are visible");
    bar.setTempo(120);
    clickButton(*up);
    require(last == 121 && bar.tempoValue() == 121, "the + button raises the tempo by one");
    clickButton(*down); clickButton(*down);
    require(last == 119 && bar.tempoValue() == 119, "the - button lowers it by one");
    bar.setTempo(20);
    changes = 0; clickButton(*down);
    require(bar.tempoValue() == 20 && changes == 0, "the tempo cannot go below 20");
    bar.setTempo(999);
    changes = 0; clickButton(*up);
    require(bar.tempoValue() == 999 && changes == 0, "the tempo cannot go above 999");
    bar.setTempo(45);
    require(bar.tempoValue() == 45, "a slow tempo below the old 60 limit is accepted");
    bar.setTempo(174);
    changes = 0; clickButton(*tap);
    require(changes == 0 && bar.tempoValue() == 174, "a single tap does not change the tempo");
    std::cout << "PASS: tempo range 20-999, Tap and nudge buttons\n";
}

// ---- More... ----------------------------------------------------------------------------------
static void moreListContents() {
    TopBar bar;
    bar.setSize(1400, TopBar::height);
    alien::views::Id chosen;
    bar.onViewSelected = [&](alien::views::Id view) { chosen = view; };
    auto* more = ::moreList(bar);
    require(more != nullptr, "the More... list is there");
    juce::StringArray items;
    for (int i = 0; i < more->getNumItems(); ++i) items.add(more->getItemText(i));
    require(items == juce::StringArray({"Drums", "Audio lab", "Plugins"}), "More... lists Drums, Audio lab and Plugins, and no longer Arrange");
    const std::array<alien::views::Id, 3> opens{alien::views::drums, alien::views::audioLab, alien::views::plugins};
    for (int i = 0; i < 3; ++i) {
        chosen = {};
        more->setSelectedItemIndex(i, juce::sendNotificationSync);
        require(chosen == opens[static_cast<std::size_t>(i)], "each More... entry opens the same view it always did");
    }
    bar.setActiveView(alien::views::drums);
    require(more->getText() == "Drums", "the list shows Drums while Drums is open");
    for (auto* b : viewButtons(bar)) require(!b->getToggleState(), "and no view button is lit");
    bar.setActiveView(alien::views::plugins);
    require(more->getText() == "Plugins", "and Plugins while the Plugins view is open");
    bar.setActiveView(alien::views::song);
    require(more->getSelectedId() == 0, "opening the Song clears the More... list");
    bar.setActiveView(alien::views::pianoRoll);
    require(more->getSelectedId() == 0, "and so does opening the Piano Roll");
    bar.setActiveView(alien::views::drums); bar.setActiveView({});
    require(more->getSelectedId() == 0, "and so does showing the devices");
    std::cout << "PASS: More... holds Drums, Audio lab and Plugins\n";
}

// ---- the switch ---------------------------------------------------------------------------------
static void songModeSwitch() {
    TopBar bar;
    bar.setSize(1400, TopBar::height);
    auto* button = named(bar, "Song mode");
    require(button != nullptr && button->getButtonText() == "Song mode", "there is a Song mode button");
    require(!button->getToggleState() && !bar.isSongMode(), "it starts off");
    require(button->getTooltip().isNotEmpty(), "and explains itself in a tooltip");
    std::vector<bool> events;
    bar.onSongModeToggled = [&](bool on) { events.push_back(on); };
    clickButton(*button);
    require(events == std::vector<bool>{true} && bar.isSongMode() && button->getToggleState(), "a click turns it on and says so");
    clickButton(*button);
    require(events == std::vector<bool>{true, false} && !bar.isSongMode(), "another turns it off");
    bar.setSongMode(true);
    require(bar.isSongMode() && events.size() == 2, "setSongMode lights the button without sending the click again");
    bar.setSongMode(false);
    require(!bar.isSongMode() && events.size() == 2, "and unlights it the same way");
    std::cout << "PASS: Song mode button\n";
}

// ---- layout ---------------------------------------------------------------------------------------
static void layout() {
    for (const int width : {960, 1179, 1180, 1320, 1439, 1440, 1600, 1920, 2560, 3840}) {
        TopBar bar;
        bar.setSize(width, TopBar::height);
        std::vector<juce::Component*> shown;
        for (auto* child : bar.getChildren()) if (child->isVisible() && child->getWidth() > 0) shown.push_back(child);
        for (auto* c : shown) {
            require(c->getX() >= 0 && c->getRight() <= width && c->getY() >= 0 && c->getBottom() <= TopBar::height, "every control stays inside the bar");
            if (dynamic_cast<juce::TextButton*>(c) == nullptr && dynamic_cast<juce::ComboBox*>(c) == nullptr) continue;
            for (auto* other : shown) {
                if (other == c || (dynamic_cast<juce::TextButton*>(other) == nullptr && dynamic_cast<juce::ComboBox*>(other) == nullptr)) continue;
                require(!c->getBounds().intersects(other->getBounds()), "and no two buttons overlap");
            }
        }
        const auto views = viewButtons(bar);
        require(views.size() == 5, "five view buttons at every width");
        for (auto* b : views) require(b->getWidth() >= 50 && b->getHeight() >= 24, "each one stays big enough to click");
        auto* button = named(bar, "Song mode");
        auto* more = ::moreList(bar);
        auto* rack = named(bar, "Show Rack view");
        auto* metronome = named(bar, "Metronome");
        auto* options = named(bar, "Recording options");
        auto* record = named(bar, "Record MIDI");
        require(rack && metronome && options && record, "the Rack and recording controls are present");
        require(metronome->getX() >= rack->getRight() + 8 && options->getX() >= metronome->getRight() + 6
                && record->getX() >= options->getRight() + 6,
                "the metronome is separated from the Rack background and recording controls");
        require(button != nullptr && more != nullptr && button->getWidth() >= 90 && !button->getBounds().intersects(more->getBounds()),
                "Song mode sits beside More... with room to read");
        // Six buttons must not squeeze the transport: it is what shows the bar, beat and tempo.
        int displayWidth = 0;
        for (auto* c : shown) if (dynamic_cast<ui::TransportDisplay*>(c) != nullptr) displayWidth = c->getWidth();
        std::cout << "  width " << width << ": transport display " << displayWidth << " px\n";
        require(displayWidth >= (width < 1180 ? 136 : 200), "the transport display keeps its room");
    }
    std::cout << "PASS: the top bar fits from 960 to 3840 pixels\n";
}

#include "ApplicationToolbarTests.h"
#include "DetachableViewTests.h"
#include "PresetBrowserTests.h"
#include "SynthSkinTests.h"
#include "SynthPageSwitchTests.h"
#include "CropCircleTests.h"
#include "DebrisFieldTests.h"
#include "SoundSkinTests.h"
#include "TractorBeamTests.h"
#include "SampleBrowserTests.h"
#include "WindowLayoutTests.h"
#include "ProgressionEditorTests.h"

static void randomizeScaleEditorChecks() {
    alien::PianoRollEditor editor;
    editor.setSize(960, 500);
    alien::PianoRollPattern pattern;
    const auto id = pattern.add(65, 8, 3, .5f);
    editor.setPattern(pattern);
    editor.setSelection(std::array{id});
    editor.setProjectScaleContext({true, 0, alien::ScaleType::major}, 1);
    const auto find = [&](const char* name) -> juce::Component* {
        for (auto* child : editor.getChildren()) if (child->getName() == name) return child;
        require(false, "randomize control is accessible");
        return nullptr;
    };
    auto* tools = dynamic_cast<juce::ComboBox*>(find("Piano roll processing tool"));
    auto* open = dynamic_cast<juce::TextButton*>(find("Open piano roll processing settings"));
    auto* apply = dynamic_cast<juce::TextButton*>(find("Apply piano roll processing"));
    auto* scale = dynamic_cast<juce::ToggleButton*>(find("Randomize follow project scale"));
    require(tools && open && apply && scale, "randomize exposes the expected controls");
    tools->setSelectedId(3, juce::sendNotificationSync);
    clickButton(*open);
    auto* range = dynamic_cast<juce::Slider*>(find("Randomize pitch semitones"));
    require(range != nullptr, "randomize exposes the pitch range");
    require(scale->isVisible() && !scale->getToggleState() && !scale->getBounds().intersects(apply->getBounds()),
            "project scale is opt-in and fits beside Apply");
    range->setValue(1, juce::sendNotificationSync);
    clickButton(*scale);
    editor.setProjectScaleContext({true, 6, alien::ScaleType::majorPentatonic}, 1);
    clickButton(*apply);
    require(editor.getPattern().find(id)->pitch == 66 && !editor.isProcessingPanelOpen(),
            "Apply uses the latest project scale and the selected pitch range");
    editor.undo();
    require(alien::samePianoRollPattern(editor.getPattern(), pattern), "one Undo restores the original note");
}

// REQ-39: Simple hides the clock source and the nudges, and keeps a clock source in use in view.
static void simpleMode() {
    for (const int width : {960, 1600}) {
        TopBar bar;
        bar.setSize(width, TopBar::height);
        auto* toggle = named(bar, "Simple mode");
        juce::ComboBox* sync = nullptr;
        for (auto* child : bar.getChildren())
            if (auto* c = dynamic_cast<juce::ComboBox*>(child); c != nullptr && c->getItemText(0).startsWith("Sync")) sync = c;
        auto* down = named(bar, "Tempo nudge down");
        auto* up = named(bar, "Tempo nudge up");
        auto* tap = named(bar, "Tap tempo");
        require(toggle && sync && down && up && tap, "the switch and the clock controls are present");
        require(!toggle->getToggleState() && sync->isVisible() && down->isVisible() && up->isVisible(), "a new bar is in Pro mode");
        std::optional<bool> asked;
        bar.onSimpleToggled = [&](bool on) { asked = on; };
        clickButton(*toggle);
        require(asked && *asked, "the switch asks for Simple mode");
        bar.setSimple(true);
        require(toggle->getToggleState() && !sync->isVisible() && !down->isVisible() && !up->isVisible() && tap->isVisible(),
                "Simple hides the clock source and the nudges");
        require(tap->getX() == toggle->getRight() + 6, "and leaves no gap");
        bar.setSyncSource(1);
        require(sync->isVisible() && !sync->getBounds().intersects(tap->getBounds()), "a clock source in use stays in view");
        bar.setSyncSource(0);
        require(!sync->isVisible(), "Internal goes out of view again");
        bar.setSimple(false);
        require(sync->isVisible() && down->isVisible() && up->isVisible() && sync->getX() == toggle->getRight() + 6,
                "Pro shows them all again");
    }
    std::cout << "PASS: Simple mode on the top bar\n";
}

int main(int argc,char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    viewModes();
    viewSwitch();
    moreListContents();
    songModeSwitch();
    typedTempo();
    tempoControls();
    tempoDrag();
    tempoWheel();
    simpleMode();
    ::layout();
    progressionEditorChecks(argc > 2 ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]) : juce::File{});
    randomizeScaleEditorChecks();
    applicationToolbarChecks();
    presetBrowserChecks();
    synthskin::checks();
    synthskin::pageSwitchChecks();
    synthskin::cropCircleChecks();
    debristest::checks();
    beamskin::checks();
    synthskin::soundSkinChecks(alien::Waveform::pulse, "beacon");
    synthskin::soundSkinChecks(alien::Waveform::unison, "formation");
    synthskin::soundSkinChecks(alien::Waveform::fm, "binarypulsar");
    synthskin::soundSkinChecks(alien::Waveform::additive, "monolith");
    synthskin::soundSkinChecks(alien::Waveform::string, "cropline");
    synthskin::soundSkinChecks(alien::Waveform::drum, "saucerdrum");
    sampleBrowserChecks();
    windowLayoutChecks();
    restoredDetachedLayoutChecks();
    detachableViewChecks();
    detachedTypingChecks();
    if(argc>1)renderToolbarPreview(juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]));
    std::cout << "All Song flow tests passed\n";
    return 0;
}
