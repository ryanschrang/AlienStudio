#pragma once
// Files dragged in from Windows Explorer. A drop takes the same route as a drag out of the sample browser: the
// paths become that drag's payload, so the targets' checks, previews and imports are the same code. One file at a
// time: a Session cell or a Song position names one destination, and a partial import of several would be worse
// than a clear refusal.
#include "AudioImportFormats.h"
#include "MidiClipDrag.h"
#include "SampleDrag.h"
#include "ViewRegistry.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::filedrop {
inline const char* const oneFileMessage = "Drop one file at a time. Nothing was imported.";

inline bool anyWithExtension(const juce::StringArray& paths, const char* extensions) {
    for (const auto& path : paths)
        if (juce::File::isAbsolutePath(path) && juce::File(path).hasFileExtension(extensions)) return true;
    return false;
}
inline bool anySample(const juce::StringArray& paths) { return anyWithExtension(paths, audio_import::extensions); }
inline bool anyMidi(const juce::StringArray& paths) { return anyWithExtension(paths, "mid;midi"); }

// The browser drag's payload for exactly one file of that kind; void otherwise, which every target refuses.
inline juce::var samplePayload(const juce::StringArray& paths) {
    return paths.size() == 1 && juce::File::isAbsolutePath(paths[0]) ? sampledrag::encode(juce::File(paths[0])) : juce::var{};
}
inline juce::var midiPayload(const juce::StringArray& paths) {
    return paths.size() == 1 && juce::File::isAbsolutePath(paths[0]) ? mididrag::encode(juce::File(paths[0])) : juce::var{};
}
inline juce::DragAndDropTarget::SourceDetails details(const juce::var& payload, int x, int y) {
    return {payload, nullptr, {x, y}};
}

// Where a file held over a view that cannot take it should open, as a drag from the browser does; the empty id stays put
// (several files, or already on a view that can take it). `drums` is asked only when a MIDI file needs a new view.
template <typename IsDrums>
views::Id landingView(const juce::StringArray& paths, views::Id current, bool devicesShown, IsDrums&& drums) {
    const views::Id stay{};
    if (paths.size() != 1) return stay;
    if (anyWithExtension(paths, "mp4;mov;m4v")) return !devicesShown && current == views::song ? stay : views::song;   // PARITY-43
    if (anySample(paths)) return !devicesShown && (current == views::session || current == views::song) ? stay : views::session;
    if (anyMidi(paths)) {
        // The Song timeline takes a MIDI file on its lanes, so a file on its way there does not switch views.
        if (!devicesShown && (current == views::pianoRoll || current == views::rack || current == views::song)) return stay;
        return drums(juce::File(paths[0])) ? views::rack : views::pianoRoll;
    }
    return stay;
}
} // namespace alien::filedrop
