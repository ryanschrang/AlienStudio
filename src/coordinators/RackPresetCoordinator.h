#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../CommandEngine.h"
#include "../DeviceAuditionBuild.h"
#include "../PlugStudioView.h"
#include "../PluginPanel.h"
#include "../ProjectController.h"
#include "../RackPreset.h"
#include "../SidechainCommands.h"
#include "../StudioTheme.h"
#include "../UiDialogs.h"
#include "../UserDevice.h"
#include "../WindowChrome.h"
#include <functional>
#include <memory>
#include <optional>
#include <utility>

namespace alien {

// UISCALE-08: the Plugins page's Rack preset menu, moved out of MainComponent.h: saving and loading FX rack presets
// (RACK-01) and instrument rack presets (T2-02), and Plug Studio with its user devices (REQ-21). Loading and
// inserting are commands, one Undo step each. It owns the file dialog and the Plug Studio window.
class RackPresetCoordinator final {
public:
    struct Host {
        std::function<bool()> projectBusy;                             // a save, import or export is running
        std::function<int()> pluginTarget;                             // the rack the Plugins page shows, as the plug-in host numbers it
        std::function<std::pair<RackStage, int>()> pluginRackAddress;  // the same rack, as commands name it
        std::function<void()> capturePluginsForSave;                   // the plug-ins' current sound goes into the project, as a save does it
        std::function<void()> capturePlugins;                          // the same, always (before an Undo step)
        std::function<void()> restorePlugins;                          // the running plug-ins follow the project again
        std::function<void(bool all)> applyMacros;                     // send the project's macro values to the running plug-ins
        std::function<void()> refreshPlugins;                          // the Plugins page and the FX dock rebuild
        juce::Component* dialogParent{};                               // Plug Studio opens centred on it
        DeviceAudition* audition{};                                    // the engine's end of Plug Studio's Audition
        std::function<double()> deviceRate;                            // the rate the engine runs at
    };

    RackPresetCoordinator(ProjectController& projectController, PluginPanel& panel) : controller(projectController), pluginPanel(panel) {}
    ~RackPresetCoordinator() { masterReference.clear(); }

    Host host;
    bool plugStudioOpen() const noexcept { return plugStudioWindow != nullptr; }

