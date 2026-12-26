#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../CommandEngine.h"
#include "../ControllerMapping.h"
#include "../HoverMidiMap.h"
#include "../MidiControllerMappings.h"
#include "../ParameterAutomation.h"
#include "../PluginMidiLearn.h"
#include "../ProjectController.h"
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace alien {

// UISCALE-08: binding MIDI controls by learning, moved out of MainComponent.h. Two ways share the audio thread's one
// learn slot: a plug-in window's Learn (arm, touch a control in the plug-in, move a MIDI control) and the Mixer's
// hover-to-map mode (REQ-23). Each binding is the MapController command, so it is one Undo step and saved with the
// project. The Session view's and the talkback's own learns are the host's; this class only asks for them to stop.
class MidiLearnCoordinator final {
public:
    struct Host {
        std::function<void()> cancelOtherLearns;                 // the Session view's controller learn and the talkback learn
        std::function<std::optional<std::pair<automation::ParameterTarget, juce::String>>()> lastTouchedParameter;   // from the plug-in host
        std::function<void(bool on)> showHoverMap;               // the Mixer shows the mode as on or off
        std::function<void(const juce::String&)> hoverStatus;    // the Mixer's hover-to-map status line
    };

    MidiLearnCoordinator(ProjectController& projectController, MidiControllerMappings& audioThreadLearn)
        : controller(projectController), learnInput(audioThreadLearn) {}

    Host host;

    bool pluginLearnArmed() const noexcept { return pluginLearn.armed(); }
    bool pluginLearnArmedFor(std::uint64_t instance) const noexcept { return pluginLearn.armed() && pluginLearn.instance() == instance; }
    bool hoverMapEnabled() const noexcept { return hoverMap.enabled(); }
    // The pointer went over, or left, a Mixer control while hover-to-map is on.
    void hover(controller_map::Kind kind, int track, bool inside) {
        if (inside) hoverMap.hover({kind, track}); else hoverMap.leave({kind, track});
        armHoverMap();
    }

    // Direct plug-in MIDI learn (from a plug-in window's bar): arm, touch a control in that plug-in, move a MIDI
    // control. The capture comes from the audio thread's lock-free learn; the binding is the MapController command, so
    // it is one Undo step and saved with the project. Only one learn is armed at a time (the Session view's is dropped).
    static std::int64_t learnClockMs() { return static_cast<std::int64_t>(juce::Time::getMillisecondCounterHiRes()); }
    void armPluginMidiLearn(std::uint64_t instance) {
        stopHoverMap();
        host.cancelOtherLearns();
        learnInput.cancelLearn();
        pluginLearn.arm(learnClockMs(), instance);
        pluginLearnMessage = {}; pluginLearnName = {}; pluginLearnMessageInstance = instance;
    }
    void cancelPluginMidiLearn() {
        if (!pluginLearn.armed()) return;
        learnInput.cancelLearn();
        pluginLearn.cancel();
        pluginLearnMessage = "Learn cancelled";
    }
    void touchPluginMidiLearn(const alien::automation::ParameterTarget& target) {
        if (!pluginLearn.parameterTouched(target, learnClockMs())) return;
        if (const auto touched = host.lastTouchedParameter(); touched && touched->first == target) pluginLearnName = touched->second;
        learnInput.beginLearn(alien::MidiControllerMappings::Learn::cc);
    }
    const alien::controller_map::Mapping* pluginMappingOfLastTouched(std::uint64_t instance) {
        const auto touched = host.lastTouchedParameter();
        if (!touched || touched->first.instance != instance) return nullptr;
        return alien::controller_map::mappingFor(controller.document().controllerMappings,
            alien::controller_map::Target{alien::controller_map::Kind::pluginParameter, 0, -1, instance, touched->first.parameterId});
    }
    void clearPluginMidiLearn(std::uint64_t instance) {
        const auto* mapping = pluginMappingOfLastTouched(instance);
        if (mapping == nullptr) return;
        const auto result = alien::command::CommandEngine(controller).execute(alien::command::ClearControllerMapping{mapping->channel, mapping->controller, mapping->source});
        pluginLearnMessage = result.ok ? "Link cleared" : result.error;
        pluginLearnMessageInstance = instance;
    }
    juce::String pluginMidiLearnStatus(std::uint64_t instance) {
        if (pluginLearn.armed() && pluginLearn.instance() == instance)
            return pluginLearn.wantsControl() ? "Move a knob or fader for " + pluginLearnName.fromFirstOccurrenceOf(": ", false, false) + juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6"))
                                              : juce::String("Touch a control in this plug-in") + juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6"));
        if (pluginLearnMessage.isNotEmpty() && pluginLearnMessageInstance == instance) return pluginLearnMessage;
        if (const auto* m = pluginMappingOfLastTouched(instance)) {
            const auto touched = host.lastTouchedParameter();
            return touched->second.fromFirstOccurrenceOf(": ", false, false) + " linked to CC " + juce::String(m->controller) + ", channel " + juce::String(m->channel + 1);
        }
        return {};
    }
    // The main timer's part: what the audio thread learned since the last tick.
    void tick() { tickPluginMidiLearn(); tickHoverMap(); }
    void tickPluginMidiLearn() {
        if (!pluginLearn.armed()) return;
        if (pluginLearn.tick(learnClockMs())) {
            learnInput.cancelLearn();
            pluginLearnMessage = "Learn timed out";
            return;
        }
        if (!pluginLearn.wantsControl()) return;
        const int code = learnInput.takeLearned();
        if (code < 0) return;
        const auto instance = pluginLearn.instance();
        const auto name = pluginLearnName.fromFirstOccurrenceOf(": ", false, false);
        const auto result = pluginLearn.controlLearned(code, controller.document().controllerMappings);
        pluginLearnMessageInstance = instance;
        if (!result) { pluginLearnMessage = "That control cannot be linked (mapping table full)"; return; }
        const auto& m = result->mapping;
        const auto done = alien::command::CommandEngine(controller).execute(alien::command::MapController{
            alien::controller_map::Kind::pluginParameter, -1, -1, m.channel, m.controller, m.target.instance, m.target.parameterId, m.source, m.options});
        if (!done.ok) { pluginLearnMessage = done.error; return; }
        pluginLearnMessage = name + " linked to CC " + juce::String(m.controller) + ", channel " + juce::String(m.channel + 1)
            + (result->displacedByControl ? " (that control moved from another target)" : result->displacedByTarget ? " (its old control was replaced)" : "");
    }

    // REQ-23: hover-to-map. While the mode is on, the control under the pointer is the learn target. The audio thread's
    // learn is armed for the hovered control (a CC for a fader or knob, any control for a button) and read back on the
    // timer; the binding is the MapController command, one Undo step per mapping, and the mode stays on for the next.
    void setHoverMap(bool on) {
        if (on) {
            host.cancelOtherLearns();
            cancelPluginMidiLearn();
        }
        hoverMap.setEnabled(on);
        hoverMapArmed = false;
        learnInput.cancelLearn();
        host.showHoverMap(on);
        host.hoverStatus(on ? juce::String("Point at a control, then move a knob or pad") : juce::String());
    }
    void stopHoverMap() { if (hoverMap.enabled()) setHoverMap(false); }
    void armHoverMap() {
        using Listen = alien::HoverMidiMap::Listen;
        const auto listen = hoverMap.listen();
        if (listen == Listen::none) {
            if (hoverMapArmed) learnInput.cancelLearn();
            hoverMapArmed = false;
            return;
        }
        learnInput.beginLearn(listen == Listen::cc ? alien::MidiControllerMappings::Learn::cc : alien::MidiControllerMappings::Learn::any);
        hoverMapArmed = true;
    }
    static juce::String hoverControlName(alien::controller_map::Kind kind, int track) {
        using K = alien::controller_map::Kind;
        return juce::String("track ") + juce::String(track + 1) + (kind == K::trackVolume ? " volume" : kind == K::trackPan ? " pan" : kind == K::trackMute ? " mute" : " solo");
    }
    void tickHoverMap() {
        if (!hoverMap.enabled() || !hoverMapArmed) return;
        const int code = learnInput.takeLearned();
        if (code < 0) return;
        const auto hovered = hoverMap.hovered();
        const auto& d = controller.document();
        if (!hovered || hovered->track >= d.trackCount()) { armHoverMap(); return; }
        const auto result = hoverMap.controlLearned(code, d.trackId(alien::TrackRole::session, hovered->track).value, d.controllerMappings);
        if (!result) { host.hoverStatus("That control cannot be linked (mapping table full)"); armHoverMap(); return; }
        const auto& m = result->mapping;
        const auto done = alien::command::CommandEngine(controller).execute(alien::command::MapController{
            hovered->kind, hovered->track, -1, m.channel, m.controller, 0, {}, m.source, m.options});
        const auto control = juce::String(m.source == alien::controller_map::Source::note ? "note " : "CC ") + juce::String(m.controller) + ", channel " + juce::String(m.channel + 1);
        host.hoverStatus(done.ok ? hoverControlName(hovered->kind, hovered->track) + " linked to " + control
                                               + (result->displacesOtherTarget ? " (moved from another target)" : result->replacesOldControl ? " (old control replaced)" : "")
                                             : juce::String(done.error));
        armHoverMap();
    }

private:
    ProjectController& controller;
    MidiControllerMappings& learnInput;   // the engine's lock-free learn: armed here, filled on the audio thread
    PluginMidiLearn pluginLearn;
    HoverMidiMap hoverMap;   // REQ-23
    bool hoverMapArmed{false};
    juce::String pluginLearnMessage, pluginLearnName;
    std::uint64_t pluginLearnMessageInstance{};
};

}  // namespace alien
