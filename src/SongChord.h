#pragma once
#include "PianoRollChordStamp.h"
#include <cstdint>
#include <string>

namespace alien::timeline {
// Harmonic context, not a voicing or a request to play notes. Quality shares the
// existing Piano Roll chord vocabulary; root is a pitch class, not MIDI register.
struct SongChord {
    std::uint32_t id{};
    std::int64_t start{}, end{};
    int root{};
    ChordType quality{ChordType::major};
    ChordShape shape{};   // REQ-43: inversion, voicing and slash bass (format 164)
    bool operator==(const SongChord&) const = default;
};
inline bool validChordRoot(int root) noexcept { return root >= 0 && root < 12; }
inline constexpr int chordQualityCount = 29;   // format 126 added six to the first nine, format 164 fourteen more
inline bool validChordQuality(ChordType quality) noexcept { return static_cast<int>(quality) >= 0 && static_cast<int>(quality) < chordQualityCount; }
inline const char* chordRootName(int root) noexcept {
    constexpr std::array<const char*, 12> names{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return validChordRoot(root) ? names[root] : "?";
}
inline const char* chordQualityName(ChordType quality) noexcept {
    constexpr std::array<const char*, chordQualityCount> names{"Major", "Minor", "Diminished", "Augmented", "Sus2", "Sus4", "Dominant 7", "Major 7", "Minor 7",
        "Major 6", "Minor 6", "Diminished 7", "Half-diminished 7", "Minor-major 7", "7sus4",
        "Dominant 9", "Major 9", "Minor 9", "Add 9", "6/9", "Dominant 11", "Minor 11", "Dominant 13", "Major 13",
        "7 flat 9", "7 sharp 9", "7 flat 5", "7 sharp 5", "Major 7 sharp 11"};
    return validChordQuality(quality) ? names[static_cast<int>(quality)] : "?";
}
inline const char* chordVoicingName(ChordVoicing voicing) noexcept {
    constexpr std::array<const char*, chordVoicingCount> names{"Close", "Open", "Drop 2", "Drop 3"};
    const auto i = static_cast<int>(voicing);
    return i >= 0 && i < chordVoicingCount ? names[static_cast<std::size_t>(i)] : "?";
}
// "C Major 9/E": the root, the quality and the slash bass.
inline std::string chordText(const SongChord& chord) {
    std::string out = std::string(chordRootName(chord.root)) + " " + chordQualityName(chord.quality);
    if (chord.shape.bass >= 0 && chord.shape.bass != chord.root) out += std::string("/") + chordRootName(chord.shape.bass);
    return out;
}
} // namespace alien::timeline