    // RACK-01, T2-02: FX rack presets. Saving writes the shown rack's effects and macros, with the plugins' live state;
    // loading replaces them in one Undo step (rack_preset::load).
    static juce::File rackPresetFolder() {
        return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Alien Studio/Rack Presets");
    }
    void showRackPresetMenu() {
        if(projectBusy() || controller.isBusy()){pluginPanel.setStatus("Wait for the save, import or export to finish.");return;}
        const auto [stage, rack] = host.pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr) return;
        juce::PopupMenu menu;
        menu.addItem(1, "Save FX and macros as preset...", !state->effects.empty());
        // T2-02: a track's whole rack - instrument, layers, FX and macros - as one preset.
        if (stage == alien::RackStage::track)
            menu.addItem(3, "Save instrument rack as preset...", !state->instrument.descriptionXml.isEmpty() || !state->layers.empty());
        menu.addItem(2, "Load preset...", !controller.isTrackFrozen(host.pluginTarget()));
        menu.addSeparator();   // REQ-21: build a personal effect from the stock tools
        menu.addItem(4, "Plug Studio...");
        menu.addItem(5, "Save rack as user device...", !state->effects.empty());
        juce::WeakReference<RackPresetCoordinator> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&pluginPanel.rackPresetButton()), [safe](int id) {
            if (safe == nullptr) return;
            if (id == 1) safe->saveRackPreset();
            else if (id == 3) safe->saveInstrumentRackPreset();
            else if (id == 2) safe->chooseRackPreset();
            else if (id == 4) safe->openPlugStudio(std::nullopt);
            else if (id == 5) safe->openPlugStudioFromRack();
        });
    }
    // REQ-21 slice 1: Plug Studio. A resizable window to build a device from stock tools, save it to Documents/Alien Studio/
    // User Devices and insert it into the rack the Plugins page shows (one Undo step).
    void openPlugStudio(std::optional<alien::user_device::Device> start) {
        if (plugStudioWindow != nullptr) {
            if (start) if (auto* view = dynamic_cast<alien::PlugStudioView*>(plugStudioWindow->getContentComponent())) view->startFrom(std::move(*start));
            plugStudioWindow->toFront(true); return;
        }
        juce::WeakReference<RackPresetCoordinator> safe(this);
        auto* view = new alien::PlugStudioView([safe](const alien::user_device::Device& device) -> juce::String {
            if (safe == nullptr) return {};
            return safe->insertUserDevice(device, false);
        });
        view->setInsertBlocks([safe](const alien::user_device::Device& device) -> juce::String {
            return safe != nullptr ? safe->insertUserDevice(device, true) : juce::String{};
        });
        view->setAudition({[safe](const alien::user_device::Device& device, bool starting) {
                               return safe != nullptr ? safe->auditionDevice(device, starting) : juce::String("The project is closing.");
                           },
                           [safe] { if (safe != nullptr) safe->stopAudition(); }});
        if (start) view->startFrom(std::move(*start));
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned(view);
        options.dialogTitle = "Plug Studio";
        options.dialogBackgroundColour = alien::ui::colours::surface;
        options.componentToCentreAround = host.dialogParent;
        options.useNativeTitleBar = true;
        options.resizable = true;
        options.escapeKeyTriggersCloseButton = false;
        plugStudioWindow = alien::ui::launchThemedDialog(options);
    }
    // REQ-21: plays the shown track through the device being built, without touching the project. Asked again after every
    // edit and a few times a second. Answers why it cannot play.
    juce::String auditionDevice(const user_device::Device& device, bool starting) {
        if (host.audition == nullptr || !host.deviceRate) return "Audition is not available.";
        if (projectBusy()) return "Wait for the save, import or export to finish.";
        const auto& d = controller.document();
        if (starting) {
            const auto [stage, rack] = host.pluginRackAddress();
            if (stage != RackStage::track || rack < 0 || rack >= d.trackCount()) return "Show a track in the Plugins workspace to audition on it.";
            auditionTrack = d.trackId(TrackRole::session, rack);
            auditionChain.reset();
            auditionedDevice = {};
        }
        // EXT-01: a wired device is heard as the one slot Insert would make; a chain as its effects.
        if (!device.wired) auditionRack = device.rack;
        else if (!(device == auditionedDevice)) {
            juce::String why;
            auto state = user_device::slotState(device, why, false);
            if (!state) return why;
            state->instanceId = auditionSlotId;
            auditionRack = {};
            auditionRack.effects.push_back(std::move(*state));
        }
        auditionedDevice = device;
        const auto& rack = auditionRack;
        const int slot = d.trackSlot(auditionTrack, TrackRole::session);
        if (slot < 0) return "The track you were auditioning on is gone.";
        const double rate = host.deviceRate();
        if (auditionChain && auditionChain->track() == slot && auditionChain->rate() == rate
            && (rack == auditioned || auditionChain->follow(rack))) { auditioned = rack; return {}; }
        juce::String error;
        auto chain = DeviceAuditionChain::build(rack, slot, rate, error);
        if (!chain) return error;
        auditionChain = std::move(chain);
        auditioned = rack;
        host.audition->play(auditionChain);
        return {};
    }
    void stopAudition() {
        if (auditionChain) auditionChain->stop();   // it fades out where it is; the engine lets go of it with the next one
        auditionChain.reset();
    }
    void openPlugStudioFromRack() {
        host.capturePluginsForSave();
        const auto [stage, rack] = host.pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr || state->effects.empty()) { pluginPanel.setStatus("This rack has no effects to save as a device."); return; }
        auto device = alien::user_device::fromRack(*state, {});
        if (const auto why = alien::user_device::problem(device); why.isNotEmpty()) { pluginPanel.setStatus(why); return; }
        openPlugStudio(std::move(device));
    }
    juce::String insertUserDevice(const alien::user_device::Device& device, bool blocks = false) {
        if (projectBusy() || controller.isBusy()) return "Wait for the save, import or export to finish.";
        if (controller.isTrackFrozen(host.pluginTarget())) return "Unfreeze the track before changing its instrument or effects.";
        const auto [stage, rack] = host.pluginRackAddress();
        const auto capture = [this] { host.capturePlugins(); };
        const auto rebuild = [this] { host.restorePlugins(); };
        const auto result = blocks ? alien::user_device::insert(controller, stage, rack, device, capture, rebuild)
                                   : alien::user_device::insertSlot(controller, stage, rack, device, capture, rebuild);
        if (result.ok) host.applyMacros(false);
        host.refreshPlugins();
        const auto name = device.name.isEmpty() ? juce::String("the device") : device.name;
        const auto shape = blocks ? " (" + juce::String(device.rack.effects.size()) + " effects)" : juce::String(" (one slot)");
        if (result.ok) pluginPanel.setStatus("Inserted " + name + shape + ". One Undo removes it.");
        return result.ok ? "Inserted " + name + ". One Undo removes it." : result.error;
    }
    void saveRackPreset() {
        host.capturePluginsForSave();   // the plugins' current sound, not the state they were loaded with
        const auto [stage, rack] = host.pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (state == nullptr || state->effects.empty()) { pluginPanel.setStatus("This rack has no effects to save."); return; }
        const auto json = alien::rack_preset::toJson(alien::rack_preset::capture(*state));
        const auto folder = rackPresetFolder(); folder.createDirectory();
        rackPresetChooser = std::make_unique<juce::FileChooser>("Save FX rack preset", folder.getNonexistentChildFile("FX rack", alien::rack_preset::extension, false),
                                                                juce::String("*") + alien::rack_preset::extension);
        juce::WeakReference<RackPresetCoordinator> safe(this);
        rackPresetChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, json](const juce::FileChooser& chooser) {
                if (safe == nullptr || chooser.getResult() == juce::File{}) return;
                const auto file = chooser.getResult().withFileExtension(alien::rack_preset::extension);
                const bool ok = file.replaceWithText(json, false, false, nullptr);
                safe->pluginPanel.setStatus(ok ? "Saved the FX rack preset " + file.getFileNameWithoutExtension() + "." : "Could not write " + file.getFullPathName() + ".");
            });
    }
    void saveInstrumentRackPreset() {
        host.capturePluginsForSave();
        const auto [stage, rack] = host.pluginRackAddress();
        const auto* state = alien::sidechain_edit::rackOf(controller.document(), stage, rack);
        if (stage != alien::RackStage::track || state == nullptr || (state->instrument.descriptionXml.isEmpty() && state->layers.empty())) {
            pluginPanel.setStatus("This track has no instrument to save."); return;
        }
        const auto json = alien::instrument_preset::toJson(alien::instrument_preset::capture(*state));
        const auto folder = rackPresetFolder(); folder.createDirectory();
        rackPresetChooser = std::make_unique<juce::FileChooser>("Save instrument rack preset", folder.getNonexistentChildFile("Instrument rack", alien::instrument_preset::extension, false),
                                                                juce::String("*") + alien::instrument_preset::extension);
        juce::WeakReference<RackPresetCoordinator> safe(this);
        rackPresetChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [safe, json](const juce::FileChooser& chooser) {
                if (safe == nullptr || chooser.getResult() == juce::File{}) return;
                const auto file = chooser.getResult().withFileExtension(alien::instrument_preset::extension);
                const bool ok = file.replaceWithText(json, false, false, nullptr);
                safe->pluginPanel.setStatus(ok ? "Saved the instrument rack preset " + file.getFileNameWithoutExtension() + "." : "Could not write " + file.getFullPathName() + ".");
            });
    }
    void chooseRackPreset() {
        const auto folder = rackPresetFolder();
        rackPresetChooser = std::make_unique<juce::FileChooser>("Load FX rack preset", folder.isDirectory() ? folder : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
                                                                juce::String("*") + alien::rack_preset::extension);
        juce::WeakReference<RackPresetCoordinator> safe(this);
        rackPresetChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe](const juce::FileChooser& chooser) {
            if (safe != nullptr && chooser.getResult().existsAsFile()) safe->loadRackPreset(chooser.getResult());
        });
    }
    void loadRackPreset(const juce::File& file) {
        if(projectBusy() || controller.isBusy()){pluginPanel.setStatus("Wait for the save, import or export to finish.");return;}
        if(controller.isTrackFrozen(host.pluginTarget())){pluginPanel.setStatus("Unfreeze the track before changing its instrument or effects.");return;}
        if (file.getSize() > alien::instrument_preset::maxFileBytes) { pluginPanel.setStatus("That rack preset is too large to load."); return; }
        const auto text = file.loadFileAsString();
        if (alien::instrument_preset::isInstrumentPreset(text)) { loadInstrumentRackPreset(file, text); return; }
        if (file.getSize() > alien::rack_preset::maxFileBytes) { pluginPanel.setStatus("That FX rack preset is too large to load."); return; }
        juce::String error;
        const auto preset = alien::rack_preset::fromJson(text, error);
        if (!preset) { pluginPanel.setStatus(error); return; }
        const auto [stage, rack] = host.pluginRackAddress();
        const auto result = alien::rack_preset::load(controller, stage, rack, *preset, [this]{host.capturePlugins();}, [this]{host.restorePlugins();});
        if (result.ok) host.applyMacros(false);
        host.refreshPlugins();
        pluginPanel.setStatus(result.ok ? "Loaded the FX rack preset " + file.getFileNameWithoutExtension() + ": " + juce::String(preset->effects.size())
                                              + (preset->effects.size() == 1 ? " effect" : " effects") + " and its macros. One Undo puts the rack back." : result.error);
    }
    // T2-02: an instrument rack preset replaces the whole track rack, as one Undo step.
    void loadInstrumentRackPreset(const juce::File& file, const juce::String& text) {
        const auto [stage, rack] = host.pluginRackAddress();
        if (stage != alien::RackStage::track) { pluginPanel.setStatus("An instrument rack preset loads into a track; choose a track first."); return; }
        juce::String error;
        const auto preset = alien::instrument_preset::fromJson(text, error);
        if (!preset) { pluginPanel.setStatus(error); return; }
        const auto result = alien::instrument_preset::load(controller, rack, *preset, [this]{host.capturePlugins();}, [this]{host.restorePlugins();});
        if (result.ok) host.applyMacros(false);
        host.refreshPlugins();
        const auto layers = static_cast<int>(preset->layers.size());
        pluginPanel.setStatus(result.ok ? "Loaded the instrument rack preset " + file.getFileNameWithoutExtension()
                                              + (layers > 0 ? " with " + juce::String(layers) + (layers == 1 ? " layer" : " layers") : juce::String())
                                              + ". One Undo puts the track's rack back." : result.error);
    }

private:
    bool projectBusy() const { return host.projectBusy && host.projectBusy(); }

    ProjectController& controller;
    PluginPanel& pluginPanel;
    std::unique_ptr<juce::FileChooser> rackPresetChooser;
    std::shared_ptr<DeviceAuditionChain> auditionChain;
    PluginRackState auditioned;
    PluginRackState auditionRack;           // what the audition plays: the device's effects, or its one wired slot
    user_device::Device auditionedDevice;
    static constexpr std::uint64_t auditionSlotId = 0x0a11d1710;   // one id, so an edit follows instead of rebuilding
    TrackId auditionTrack{};
    juce::Component::SafePointer<juce::DialogWindow> plugStudioWindow;
    JUCE_DECLARE_WEAK_REFERENCEABLE(RackPresetCoordinator)
};

}  // namespace alien
