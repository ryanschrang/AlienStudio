#pragma once
// DJ-06: what covers the DJ window while Learn is on. Click a control to pick it, then move a knob or hit a pad;
// right-click a control to remove its mapping.
#include "DjControlMap.h"
#include "DjControlRegistry.h"
#include "StudioTheme.h"
#include <functional>

namespace alien::dj::detail {

class LearnOverlay final : public juce::Component {
public:
    LearnOverlay(const controls::Registry& r, const controls::Map& m) : registry(r), map(m) {}
    std::function<void(const std::string&, int)> onPick, onForget;
    std::string selected;
    int selectedDeck{-1};

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colours::black.withAlpha(0.25f));
        for (const auto& t : registry.all()) {
            if (!t.component->isVisible()) continue;
            const auto area = getLocalArea(t.component, t.component->getLocalBounds()).toFloat().reduced(1.0f);
            if (mapped(t)) { g.setColour(ui::colours::accent.withAlpha(0.35f)); g.fillRect(area); }
            const bool picked = t.id == selected && t.deck == selectedDeck;
            g.setColour(picked ? ui::colours::warning : ui::colours::line);
            g.drawRect(area, picked ? 3.0f : 1.0f);
        }
    }
    void mouseDown(const juce::MouseEvent& e) override {
        for (const auto& t : registry.all()) {
            if (!t.component->isVisible() || !getLocalArea(t.component, t.component->getLocalBounds()).contains(e.getPosition())) continue;
            auto& action = e.mods.isPopupMenu() ? onForget : onPick;
            if (action) action(t.id, t.deck);
            return;
        }
    }
private:
    bool mapped(const controls::Target& t) const {
        for (const auto& b : map.all())
            if (b.id == t.id && (b.deck == t.deck || (b.deck == controls::deckFocused && t.deck >= 0))) return true;
        return false;
    }
    const controls::Registry& registry;
    const controls::Map& map;
};

}  // namespace alien::dj::detail
