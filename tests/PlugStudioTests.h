#pragma once
#include "DeviceAuditionBuild.h"
#include "PlugStudioModel.h"
static void deviceBuilderChecks();   // DeviceBuilderTests.h (EXT-01)
// REQ-21 slice 1: user devices and the Plug Studio model. A device is a named, coloured chain of stock effects with
// macros, saved to a file and inserted into a rack as one Undo step. Needs deviceEffect() from DeviceCommandTests.h.
// REQ-21: the device under construction is heard on its track, follows edits, and leaves nothing behind when it stops.
static void plugStudioAuditionChecks() {
    namespace ps = alien::plug_studio;
    const auto toolNamed = [](std::string_view id) {
        for (int i = 0; i < static_cast<int>(alien::stock::catalog.size()); ++i)
            if (std::string_view(alien::stock::catalog[static_cast<std::size_t>(i)].id) == id) return i;
        return -1;
    };
    ps::Model m;
    require(m.addTool(0) && m.addTool(1) && m.addTool(toolNamed("utility"), 1) && m.device().rack.effects[1].descriptionXml.contains("Utility"), "a tool goes in where it is dropped");
    require(m.remove(2) && m.remove(0) && m.blockCount() == 1, "fixture: a device of one Utility");
    require(m.setParameter(0, alien::stock::utility::gain, 0.0f), "fixture: turned right down");

    auto song = std::make_unique<alien::ArrangementPlayback>();
    alien::timeline::Region region; region.id = 1; region.row = 0; region.start = 0; region.length = 3840 * 8;
    song->timeline.regions.push_back(region);
    alien::PianoRollPattern held; held.add(69, 0, 32, 0.8f);
    song->clips[0][0].pattern = held;
    auto engine = std::make_unique<ToneEngine>(); engine->prepare(48000); engine->patternMode.store(2);
    require(engine->arrangementMailbox.publish(*song), "fixture: a Song with a note"); engine->playing.store(true);
    // The energy of the Song's first half second, from its start each time: the note does not last for all the checks below.
    const auto listen = [&] {
        std::array<float, 256> left{}, right{};
        double energy = 0.0;
        engine->timelineSeek.store(0);
        for (int block = 0; block < 94; ++block) {
            float* output[]{left.data(), right.data()};
            engine->audioDeviceIOCallbackWithContext(nullptr, 0, output, 2, 256, {});
            for (const float x : left) { require(std::isfinite(x), "finite output"); energy += static_cast<double>(x) * x; }
        }
        return energy;
    };
    listen();
    const double plain = listen();
    require(plain > 1.0e-3, "fixture: the note sounds");
    juce::String error;
    const auto start = [&](int track) {
        auto chain = alien::DeviceAuditionChain::build(m.device().rack, track, engine->deviceRate(), error);
        require(chain != nullptr, "the device can be auditioned");
        engine->deviceAudition.play(chain);
        listen();
        return chain;
    };
    auto other = start(1);
    require(std::abs(listen() / plain - 1.0) < 0.2, "an audition on another track leaves this one alone");
    auto chain = start(0);
    require(listen() < plain * 0.5, "the track plays through the device");
    require(m.setBypass(0, true) && chain->follow(m.device().rack), "an edit is followed without a new chain");
    listen();
    require(std::abs(listen() / plain - 1.0) < 0.2, "a bypassed block passes the track through");
    require(m.setBypass(0, false) && m.setWet(0, 0.0f) && chain->follow(m.device().rack), "so is the mix");
    listen();
    require(std::abs(listen() / plain - 1.0) < 0.2, "fully dry is the track as it is");
    require(m.setWet(0, 1.0f) && chain->follow(m.device().rack), "and back");
    listen();
    require(listen() < plain * 0.5, "it is heard again");
    require(m.mapMacro(0, 0, alien::stock::utility::gain, 0.0f, 0.0f) && m.setParameter(0, alien::stock::utility::gain, 0.9f) && chain->follow(m.device().rack), "a macro holds the gain down");
    listen();
    require(listen() < plain * 0.5, "a macro moves its parameter, as in an inserted device");
    require(m.addTool(0) && !chain->follow(m.device().rack), "another tool needs a new chain");
    chain->stop();
    listen();
    require(std::abs(listen() / plain - 1.0) < 0.2, "Stop gives the track back");
    alien::PluginRackState outside;
    juce::PluginDescription description; description.name = "Outside"; description.pluginFormatName = "VST3"; description.fileOrIdentifier = "C:/x/Outside.vst3";
    outside.effects.push_back(alien::PluginState{description.createXml()->toString(), {}});
    require(alien::DeviceAuditionChain::build(outside, 0, 48000, error) == nullptr && error.isNotEmpty(), "a hosted plugin is not auditioned");
    std::cout << "PASS: Plug Studio auditions a device on a track" << std::endl;
}

