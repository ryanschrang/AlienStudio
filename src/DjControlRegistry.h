#pragma once
// DJ-06: every DJ control by id, with a way to work it that does what the mouse would. MIDI and keys use this.
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::dj::controls {

struct Target {
    std::string id;
    int deck{-1};
    juce::Component* component{};
    std::function<void(bool)> press;   // a button: down, then up
    std::function<void(double)> set;   // a slider or knob, 0 to 1
    std::function<double()> get;
    bool continuous() const { return static_cast<bool>(set); }
};

class Registry {
public:
    const Target* find(const std::string& id, int deck) const {
        for (const auto& t : targets) if (t.deck == deck && t.id == id) return &t;
        return nullptr;
    }
    const std::vector<Target>& all() const noexcept { return targets; }

    // A click button. A disabled one does nothing; nor does one `ready` turns down.
    void button(std::string id, int deck, juce::Button& b, std::function<bool()> ready = {}) {
        targets.push_back({std::move(id), deck, &b, [&b, ready](bool down) {
            if (!down || !b.isEnabled() || (ready && !ready())) return;
            if (b.getClickingTogglesState()) b.setToggleState(!b.getToggleState(), juce::sendNotificationSync);
            else if (b.onClick) b.onClick();
        }, {}, {}});
    }
    // Held: onHold(true) while down.
    template <class Hold> void hold(std::string id, int deck, Hold& b) {
        targets.push_back({std::move(id), deck, &b, [&b](bool down) {
            if (b.onHold && (!down || b.isEnabled())) b.onHold(down);
        }, {}, {}});
    }
    // Fires when pressed and is told when let go (the hot cue pads).
    template <class Pad> void pad(std::string id, int deck, Pad& b) {
        targets.push_back({std::move(id), deck, &b, [&b](bool down) {
            if (!down) { if (b.onHold) b.onHold(false); }
            else if (b.isEnabled() && b.onClick) b.onClick();
        }, {}, {}});
    }
    void slider(std::string id, int deck, juce::Slider& s) {
        targets.push_back({std::move(id), deck, &s, {}, [&s](double v) {
            if (s.isEnabled()) s.setValue(s.getMinimum() + std::clamp(v, 0.0, 1.0) * (s.getMaximum() - s.getMinimum()), juce::sendNotificationSync);
        }, [&s] {
            return s.getMaximum() > s.getMinimum() ? (s.getValue() - s.getMinimum()) / (s.getMaximum() - s.getMinimum()) : 0.0;
        }});
    }
private:
    std::vector<Target> targets;
};

}  // namespace alien::dj::controls
