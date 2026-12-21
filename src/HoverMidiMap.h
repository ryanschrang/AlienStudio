#pragma once
#include "ControllerMapping.h"
#include <cstdint>
#include <optional>
#include <vector>

// REQ-23: hover-to-map MIDI. With the mode on, the control under the pointer is the learn target: move a knob, fader or
// pad on the hardware and it is bound to that control, with no Learn button to press first. The mode stays on, so
// the person can sweep the pointer over several controls and map one after another. It is message-thread state only:
// the owner arms the audio thread's lock-free learn when the hovered control changes (`learnMode`) and feeds the
// captured control code back, then binds the result with the MapController command, so each mapping is one Undo step.
//
// The hoverable controls are a track's volume, pan, mute and solo. A continuous control takes a CC only (a pad hit never
// moves a fader); a button takes a CC or a note.
namespace alien {

class HoverMidiMap {
public:
    // Where a learned control lands: what to put in MapController, plus what the binding displaces.
    struct Hover { controller_map::Kind kind{controller_map::Kind::trackVolume}; int track{-1}; };
    struct Result {
        Hover hover;
        controller_map::Mapping mapping;   // track is left 0; the owner fills the target from the document's track id
        bool displacesOtherTarget{false};  // this control used to drive another target
        bool replacesOldControl{false};    // this target used to answer another control
    };
    // What the audio thread's learn must listen for with the current hover: nothing, a CC, or any control.
    enum class Listen { none, cc, any };

    bool enabled() const noexcept { return on; }
    void setEnabled(bool value) noexcept { on = value; if (!on) target.reset(); }
    const std::optional<Hover>& hovered() const noexcept { return target; }

    // The pointer is over a mappable control. Ignored when the mode is off or the kind is not one the mode handles.
    void hover(const Hover& h) noexcept {
        if (!on || !hoverable(h.kind) || h.track < 0) return;
        target = h;
    }
    // The pointer left the control (it only clears when it is still the one hovered, so a late exit after another
    // control was entered cannot drop the new target).
    void leave(const Hover& h) noexcept {
        if (target && target->kind == h.kind && target->track == h.track) target.reset();
    }
    static bool hoverable(controller_map::Kind k) noexcept {
        using K = controller_map::Kind;
        return k == K::trackVolume || k == K::trackPan || k == K::trackMute || k == K::trackSolo;
    }
    Listen listen() const noexcept {
        if (!on || !target) return Listen::none;
        return controller_map::continuous(target->kind) ? Listen::cc : Listen::any;
    }

    // A control code (a CC's channel * 128 + CC, or noteCodeBase + channel * 128 + note) was captured. `trackId` is the
    // hovered track's universal identity (the table keys mappings by it). Returns what to bind, or nothing when the
    // mode is off, nothing is hovered, or the table cannot take it. The mode stays on.
    std::optional<Result> controlLearned(int code, std::uint64_t trackId, const std::vector<controller_map::Mapping>& table) const {
        if (listen() == Listen::none || code < 0 || code >= controller_map::codeCount) return std::nullopt;
        const bool isNote = code >= controller_map::noteCodeBase;
        if (isNote && controller_map::continuous(target->kind)) return std::nullopt;
        Result result;
        result.hover = *target;
        auto& m = result.mapping;
        m.source = isNote ? controller_map::Source::note : controller_map::Source::cc;
        const int local = isNote ? code - controller_map::noteCodeBase : code;
        m.channel = local / 128;
        m.controller = local % 128;
        m.target = {target->kind, trackId, -1, 0, {}};
        if (const auto* old = controller_map::mappingFor(table, code); old != nullptr && !(old->target == m.target)) result.displacesOtherTarget = true;
        if (const auto* old = controller_map::mappingFor(table, m.target); old != nullptr && old->code() != code) result.replacesOldControl = true;
        auto trial = table;
        controller_map::bind(trial, m);
        if (!controller_map::validTable(trial, controller_map::codeCount, controller_map::codeCount)) return std::nullopt;
        return result;
    }

private:
    bool on{false};
    std::optional<Hover> target;
};

} // namespace alien
