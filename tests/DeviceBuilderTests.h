#pragma once
#include "PlugStudioModel.h"
#include "PlugStudioView.h"
// EXT-01: wiring a user device: the studio's edits, the file, the slot in a project, and the patch view.
// Needs plugStudioChecks' helpers (require) and DeviceAuditionBuild.h.
static void deviceBuilderChecks() {
    namespace ud = alien::user_device;
    namespace ps = alien::plug_studio;
    namespace w = alien::stock::wiring;
    using alien::RackStage;
    const auto toolNamed = [](std::string_view id) {
        for (int i = 0; i < static_cast<int>(alien::stock::catalog.size()); ++i)
            if (std::string_view(alien::stock::catalog[static_cast<std::size_t>(i)].id) == id) return i;
        return -1;
    };
    const auto named = [](const ps::Model& m, int block) { return alien::pluginDisplayName(m.device().rack.effects[static_cast<std::size_t>(block)]); };

    ps::Model m;
    m.setName("Wired");
    require(m.addTool(toolNamed("utility")) && m.addTool(toolNamed("limiter")), "fixture: two tools");
    require(!m.wired() && m.wires() == w::series(2), "a new device is a chain, which stands for these wires");
    require(!m.connect(1, 0) && m.connectProblem(1, 0).contains("loop") && !m.connect(0, 0) && !m.connect(0, 5) && !m.connect(w::output, 0)
            && !m.connect(w::input, 0) && !m.wired(), "a loop, a self wire, a missing block and a repeat are refused");
    require(m.connect(w::input, w::output) && m.wired() && m.wires().size() == 4, "a dry path: the device is now wired");
    require(m.setLevel(w::input, w::output, 0.5f) && !m.setLevel(w::input, w::output, 3.0f) && !m.setLevel(0, w::output, 0.5f), "a wire's level");
    require(m.undo() && m.wires().back().level == 1.0f && m.undo() && !m.wired(), "each is one studio Undo step");
    require(m.connect(w::input, w::output) && m.connect(0, w::output) && m.disconnect(0, 1) && m.connect(w::input, 1), "two tools side by side");
    require(!m.disconnect(0, 1), "a wire that is not there");

    // Reordering and removing keep each wire on the same two things.
    const auto joins = [&](const juce::String& from, const juce::String& to) {
        for (const auto& wire : m.wires()) {
            const auto a = wire.from < 0 ? juce::String("In") : named(m, wire.from);
            const auto b = wire.to < 0 ? juce::String("Out") : named(m, wire.to);
            if (a == from && b == to) return true;
        }
        return false;
    };
    const auto first = named(m, 0), second = named(m, 1);
    require(m.move(0, 1) && named(m, 1) == first && joins("In", first) && joins("In", second) && joins(first, "Out") && joins(second, "Out"), "a move keeps the wires");
    require(m.addTool(toolNamed("utility"), 0) && m.blockCount() == 3 && joins("In", second) && joins(first, "Out"), "so does a tool put in front");
    require(std::none_of(m.device().wires.begin(), m.device().wires.end(), [](const w::Wire& wire) { return wire.from == 0 || wire.to == 0; }), "which starts unwired");
    require(m.remove(0) && m.blockCount() == 2 && m.wires().size() == 5, "removing it leaves the others");
    require(m.remove(0) && joins("In", first) && joins(first, "Out") && m.wires().size() == 3, "a removed block takes its wires");
    require(m.undo() && m.blockCount() == 2, "and Undo brings them back");
    require(m.backToChain() && !m.wired() && m.wires() == w::series(2) && !m.backToChain() && m.undo() && m.wired(), "back to a chain, and Undo");

    // A device that does not reach Out cannot be saved.
    {
        ps::Model silent; silent.setName("Silent"); silent.addTool(toolNamed("utility"));
        require(silent.disconnect(0, w::output) && silent.saveProblem().contains("Out"), "nothing wired to Out is said");
        juce::String error;
        require(!ud::slotState(silent.device(), error) && ud::slotState(silent.device(), error, false).has_value(), "audition may still play it");
    }

    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-device-builder-test");
    folder.deleteRecursively();
    juce::File written; juce::String error;
    require(m.save(folder, written, error), "a wired device saves");
    ps::Model opened;
    require(opened.load(written, error) && opened.wired() && opened.device().wires == m.device().wires, "and opens with its wires");
    {   // A chain is still written as version 1, which older builds read.
        auto chain = opened.device(); chain.wired = false; chain.wires.clear();
        require(static_cast<int>(juce::JSON::parse(ud::toJson(chain))["version"]) == 1
                && static_cast<int>(juce::JSON::parse(written.loadFileAsString())["version"]) == 2, "only a wired device is version 2");
    }
    const auto refused = [&](const std::function<void(juce::DynamicObject&)>& damage, const char* what) {
        auto value = juce::JSON::parse(written.loadFileAsString());
        damage(*value.getDynamicObject());
        juce::String why;
        require(!ud::fromJson(juce::JSON::toString(value), why) && why.isNotEmpty(), what);
    };
    const auto wireAt = [](juce::DynamicObject& o, const char* key, const juce::var& v) {
        o.getProperty("wires").getArray()->getReference(0).getDynamicObject()->setProperty(key, v);
    };
    refused([&](auto& o) { wireAt(o, "from", 7); }, "a wire from a block that is not there");
    refused([&](auto& o) { wireAt(o, "from", "0"); }, "a wire end that is not a number");
    refused([&](auto& o) { wireAt(o, "level", 99.0); }, "a level out of range");
    refused([&](auto& o) { wireAt(o, "level", juce::var()); }, "a level that is missing");
    refused([&](auto& o) { o.removeProperty("wires"); }, "no wires at all");
    refused([&](auto& o) { o.getProperty("wires").getArray()->add(7); }, "a wire that is not an object");
    refused([&](auto& o) { auto* list = o.getProperty("wires").getArray(); list->add(list->getReference(0).clone()); }, "the same wire twice");
    refused([&](auto& o) { o.setProperty("version", 3); }, "a newer file");
    refused([&](auto& o) { o.setProperty("version", "2"); }, "a version that is not a number");
    folder.deleteRecursively();

    // Into a rack as one slot, saved with the project, and taken out by one Undo.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    require(!ud::insert(c, RackStage::track, 0, m.device(), [] {}, [] {}).ok, "Insert blocks is refused for a wired device");
    const auto before = c.document();
    require(ud::insertSlot(c, RackStage::track, 0, m.device(), [] {}, [] {}).ok && c.document().tracks[0].plugins.effects.size() == 1, "one slot");
    const auto kept = c.document().tracks[0].plugins.effects[0];
    alien::SessionProjectData reopened; juce::String why;
    require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(c.document())), reopened, why)
            && reopened.plugins[0].effects[0] == kept, "and reopens with the project");
    juce::PluginDescription description; description.loadFromXml(*juce::parseXML(kept.descriptionXml));
    auto processor = alien::instantiateStock(description, kept, false, why);
    require(processor != nullptr, "the saved slot makes its processor");
    const auto spec = static_cast<alien::stock::UserDeviceEffect&>(*processor).spec();
    require(spec.wired && spec.wires == m.device().wires, "wired as it was built");
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo takes it out");

    // The audition's slot follows a rewiring without a new chain.
    const auto rackOf = [&](const ud::Device& device) {
        auto state = ud::slotState(device, why, false);
        require(state.has_value(), "the device makes a slot");
        state->instanceId = 42;
        alien::PluginRackState rack; rack.effects.push_back(std::move(*state));
        return rack;
    };
    auto heard = alien::DeviceAuditionChain::build(rackOf(m.device()), 0, 48000, why);
    require(heard != nullptr && m.setLevel(w::input, w::output, 0.25f) && heard->follow(rackOf(m.device())), "audition follows");

    // The patch view.
    alien::PlugStudioView view([](const alien::user_device::Device&) { return juce::String(); });
    juce::StringArray items;
    std::function<void(int)> choose;
    view.menuLauncher = [&](juce::PopupMenu menu, std::function<void(int)> done) {
        items.clear();
        for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
            if (it.getItem().itemID > 0) items.add(juce::String(it.getItem().itemID) + ":" + it.getItem().text + (it.getItem().isTicked ? "*" : "") + (it.getItem().isEnabled ? "" : "-"));
        choose = std::move(done);
    };
    view.dropped("tool:" + juce::String(toolNamed("utility")), 0);
    view.dropped("tool:" + juce::String(toolNamed("limiter")), 1);
    view.showWiring(true);
    auto& patch = view.wiring();
    require(patch.box(w::input) && patch.box(0) && patch.box(1) && patch.box(w::output) && !patch.box(2), "a box for In, each block and Out");
    require(patch.box(w::input)->getX() < patch.box(0)->getX() && patch.box(0)->getX() < patch.box(1)->getX() && patch.box(1)->getX() < patch.box(w::output)->getX(), "a chain reads left to right");
    const auto pickItem = [&](int node, const juce::String& text) {
        patch.onMenu(node, *patch.box(node));
        for (const auto& item : items)
            if (item.fromFirstOccurrenceOf(":", false, false).upToFirstOccurrenceOf("*", false, false) == text) { choose(item.getIntValue()); return true; }
        return false;
    };
    require(pickItem(w::output, "In") && view.studio().wired(), "ticking In under Out adds the dry path");
    patch.onConnect(w::input, 1);
    require(view.studio().wires().size() == 5 && patch.picked() == std::optional<std::pair<int, int>>({w::input, 1}), "a drag wires two boxes and picks the wire");
    require(patch.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)) && view.studio().wires().size() == 4 && !patch.picked(), "Delete takes the picked wire away");
    patch.onConnect(1, 0);
    require(view.studio().wires().size() == 4, "a wire that would loop is not made");
    patch.onMenu(0, *patch.box(0));
    require(std::any_of(items.begin(), items.end(), [](const juce::String& s) { return s.contains("2. ") && s.endsWith("-"); }), "and its menu greys it");
    require(pickItem(0, "-6 dB") && std::abs(view.studio().wires().front().level - 0.501f) < 0.01f, "a level from the menu");
    require(pickItem(1, "Off") && view.studio().device().rack.effects[1].bypass, "a block is switched off from its box");
    require(pickItem(0, "Remove") && view.studio().blockCount() == 1 && !patch.box(1), "and removed");
    for (auto* child : view.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child); button && button->isVisible())
            require(view.getLocalBounds().contains(button->getBounds()) && button->getWidth() > 20, "every button fits in the window");
    if (const auto out = juce::SystemStats::getEnvironmentVariable("ALIEN_PATCH_SNAPSHOT", {}); out.isNotEmpty()) {
        view.dropped("tool:" + juce::String(toolNamed("limiter")), 1);
        view.dropped("tool:" + juce::String(toolNamed("utility")), 2);
        view.studio().connect(0, 1); view.studio().connect(1, w::output); view.studio().connect(w::input, 2); view.studio().connect(2, w::output);
        view.studio().setLevel(2, w::output, 0.5f);
        view.showWiring(false); view.showWiring(true);
        juce::FileOutputStream stream{juce::File(out)};
        stream.setPosition(0); stream.truncate();
        juce::PNGImageFormat().writeImageToStream(view.createComponentSnapshot(view.getLocalBounds()), stream);
    }
    view.showWiring(false);
    require(view.studio().blockCount() >= 1, "back to the list");
    std::cout << "PASS: the device builder wires, saves, inserts and shows a user device" << std::endl;
}
