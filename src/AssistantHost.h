#pragma once
// INTEL-01: connects the assistant's dialog to the open project. Chords are placed from the bar the Song loop starts
// in, through the same commands the chord track uses, as one Undo step.
#include "AssistantKeyStore.h"
#include "AssistantPanel.h"
#include "CommandEngine.h"

namespace alien::assistant {

inline Panel::Host projectHost(ProjectController& controller, std::function<void()> changed) {
    const auto startBar = [&controller] {
        const auto& song = controller.timeline();
        return song.meterMap().barAt(static_cast<double>(song.loopStart)).index;
    };
    Panel::Host host;
    host.summary = [&controller, startBar](const juce::String& ask) {
        return summary(controller.document().musicalScale, controller.timeline(), startBar(), ask);
    };
    host.startBar = [startBar] { return static_cast<int>(startBar()) + 1; };
    host.plan = [&controller, startBar](const std::vector<ProposedChord>& chords) { return planChords(controller.timeline(), startBar(), chords); };
    host.apply = [&controller, changed = std::move(changed)](const Plan& plan) -> juce::String {
        if (controller.isBusy()) return "Wait for the save, import or export to finish first.";
        std::vector<command::Command> commands;
        for (const auto id : plan.removed) commands.push_back(command::RemoveSongChord{id});
        for (const auto& c : plan.added) commands.push_back(command::AddSongChord{c.start, c.end, c.root, c.quality});
        const auto result = command::CommandEngine(controller).batch(commands, "Add assistant chords");
        if (!result.ok) return result.error;
        if (result.changed && changed) changed();
        return {};
    };
    host.loadKey = [](Provider p) { return loadKey(p); };
    host.saveKey = [](Provider p, const juce::String& k) { return saveKey(p, k); };
    return host;
}

} // namespace alien::assistant