static void plugStudioChecks() {
    using alien::RackStage;
    namespace ud = alien::user_device;
    namespace ps = alien::plug_studio;
    const auto isNamed = [](const alien::PluginState& e, const char* name) { return e.descriptionXml.contains(name); };

    ps::Model m;
    require(m.saveProblem().contains("name") && !m.dirty(), "a new canvas needs a name");
    m.setName("Warm bus");
    require(m.saveProblem().contains("canvas is empty"), "and a tool");
    require(m.addTool(0) && m.addTool(1) && m.blockCount() == 2, "double-click adds the EQ and the compressor");
    require(!m.addTool(-1) && !m.addTool(9999), "an index that is not a tool is refused");
    for (int i = 0; i < static_cast<int>(alien::stock::catalog.size()); ++i)
        if (std::string_view(alien::stock::catalog[static_cast<std::size_t>(i)].id) == "external") require(!m.addTool(i), "outboard hardware is not a tool for a device");
    require(m.blockCount() == 2, "nothing was added by the refused ones");
    require(m.move(1, 0) && isNamed(m.device().rack.effects[0], "Compressor") && isNamed(m.device().rack.effects[1], "EQ"), "a block moves earlier");
    require(!m.move(0, 0) && !m.move(0, 5), "a move that goes nowhere is refused");
    require(m.setBypass(1, true) && m.device().rack.effects[1].bypass && m.setWet(0, 0.5f) && m.device().rack.effects[0].wet == 0.5f, "bypass and mix");
    require(!m.setWet(0, 2.0f), "a mix outside 0 to 1 is refused");
    m.setColour(0xffd9695f);
    require(m.device().colour == 0xffd9695f && m.saveProblem().isEmpty() && m.dirty(), "the device can be saved");

    const auto parameters = m.parameters(0);
    require(!parameters.empty(), "a stock tool lists its parameters");
    const auto firstParameter = parameters.front().id;
    require(m.mapMacro(2, 0, firstParameter) && m.isMapped(2, 0, firstParameter) && !m.mapMacro(2, 0, firstParameter), "a macro takes a parameter once");
    require(!m.mapMacro(2, 0, "no-such-parameter") && !m.mapMacro(8, 0, firstParameter) && !m.mapMacro(2, 9, firstParameter), "and only a real one on a real block");
    require(m.setMacroName(2, "Squeeze") && m.setMacroValue(2, 0.4f), "the macro is named and set");
    const auto secondParameter = m.parameters(1).front().id;
    require(m.mapMacro(3, 1, secondParameter), "another macro on the second block");

    // Per-block editor: a parameter set on a block is kept in its state and is one studio Undo step.
    {
        ps::Model e; e.setName("Edit"); e.addTool(1);
        const auto parameter = e.parameters(0).front();
        const float target = parameter.value > 0.5f ? 0.2f : 0.8f;
        const auto before = e.device();
        require(e.setParameter(0, parameter.id, target) && e.dirty(), "a block's parameter can be set");
        require(e.device().rack.effects[0].stateBase64.isNotEmpty() && e.device() != before, "the device holds the new setting");
        require(std::abs(e.parameters(0).front().value - target) < 0.01f, "the block reads back the value that was set");
        require(!e.setParameter(0, parameter.id, target), "setting the same value again changes nothing");
        require(!e.setParameter(0, parameter.id, 1.5f) && !e.setParameter(0, parameter.id, -0.1f) && !e.setParameter(5, parameter.id, 0.5f) && !e.setParameter(0, "no-such-parameter", 0.5f), "a bad value, block or parameter is refused");
        require(e.undo() && e.device() == before, "one studio Undo takes the setting back");
        require(e.setParameter(0, parameter.id, target), "the setting can be made again");
        const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("plug-studio-edit-test");
        folder.deleteRecursively();
        juce::File written; juce::String error;
        require(e.save(folder, written, error), "a device with an edited block saves");
        ps::Model reopened;
        require(reopened.load(written, error) && std::abs(reopened.parameters(0).front().value - target) < 0.01f, "it reopens with the edited setting");
        folder.deleteRecursively();
    }

    // Undo in the studio, and removing a block takes its macro targets with it.
    const auto beforeRemove = m.device();
    require(m.remove(1) && m.blockCount() == 1 && std::as_const(m.device().rack.macros)[3].targets.empty(), "removing a block drops its macro target");
    require(m.undo() && m.device() == beforeRemove, "Undo brings the block back");
    const auto beforeName = m.device();
    m.setName("Other");
    require(m.canUndo() && m.undo() && m.device() == beforeName, "a rename is undone");

    // Save and open.
    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-plug-studio-test");
    folder.deleteRecursively();
    juce::File written; juce::String error;
    require(m.save(folder, written, error) && written.existsAsFile() && written.getFileName() == "Warm bus" + juce::String(ud::extension) && !m.dirty(), "Save writes the device to the library folder");
    require(ps::Model::library(folder).size() == 1, "and the library lists it");
    ps::Model opened;
    require(opened.load(written, error) && opened.device().name == "Warm bus" && opened.device().colour == 0xffd9695f && opened.blockCount() == 2, "a saved device opens");
    const auto& o = opened.device().rack;
    require(isNamed(o.effects[0], "Compressor") && o.effects[0].wet == 0.5f && o.effects[1].bypass && !o.effects[0].bypass, "with its order, mix and bypass");
    require(o.effects[0].instanceId != m.device().rack.effects[0].instanceId, "the effects come back as new devices");
    require(std::as_const(o.macros)[2].name == "Squeeze" && std::as_const(o.macros)[2].value == 0.4f && std::as_const(o.macros)[2].targets.size() == 1
            && std::as_const(o.macros)[2].targets[0].instance == o.effects[0].instanceId && std::as_const(o.macros)[2].targets[0].parameterId == firstParameter, "and its macro on the same parameter");
    // Renaming and deleting saved devices.
    {
        ps::Model studio; juce::File other, renamed;
        require(studio.load(written, error) && studio.save(folder, written, error), "fixture: an open saved device");
        ps::Model second; second.addTool(0); second.setName("Other one");
        require(second.save(folder, other, error) && ps::Model::library(folder).size() == 2, "fixture: a second saved device");
        require(!studio.renameSaved(written, "   ", renamed, error) && error.contains("needs a name"), "a blank name is refused");
        require(!studio.renameSaved(written, juce::String::repeatedString("n", ud::maxNameChars + 1), renamed, error) && error.contains("at most"), "a long one too");
        require(!studio.renameSaved(written, "Other one", renamed, error) && error.contains("Another saved device") && written.existsAsFile(), "and the name of another device");
        require(second.load(other, error) && second.device().name == "Other one", "which is not overwritten");
        studio.setName("Draft"); studio.undo(); studio.setWet(0, 0.25f);
        require(studio.renameSaved(written, " Glue ", renamed, error) && renamed.getFileName() == "Glue" + juce::String(ud::extension) && renamed.existsAsFile() && !written.existsAsFile(),
                "Rename gives the file the new name");
        require(second.load(renamed, error) && second.device().name == "Glue" && second.blockCount() == 2 && second.device().rack.effects[0].wet == 0.5f, "and the device in it, which keeps its sound");
        require(studio.device().name == "Glue" && studio.device().rack.effects[0].wet == 0.25f && studio.dirty(), "the open device follows and keeps its unsaved edit");
        juce::File again;
        require(studio.save(folder, again, error) && again == renamed && ps::Model::library(folder).size() == 2, "so Save goes to the same file");
        require(studio.renameSaved(renamed, "GLUE", again, error) && again.existsAsFile() && ps::Model::library(folder).size() == 2
                && studio.device().name == "GLUE" && !studio.dirty(), "a change of case alone is a rename");
        require(second.load(other, error) && studio.renameSaved(other, "Third", other, error) && studio.device().name == "GLUE", "renaming another device leaves the open one alone");
        require(other.getFileNameWithoutExtension() == "Third" && other.existsAsFile() && ps::Model::library(folder).size() == 2, "and leaves no copy under the old name");
        const auto discard = [](const juce::File& f) { return f.deleteFile(); };
        require(!studio.removeSaved(again, [](const juce::File&) { return false; }, error) && error.contains("Could not delete") && !studio.dirty(), "a delete that fails is reported");
        require(studio.removeSaved(again, discard, error) && ps::Model::library(folder).size() == 1 && studio.blockCount() == 2 && studio.dirty(), "a deleted device stays open, unsaved");
        require(!studio.removeSaved(again, discard, error) && error.contains("no longer"), "deleting it twice is refused");
        require(!studio.renameSaved(again, "Gone", renamed, error) && error.contains("no longer"), "and so is renaming it");
        require(studio.save(folder, again, error) && again.existsAsFile(), "Save writes it again");
    }
    juce::String refusal;
    require(!ud::fromJson("not json", refusal) && refusal.contains("not an Alien Studio user device"), "a file that is not a device is refused");
    require(!ud::fromJson(ud::toJson(m.device()).replace("\"version\": 1", "\"version\": 99"), refusal) && refusal.contains("newer"), "a newer file is refused");
    require(!ud::fromJson(ud::toJson(m.device()).replace("\"effects\"", "\"fx\""), refusal) && refusal.contains("damaged"), "a damaged one too");
    ps::Model unnamed;
    unnamed.addTool(0);
    require(unnamed.saveProblem().contains("name") && !unnamed.save(folder, written, error), "a device with no name is not saved");

    // A third-party plugin cannot be in a device.
    {
        juce::PluginDescription outside;
        outside.name = "Outside"; outside.pluginFormatName = "VST3"; outside.fileOrIdentifier = "C:/x/Outside.vst3"; outside.isInstrument = false;
        ud::Device device;
        device.name = "Mixed";
        device.rack.effects.push_back(alien::PluginState{outside.createXml()->toString(), {}});
        require(ud::problem(device).contains("not one of Alien Studio's own effects"), "a VST3 block is refused");
    }

    // Inserting: the device's effects go on the end of the rack as new devices, its macro on the first free knob.
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    require(commands.execute(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Existing")}).changed, "fixture: an effect on track 0");
    require(commands.execute(cmd::RenameRackMacro{RackStage::track, 0, 0, "Taken"}).changed, "fixture: macro 1 is in use");
    c.markAsNewBaseline();
    const auto before = c.document();
    int captures = 0, rebuilds = 0;
    const auto result = ud::insert(c, RackStage::track, 0, opened.device(), [&] { ++captures; }, [&] { ++rebuilds; });
    const auto& rack = c.document().tracks[0].plugins;
    require(result.ok && result.changed && captures == 1 && rebuilds == 1 && c.undoLabel() == ud::undoLabel, "a device inserts as one named step");
    require(rack.effects.size() == 3 && isNamed(rack.effects[0], "Existing") && isNamed(rack.effects[1], "Compressor") && isNamed(rack.effects[2], "EQ"), "its effects go after what the rack has");
    require(rack.effects[1].wet == 0.5f && rack.effects[2].bypass && rack.effects[1].instanceId != o.effects[0].instanceId, "with their mix and bypass, as new devices");
    require(std::as_const(rack.macros)[0].name == "Taken" && std::as_const(rack.macros)[1].name == "Squeeze" && std::as_const(rack.macros)[1].value == 0.4f
            && std::as_const(rack.macros)[1].targets.size() == 1 && std::as_const(rack.macros)[1].targets[0].instance == rack.effects[1].instanceId, "the macro lands on the first free knob, aimed at the new effect");
    require(c.undo() && alien::sameContent(before, c.document()), "one Undo takes the whole device out");
    require(c.redo() && c.document().tracks[0].plugins.effects.size() == 3, "and Redo puts it back");
    const auto twice = ud::insert(c, RackStage::track, 0, opened.device(), [] {}, [] {});
    require(twice.ok && c.document().tracks[0].plugins.effects.size() == 5
            && std::as_const(c.document().tracks[0].plugins.macros)[3].name == "Squeeze"
            && std::as_const(c.document().tracks[0].plugins.macros)[4].targets.size() == 1, "the same device inserts twice, on the next free knobs (it uses two)");
    {   // Slice 2: the whole device in one slot, saved with the project, bypassed and undone like any effect.
        const auto unchanged = c.document();
        const auto slot = ud::insertSlot(c, RackStage::track, 0, opened.device(), [] {}, [] {});
        const auto& effects = c.document().tracks[0].plugins.effects;
        require(slot.ok && slot.changed && effects.size() == 6 && effects[5].label == opened.device().name && ud::stockId(effects[5]) == "userdevice"
                && effects[5].valid() && c.undoLabel() == ud::undoLabel, "a device goes in as one named slot, as one step");
        const auto kept = effects[5];
        require(commands.execute(cmd::SetDeviceBypass{RackStage::track, 0, 5, true}).changed && c.document().tracks[0].plugins.effects[5].bypass
                && c.undo(), "the slot bypasses like any effect");
        alien::SessionProjectData reopened; juce::String why;
        require(alien::parseSessionProject(alien::serializeSessionProject(alien::toProjectData(c.document())), reopened, why)
                && reopened.plugins[0].effects.size() == 6 && reopened.plugins[0].effects[5] == kept, "and reopens with the project");
        juce::String error;
        juce::PluginDescription description; description.loadFromXml(*juce::parseXML(kept.descriptionXml));
        auto processor = alien::instantiateStock(description, kept, false, error);
        require(processor != nullptr, "the saved slot makes its processor");
        auto& made = static_cast<alien::stock::UserDeviceEffect&>(*processor);
        require(made.tool(0) != nullptr && made.tool(1) != nullptr && made.tool(2) == nullptr && made.deviceName() == opened.device().name
                && made.parameters.getParameter("macro3")->getName(64) == "Squeeze", "with both tools and the macro on its own knob");
        require(c.undo() && alien::sameContent(unchanged, c.document()), "one Undo takes the slot out");
        auto nested = ud::fromRack(c.document().tracks[0].plugins, "Nested");
        nested.rack.effects = {kept};
        require(ud::problem(nested).isNotEmpty(), "a device cannot hold a device");
    }
    require(!ud::insert(c, RackStage::track, 0, ud::Device{}, [] {}, [] {}).ok, "an empty device is refused");
    require(!ud::insert(c, RackStage::bus, 99, opened.device(), [] {}, [] {}).ok, "a rack that is not there is refused");
    folder.deleteRecursively();
    plugStudioAuditionChecks();
    deviceBuilderChecks();
    std::cout << "PASS: Plug Studio builds, saves and inserts a user device" << std::endl;
}
