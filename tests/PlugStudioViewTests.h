#pragma once
#include "PlugStudioView.h"
// REQ-21: the Plug Studio window. Dropping tools and blocks, the Delete key, and the Audition button.
static void plugStudioViewChecks() {
    std::function<void(juce::Component&, const std::function<void(juce::Component&)>&)> each = [&](juce::Component& c, const std::function<void(juce::Component&)>& visit) {
        for (auto* child : c.getChildren()) { visit(*child); each(*child, visit); }
    };
    alien::PlugStudioView view([](const alien::user_device::Device&) { return juce::String(); });
    int plays = 0, starts = 0, stops = 0, blocks = 0;
    juce::String refusal;
    view.setAudition({[&](const alien::user_device::Device& device, bool starting) {
                          ++plays; if (starting) ++starts;
                          blocks = static_cast<int>(device.rack.effects.size());
                          return refusal;
                      },
                      [&] { ++stops; }});
    const auto button = [&](const juce::String& text) {
        juce::TextButton* found = nullptr;
        each(view, [&](juce::Component& c) { if (auto* b = dynamic_cast<juce::TextButton*>(&c); b && b->getButtonText() == text) found = b; });
        return found;
    };
    // The names on the canvas, top to bottom ("1. Alien EQ").
    const auto names = [&] {
        juce::StringArray list;
        each(view, [&](juce::Component& c) { if (auto* l = dynamic_cast<juce::Label*>(&c); l && l->getText().substring(1, 3) == ". ") list.add(l->getText()); });
        return list;
    };
    require(button("Audition") != nullptr && !button("Audition")->isEnabled(), "an empty canvas has nothing to audition");
    view.dropped("tool:0", 0);
    view.dropped("tool:1", 0);
    require(names().size() == 2 && names()[0].contains("Compressor") && names()[1].contains("EQ"), "a tool goes in the gap it is dropped in");
    view.dropped("block:0", 2);
    require(names()[0].contains("EQ") && names()[1].contains("Compressor"), "a block dropped below the last one goes last");
    view.dropped("block:1", 1);
    view.dropped("block:1", 2);
    view.dropped("something else", 0);
    require(names().size() == 2 && names()[0].contains("EQ"), "a block dropped where it was, or anything else, changes nothing");
    require(button("Audition")->isEnabled(), "now there is something to hear");
    refusal = "No track.";
    button("Audition")->onClick();
    require(!view.isAuditioning() && button("Audition") != nullptr, "a refused audition does not start");
    refusal = {};
    button("Audition")->onClick();
    require(view.isAuditioning() && starts == 2 && blocks == 2 && button("Stop") != nullptr, "Audition plays the device and offers Stop");
    const int before = plays;
    view.dropped("tool:0", 2);
    require(plays > before && blocks == 3 && starts == 2, "an edit is heard while it plays");
    button("Stop")->onClick();
    require(!view.isAuditioning() && stops == 1 && button("Audition") != nullptr, "Stop ends it");
    button("Audition")->onClick();
    refusal = "The track has gone.";
    view.dropped("tool:0", 0);
    require(!view.isAuditioning() && stops == 2, "an audition that can no longer play ends by itself");
    juce::Component* row = nullptr;
    each(view, [&](juce::Component& c) { if (auto* l = dynamic_cast<juce::Label*>(&c); l && l->getText().startsWith("1. ")) row = l->getParentComponent(); });
    const int count = names().size();
    require(row != nullptr && row->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)), "a block takes the Delete key");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(names().size() == count - 1, "and goes from the canvas");
    std::cout << "PASS: Plug Studio drags, deletes and auditions\n";
}
