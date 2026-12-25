// The view registry: views are found, shown and saved by a stable id, and where a view sits
// among the tabs is only the order it was registered in. No JUCE, window or audio device.
#include "ViewModes.h"
#include "ViewRegistry.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <set>
#include <string>
#include <vector>

using namespace alien;

static void require(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; std::exit(1); }
}

struct Panel { int tag{}; };

static void registerAndLookUp() {
    views::Registry<Panel> registry;
    Panel a{1}, b{2}, c{3};
    require(registry.size() == 0 && registry.idAt(0).empty() && registry.indexOf(views::steps) == -1, "an empty registry has no views");
    require(registry.add(views::steps, "16-step sequencer", a) && registry.add(views::rack, "Channel rack", b), "views register under their ids");
    require(registry.size() == 2 && registry.contains(views::steps) && registry.contains(views::rack), "registered views are found");
    require(registry.view(views::steps) == &a && registry.view(views::rack) == &b, "an id finds its own component");
    const auto* entry = registry.find(views::rack);
    require(entry != nullptr && entry->id == "rack" && entry->name == "Channel rack" && entry->view == &b, "an entry holds the id, the name shown and the component");

    // The same id twice, or no id, is refused and changes nothing.
    require(!registry.add(views::steps, "Again", c) && !registry.add({}, "Nameless", c), "a second view under one id, or an empty id, is refused");
    require(registry.size() == 2 && registry.view(views::steps) == &a && registry.find(views::steps)->name == "16-step sequencer",
            "a refused registration leaves the first one as it was");

    // Unknown ids: no index, no entry, no component, and never a crash.
    for (const views::Id unknown : {views::Id{"nope"}, views::Id{}, views::Id{"Steps"}, views::Id{"steps "}, views::mixer}) {
        require(!registry.contains(unknown) && registry.indexOf(unknown) == -1 && registry.find(unknown) == nullptr && registry.view(unknown) == nullptr,
                "an id that is not registered is reported as absent");
    }
    require(registry.idAt(-1).empty() && registry.idAt(2).empty() && registry.idAt(1000).empty(), "a place outside the registered views has no id");

    // An id copied out of a temporary string still finds its view: the registry keeps its own copy.
    views::Registry<Panel> owned;
    { std::string built = std::string("pia") + "noRoll"; require(owned.add(built, "Piano roll", c), "a built id registers"); }
    require(owned.view(views::pianoRoll) == &c && owned.idAt(0) == views::pianoRoll, "and is found after the string it came from is gone");
}

// Ids, not positions, identify a view: the same ids registered in another order give other positions and the same views.
static void orderIsIndependentOfIds() {
    std::vector<Panel> panels(views::legacyTabOrder.size());
    for (std::size_t i = 0; i < panels.size(); ++i) panels[i].tag = static_cast<int>(i);

    views::Registry<Panel> asShipped, reversed;
    for (std::size_t i = 0; i < panels.size(); ++i)
        require(asShipped.add(views::legacyTabOrder[i], "name", panels[i]), "every shipped view registers");
    for (std::size_t i = panels.size(); i-- > 0;)
        require(reversed.add(views::legacyTabOrder[i], "name", panels[i]), "and registers in the opposite order too");

    int place = 0;
    for (const auto& entry : asShipped) require(asShipped.indexOf(entry.id) == place++, "iteration follows registration order");
    for (std::size_t i = 0; i < panels.size(); ++i) {
        const auto id = views::legacyTabOrder[i];
        require(asShipped.indexOf(id) == static_cast<int>(i) && asShipped.idAt(static_cast<int>(i)) == id, "shipped order is the tab order users have always seen");
        require(reversed.indexOf(id) == static_cast<int>(panels.size() - 1 - i), "another order gives each view another position");
        require(asShipped.view(id) == reversed.view(id) && reversed.view(id) == &panels[i], "and the id still finds the same view");
        require(reversed.idAt(reversed.indexOf(id)) == id, "position and id map back and forth");
    }

    // An id handed out earlier stays valid while more views are registered (entries never move).
    views::Registry<Panel> growing;
    Panel first{}; std::vector<Panel> more(200);
    require(growing.add("first", "First", first), "the first view registers");
    const auto held = growing.idAt(0); const auto* entry = growing.find("first");
    for (std::size_t i = 0; i < more.size(); ++i) require(growing.add("view" + std::to_string(i), "n", more[i]), "many more register");
    require(held == "first" && growing.find("first") == entry && growing.size() == 201, "an id and entry taken earlier are still good");
}

// The ids are what settings store, so they must not change. Old settings held the tab number.
static void idsAreStable() {
    const std::vector<std::string> expected{"steps", "pianoRoll", "session", "mixer", "drums", "song", "audioLab", "plugins", "rack"};
    require(views::legacyTabOrder.size() == expected.size(), "nine views shipped with tab numbers");
    std::set<std::string> unique;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        require(views::idForLegacyIndex(static_cast<int>(i)) == expected[i], "an old tab number maps to the view that had it");
        unique.insert(std::string(views::legacyTabOrder[i]));
    }
    require(unique.size() == expected.size(), "no two views share an id");
    require(views::idForLegacyIndex(-1).empty() && views::idForLegacyIndex(9).empty() && views::idForLegacyIndex(1 << 30).empty(),
            "a number that was never a tab maps to no view");
    require(views::steps == "steps" && views::song == "song" && views::rack == "rack" && views::idForLegacyIndex(8) == views::rack
            && views::idForLegacyIndex(5) == views::song, "the Song was tab 5 and the Channel Rack tab 8");
}

// What the engine plays follows the view's id.
static void playbackFollowsTheId() {
    require(patternModeForView(views::steps, rackMode) == stepsMode && patternModeForView(views::pianoRoll, stepsMode) == sessionMode
            && patternModeForView(views::session, stepsMode) == sessionMode && patternModeForView(views::song, stepsMode) == songMode
            && patternModeForView(views::rack, stepsMode) == rackMode, "each playing view picks its own mode");
    for (const views::Id quiet : {views::mixer, views::drums, views::audioLab, views::plugins, views::Id{}, views::Id{"unknown"}})
        for (int mode = 0; mode <= 3; ++mode)
            require(!viewPlays(quiet) && patternModeForView(quiet, mode) == mode && patternModeForView(quiet, mode, true) == mode
                    && patternModeForView(quiet, mode, false, true) == mode, "a view that plays nothing, or no view, keeps the mode");
    static_assert(patternModeForView(views::rack, 0) == rackMode && patternModeForView(views::mixer, 2, true) == 2);
}

int main() {
    registerAndLookUp();
    orderIsIndependentOfIds();
    idsAreStable();
    playbackFollowsTheId();
    std::cout << "PASS: view registry (register, look up, unknown ids, order independent of ids, stable ids, old tab numbers)\n";
    return 0;
}
