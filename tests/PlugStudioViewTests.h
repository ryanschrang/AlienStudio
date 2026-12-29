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
    // Manage: rename and delete saved devices.
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-plug-studio-manage-test");
    folder.deleteRecursively();
    alien::PlugStudioView studio([](const alien::user_device::Device&) { return juce::String(); }, [folder] { return folder; });
    juce::StringArray items; std::function<void(int)> choose; juce::String prompted;
    std::function<void(const juce::PopupMenu&, const juce::String&)> list = [&](const juce::PopupMenu& menu, const juce::String& path) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
            const auto& item = it.getItem();
            if (item.subMenu != nullptr) list(*item.subMenu, path + item.text + "/");
            else items.add(juce::String(item.itemID) + ":" + path + item.text);
        }
    };
    studio.menuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) { items.clear(); list(menu, {}); choose = std::move(done); };
    studio.textPrompt = [&](const juce::String&, const juce::String& initial, std::function<void(const juce::String&)> accept) { prompted = initial; accept("Bright"); };
    studio.discardFile = [](const juce::File& file) { return file.deleteFile(); };
    const auto press = [&](const juce::String& text) {
        juce::TextButton* found = nullptr;
        each(studio, [&](juce::Component& c) { if (auto* b = dynamic_cast<juce::TextButton*>(&c); b && b->getButtonText() == text) found = b; });
        require(found != nullptr, "the Plug Studio window has the button");
        require(found->getRight() <= studio.getWidth() && found->getWidth() > 0, "inside the window");
        found->onClick();
    };
    press("Manage...");
    require(items.size() == 1 && items[0].contains("No saved devices yet"), "with nothing saved, Manage says so");
    studio.dropped("tool:0", 0); studio.studio().setName("Warm"); press("Save");
    press("Manage...");
    require(items.size() == 2 && items[0] == "1:Warm/Rename..." && items[1].startsWith("2:Warm/Delete/Move \"Warm\" to the "), "each device has Rename, and Delete behind a second step");
    choose(0); choose(99);
    require(folder.getChildFile("Warm.aliendevice").existsAsFile(), "closing the menu changes nothing");
    choose(1);
    require(prompted == "Warm" && folder.getChildFile("Bright.aliendevice").existsAsFile() && !folder.getChildFile("Warm.aliendevice").existsAsFile()
            && studio.studio().device().name == "Bright", "Rename asks for the name and renames the file and the open device");
    press("Manage..."); choose(2);
    require(alien::plug_studio::Model::library(folder).isEmpty() && studio.studio().blockCount() == 1, "Delete takes the file away and leaves the canvas");
    folder.deleteRecursively();
    std::cout << "PASS: Plug Studio drags, deletes and auditions\n";
}
