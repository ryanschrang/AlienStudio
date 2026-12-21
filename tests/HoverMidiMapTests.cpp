#include "HoverMidiMap.h"
#include <cstdlib>
#include <iostream>

using namespace alien;
namespace cm = alien::controller_map;
using Hover = HoverMidiMap::Hover;
using Listen = HoverMidiMap::Listen;

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

int main() {
    const Hover volume{cm::Kind::trackVolume, 2}, mute{cm::Kind::trackMute, 2}, pan{cm::Kind::trackPan, 3};
    std::vector<cm::Mapping> table;

    // Off by default: hovering does nothing and nothing is listened for.
    HoverMidiMap map;
    map.hover(volume);
    require(!map.enabled() && !map.hovered() && map.listen() == Listen::none, "off: a hover is ignored");
    require(!map.controlLearned(21, 100, table), "off: a control binds nothing");

    // On, nothing under the pointer: nothing to bind.
    map.setEnabled(true);
    require(map.enabled() && !map.hovered() && map.listen() == Listen::none, "on with nothing hovered listens for nothing");
    require(!map.controlLearned(21, 100, table), "no hovered control: a CC binds nothing");

    // Hover a fader: a CC binds it, a pad never does.
    map.hover(volume);
    require(map.listen() == Listen::cc, "a fader waits for a CC");
    require(!map.controlLearned(cm::noteCodeBase + 60, 100, table), "a pad hit does not map a fader");
    const auto first = map.controlLearned(2 * 128 + 21, 100, table);
    require(first && first->mapping.channel == 2 && first->mapping.controller == 21 && first->mapping.source == cm::Source::cc
            && first->mapping.target == cm::Target{cm::Kind::trackVolume, 100, -1, 0, {}} && first->hover.track == 2
            && !first->displacesOtherTarget && !first->replacesOldControl, "the CC drives the hovered track's volume");
    require(map.enabled() && map.hovered(), "the mode stays on after a mapping");
    table.push_back(first->mapping);

    // Hover a button: a CC or a note both work.
    map.hover(mute);
    require(map.listen() == Listen::any, "a button waits for any control");
    const auto pad = map.controlLearned(cm::noteCodeBase + 36, 100, table);
    require(pad && pad->mapping.source == cm::Source::note && pad->mapping.controller == 36 && pad->mapping.channel == 0
            && pad->mapping.target.kind == cm::Kind::trackMute, "a pad maps the hovered mute button");
    require(map.controlLearned(5, 100, table).has_value(), "a CC maps a button too");

    // Rebinding reports what it displaces: the same CC on another target, and the same target on another CC.
    map.hover(pan);
    const auto stolen = map.controlLearned(2 * 128 + 21, 101, table);
    require(stolen && stolen->displacesOtherTarget && !stolen->replacesOldControl, "taking a used CC says it moved from another target");
    map.hover(volume);
    const auto moved = map.controlLearned(7, 100, table);
    require(moved && moved->replacesOldControl && !moved->displacesOtherTarget, "mapping a mapped control to a new CC says the old one is replaced");

    // Leaving: only the control still hovered clears; a late exit from an old control keeps the new one.
    map.hover(pan);
    map.leave(volume);
    require(map.hovered() && map.hovered()->kind == cm::Kind::trackPan, "a late exit of another control keeps the hover");
    map.leave(pan);
    require(!map.hovered() && map.listen() == Listen::none, "leaving clears the hover");

    // Kinds the mode does not handle, and bad tracks, are refused; turning it off forgets the hover.
    map.hover({cm::Kind::scene, 0});
    map.hover({cm::Kind::trackVolume, -1});
    require(!map.hovered(), "only track volume, pan, mute and solo are hoverable");
    map.hover(volume);
    map.setEnabled(false);
    require(!map.hovered() && !map.controlLearned(9, 100, table), "turning the mode off drops the hover");

    // A full table refuses a new mapping.
    std::vector<cm::Mapping> full;
    for (std::size_t i = 0; i < cm::maxMappings; ++i) {
        cm::Mapping m; m.channel = static_cast<int>(i / 128); m.controller = static_cast<int>(i % 128); m.target = {cm::Kind::scene, 0, static_cast<int>(i % 4), 0, {}};
        full.push_back(m);
    }
    map.setEnabled(true);
    map.hover(volume);
    require(!map.controlLearned(15 * 128 + 127, 100, full), "a full table binds nothing");

    std::cout << "PASS: hover-to-map binds the hovered fader or button to the next CC or pad\n";
    return 0;
}
