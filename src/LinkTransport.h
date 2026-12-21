#pragma once
// PARITY-19: what to send to an Ableton Link session and what to take from it, once per audio block. The engine
// reads the session, asks step(), and commits what it says. No Link or JUCE types, so it is tested on its own.
#include <algorithm>
#include <cstddef>

namespace alien {

struct LinkSessionView { double tempo{}; bool playing{}; };

// tempo and playing are what the engine runs at; the commit flags say which of them to send to the session.
struct LinkStep { double tempo{}; bool playing{}; bool commitTempo{}, commitPlaying{}; };

class LinkTransport {
public:
    void reset() noexcept { joined = false; }

    // local: the engine's own tempo and play state. requestedTempo: a tempo the user set since the last step, or 0
    // (the engine also re-stores the document tempo on unrelated edits, which must not override the peers).
    // hold: the engine is forcing playback stopped, which is not sent to the peers.
    LinkStep step(LinkSessionView local, double requestedTempo, LinkSessionView session,
                  std::size_t peers, bool hold) noexcept {
        LinkStep out{clampTempo(session.tempo), session.playing, false, false};
        if (!joined) {
            // Alone, this project starts the session; with peers, theirs is adopted.
            if (peers == 0) {
                out.tempo = clampTempo(local.tempo);
                out.commitTempo = true;
                if (local.playing) { out.playing = true; out.commitPlaying = true; }
            }
            joined = true;
        } else if (!hold && local.playing != lastPlaying) {
            out.playing = local.playing;
            out.commitPlaying = true;
        }
        if (requestedTempo > 0.0) {
            out.tempo = clampTempo(requestedTempo);
            out.commitTempo = true;
        }
        if (hold) { out.playing = local.playing; out.commitPlaying = false; }
        lastPlaying = out.playing;
        return out;
    }

private:
    static double clampTempo(double tempo) noexcept { return std::clamp(tempo, 30.0, 300.0); }
    bool joined{}, lastPlaying{};
};

} // namespace alien
