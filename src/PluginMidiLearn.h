#pragma once
#include "ControllerMapping.h"
#include "ParameterAutomation.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Direct plug-in MIDI learn: one gesture from a plug-in's own window. The person presses Learn, touches a control in
// the plug-in (its parameter), then moves a knob or fader (any enabled MIDI input). This is the message-thread state
// machine only; it holds no audio-thread state. The owner arms the lock-free MidiControllerMappings learn when the
// parameter is chosen (`awaitingControl`) and feeds the captured control code back, then binds the result with the
// same MapController command a script uses, so the mapping is one Undo step and saved in the project.
//
// One learner exists, so arming again can never leave two parameters armed: it re-arms the same slot. Each stage times
// out (`timeoutMs`) so a forgotten Learn does not stay armed and swallow the next CC.
namespace alien {

class PluginMidiLearn {
public:
    enum class State { idle, awaitingParameter, awaitingControl };
    enum class Outcome { none, mapped, cancelled, timedOut, refused };
    static constexpr std::int64_t timeoutMs = 20000;

    // What binding will displace: another target on this control, and another control on this target.
    struct Result {
        controller_map::Mapping mapping;
        std::optional<controller_map::Mapping> displacedByControl;   // same control, different target
        std::optional<controller_map::Mapping> displacedByTarget;    // same target, different control
    };

    State state() const noexcept { return current; }
    bool armed() const noexcept { return current != State::idle; }
    Outcome lastOutcome() const noexcept { return outcome; }
    const std::optional<automation::ParameterTarget>& parameter() const noexcept { return chosen; }
    // Only parameters of this plug-in instance are accepted (0: any), so a touch elsewhere cannot hijack a learn.
    std::uint64_t instance() const noexcept { return onlyInstance; }

    // Arms learn, replacing any earlier arm: waits for a touch in the plug-in.
    void arm(std::int64_t nowMs, std::uint64_t instanceFilter = 0, controller_map::ControlOptions options = {}) {
        current = State::awaitingParameter;
        chosen.reset();
        onlyInstance = instanceFilter;
        controlOptions = options;
        deadline = nowMs + timeoutMs;
        outcome = Outcome::none;
    }
    // Arms with the parameter already chosen (a menu item, a script): straight to waiting for the control.
    bool armFor(std::int64_t nowMs, const automation::ParameterTarget& target, controller_map::ControlOptions options = {}) {
        if (!target.valid()) return false;
        arm(nowMs, target.instance, options);
        chosen = target;
        current = State::awaitingControl;
        return true;
    }
    void cancel() noexcept {
        if (current != State::idle) outcome = Outcome::cancelled;
        reset();
    }

    // A plug-in control was touched. Returns true when the owner must start listening for a MIDI control now. Touching
    // another control while waiting for the MIDI control switches to it: the newest touch is the only one armed.
    bool parameterTouched(const automation::ParameterTarget& target, std::int64_t nowMs) {
        if (current == State::idle || !target.valid()) return false;
        if (onlyInstance != 0 && target.instance != onlyInstance) return false;
        chosen = target;
        current = State::awaitingControl;
        deadline = nowMs + timeoutMs;
        return true;
    }

    // A control code (channel * 128 + CC, or a note's) was captured. Returns what to bind, or nothing when not waiting
    // for one or the capture is a note (a note never moves a continuous parameter: it stays armed and the person
    // can move a knob instead). Disarms on a result.
    std::optional<Result> controlLearned(int code, const std::vector<controller_map::Mapping>& table) {
        if (current != State::awaitingControl || !chosen) return std::nullopt;
        if (code < 0 || code >= controller_map::noteCodeBase) return std::nullopt;
        Result result;
        result.mapping.channel = code / 128;
        result.mapping.controller = code % 128;
        result.mapping.source = controller_map::Source::cc;
        result.mapping.options = controlOptions;
        result.mapping.target = {controller_map::Kind::pluginParameter, 0, -1, chosen->instance, chosen->parameterId};
        if (const auto* m = controller_map::mappingFor(table, code); m != nullptr && !(m->target == result.mapping.target)) result.displacedByControl = *m;
        if (const auto* m = controller_map::mappingFor(table, result.mapping.target); m != nullptr && m->code() != code) result.displacedByTarget = *m;
        auto trial = table;
        controller_map::bind(trial, result.mapping);
        if (!controller_map::validTable(trial, controller_map::codeCount, controller_map::codeCount)) {
            outcome = Outcome::refused;   // the table is full, or the mapping is not valid
            reset();
            return std::nullopt;
        }
        outcome = Outcome::mapped;
        reset();
        return result;
    }

    // Called on the owner's timer. True when an armed learn just timed out (the owner stops listening).
    bool tick(std::int64_t nowMs) noexcept {
        if (current == State::idle || nowMs < deadline) return false;
        outcome = Outcome::timedOut;
        reset();
        return true;
    }
    // True when a capture is wanted from the audio thread's learn (the owner arms/cancels it by this).
    bool wantsControl() const noexcept { return current == State::awaitingControl; }

private:
    void reset() noexcept { current = State::idle; chosen.reset(); onlyInstance = 0; }
    State current{State::idle};
    Outcome outcome{Outcome::none};
    std::optional<automation::ParameterTarget> chosen;
    std::uint64_t onlyInstance{};
    controller_map::ControlOptions controlOptions;
    std::int64_t deadline{};
};

} // namespace alien
