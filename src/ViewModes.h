#pragma once
#include "ViewRegistry.h"
// Which view is showing decides what the audio engine plays (ToneEngine::patternMode).
namespace alien {

enum PatternMode { stepsMode = 0, sessionMode = 1, songMode = 2, rackMode = 3 };

// True for the views that play something of their own.
constexpr bool viewPlays(views::Id view) noexcept {
    return view == views::steps || view == views::pianoRoll || view == views::session || view == views::song || view == views::rack;
}

// The mode for the view that was just shown. Views that play nothing of their own
// (Mixer, Drums, Audio lab, Plugins) leave whatever was playing as it was.
constexpr int patternModeForView(views::Id view, int currentMode) noexcept {
    if (view == views::steps) return stepsMode;                                    // the 16-step synth sequencer
    if (view == views::pianoRoll || view == views::session) return sessionMode;    // piano roll and Session clips
    if (view == views::song) return songMode;                                      // the arrangement
    if (view == views::rack) return rackMode;                                      // the Channel Rack's selected pattern
    return currentMode;
}

// With "Song mode" on, every view that would play something of its own (the 16-step sequencer, the piano roll and
// Session clips, the arrangement, the Channel Rack) plays the whole song instead, so a beat, a synth line and a
// vocal can be heard together while you work on any of them. Views that play nothing keep the current mode.
constexpr int patternModeForView(views::Id view, int currentMode, bool songPlayback, bool rackPerformMode = false) noexcept {
    // Editing a Perform source does not switch away from its Session transport.
    if (!songPlayback && rackPerformMode && (view == views::pianoRoll || view == views::session || view == views::rack)) return sessionMode;
    if (!songPlayback) return patternModeForView(view, currentMode);
    return viewPlays(view) ? static_cast<int>(songMode) : currentMode;
}

} // namespace alien
