#pragma once
// AI-01: the assistant's offline helpers beyond chords: a request in plain words becomes a melody or bass line, a synth
// sound or a song layout. Rules only: no model, no network, no project edits here. The same request and take always
// give the same answer. AssistantSketchHost.h turns an answer into commands.
#include "ChordIdeas.h"
#include "SessionPlayer.h"
#include "UserSynthPatchControls.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <vector>

namespace alien::sketch {

inline juce::StringArray words(const juce::String& request) {
    auto text = request.toLowerCase().replace("hip-hop", "hiphop").replace("hip hop", "hiphop").substring(0, 400);
    for (int i = 0; i < text.length(); ++i)
        if (!juce::CharacterFunctions::isLetterOrDigit(text[i])) text = text.replaceSection(i, 1, " ");
    juce::StringArray out;
    out.addTokens(text, " ", "");
    out.removeEmptyStrings();
    return out;
}
inline bool any(const juce::StringArray& said, std::initializer_list<const char*> choices) {
    return std::any_of(choices.begin(), choices.end(), [&](const char* w) { return said.contains(w); });
}

// ---- Melody and bass -------------------------------------------------------------------------------------------

struct Wishes {
    session_player::Style style{session_player::Style::pop};
    int busyness{50};
    int octave{};   // -1, 0 or 1
};
inline Wishes wishes(const juce::String& request) {
    using session_player::Style;
    const auto said = words(request);
    Wishes out;
    if (any(said, {"rock", "punk"})) out.style = Style::rock;
    else if (any(said, {"hiphop", "trap", "rap"})) out.style = Style::hipHop;
    else if (any(said, {"house", "edm", "dance", "techno"})) out.style = Style::house;
    else if (any(said, {"jazz", "swing", "walking"})) out.style = Style::jazz;
    else if (any(said, {"ballad"})) out.style = Style::ballad;
    if (any(said, {"busy", "busier", "fast", "faster", "energetic", "driving"})) out.busyness = 85;
    else if (any(said, {"simple", "simpler", "sparse", "calm", "calmer", "slow", "slower", "minimal", "chill"})) out.busyness = 20;
    if (any(said, {"high", "higher"})) out.octave = 1;
    else if (any(said, {"low", "lower", "deep", "deeper"})) out.octave = -1;
    return out;
}

// A tune over the chord track: four-bar phrases whose rhythm comes back (A B A C), chord tones on the beats, steps of
// the scale between them, and each phrase ending on the chord's root. Empty when there are no chords there.
inline std::vector<session_player::Note> melody(const timeline::Timeline& song, std::int64_t from, std::int64_t to,
                                                const ProjectMusicalScale& scale, const Wishes& wish, std::uint32_t take) {
    namespace sp = session_player;
    using sp::detail::chance;
    std::vector<sp::Note> notes;
    from = std::max<std::int64_t>(0, from);
    to = std::min(to, song.length());
    if (to <= from) return notes;
    const auto chords = song.chordsOverlapping(from, to);
    if (chords.empty()) return notes;
    const auto classesOf = [](const timeline::SongChord& c) {
        std::uint16_t out = 0;
        const auto pitches = sp::detail::tones(c, 60 + c.root);
        for (std::size_t i = 0; i < pitches.count; ++i) out = static_cast<std::uint16_t>(out | (1u << (pitches.values[i] % 12)));
        return out;
    };
    std::uint16_t key = 0;
    if (scale.defined && scale.valid()) {
        const auto mask = scaleMask(scale.type);
        for (int interval = 0; interval < 12; ++interval)
            if (mask & (1u << interval)) key = static_cast<std::uint16_t>(key | (1u << ((scale.rootPitchClass + interval) % 12)));
    } else
        for (const auto& c : chords) key = static_cast<std::uint16_t>(key | classesOf(c));

    const int low = 60 + 12 * juce::jlimit(-1, 1, wish.octave), high = low + 19;
    const auto nearest = [&](std::uint16_t classes, int target) {
        int best = -1;
        for (int p = low; p <= high; ++p)
            if (((classes >> (p % 12)) & 1u) != 0 && (best < 0 || std::abs(p - target) < std::abs(best - target))) best = p;
        return best;
    };
    const auto bars = sp::detail::barsIn(song, from, to);
    constexpr auto eighth = sp::detail::eighth;
    int previous = low + 7;
    for (std::size_t i = 0; i < bars.size(); ++i) {
        const auto& bar = bars[i];
        const int inPhrase = static_cast<int>(i % 4);
        const int shape = inPhrase == 2 ? 0 : inPhrase;   // the third bar says the first bar's rhythm again
        const bool phraseEnd = inPhrase == 3 || i + 1 == bars.size();
        std::vector<std::int64_t> starts;
        for (std::int64_t at = 0; at + eighth <= bar.length; at += eighth) {
            const bool onPulse = at % bar.pulse == 0;
            const double often = (onPulse ? 0.55 : 0.1) + wish.busyness / 100.0 * (onPulse ? 0.4 : 0.6);
            if (at == 0 || chance(take, shape, at, 500) < often) starts.push_back(at);
        }
        if (phraseEnd)   // the phrase breathes: nothing starts in the last half bar
            std::erase_if(starts, [&](std::int64_t at) { return at > 0 && at >= bar.length / 2; });
        for (std::size_t n = 0; n < starts.size(); ++n) {
            const auto at = starts[n];
            const auto start = bar.start + at;
            if (start < from || start >= to) continue;
            const auto* chord = sp::detail::chordAt(chords, start);
            if (chord == nullptr) continue;
            const bool strong = at % bar.pulse == 0;
            const bool last = phraseEnd && n + 1 == starts.size();
            const double roll = chance(take, static_cast<std::int64_t>(i), at, 501);
            const int direction = previous >= low + 14 ? -1 : previous <= low + 4 ? 1 : roll < 0.5 ? -1 : 1;
            int pitch;
            if (last) pitch = nearest(static_cast<std::uint16_t>(1u << chord->root), previous);
            else if (strong) pitch = nearest(classesOf(*chord), previous + direction * (1 + static_cast<int>(chance(take, static_cast<std::int64_t>(i), at, 502) * 4.0)));
            else {
                // One step of the key from the note before.
                pitch = previous + direction;
                while (pitch >= low && pitch <= high && ((key >> (pitch % 12)) & 1u) == 0) pitch += direction;
                if (pitch < low || pitch > high) pitch = nearest(key, previous);
            }
            if (pitch < 0) continue;
            previous = pitch;
            const auto next = n + 1 < starts.size() ? starts[n + 1] : bar.length;
            const auto end = std::min({to, chord->end, bar.start + (last ? bar.length : next)});
            const auto length = std::max<std::int64_t>(sp::detail::sixteenth / 2, end - start - sp::detail::sixteenth / 4);
            notes.push_back({start, std::min(length, end - start), pitch, strong ? 0.8f : 0.65f});
        }
    }
    return notes;
}

// ---- Synth sounds ----------------------------------------------------------------------------------------------

// Words that change the sound a track already has. Each returns false when it does not know the word.
inline bool applyTweak(Patch& p, const juce::String& word, double amount) {
    const auto scale = [](double v, double factor, double lo, double hi) { return juce::jlimit(lo, hi, v * factor); };
    const auto add = [](double v, double delta, double lo, double hi) { return juce::jlimit(lo, hi, v + delta); };
    const auto bright = [&](double octaves) {
        p.cutoff = scale(p.cutoff, std::pow(2.0, octaves * amount), 20.0, 20000.0);
    };
    if (word == "brighter") bright(1.0);
    else if (word == "darker" || word == "duller" || word == "muffled") bright(-1.0);
    else if (word == "warmer") { bright(-0.5); p.fxDrive = add(p.fxDrive, 0.1 * amount, 0, 1); p.fxChorus = add(p.fxChorus, 0.15 * amount, 0, 1); }
    else if (word == "pluckier") {
        p.attack = std::min(p.attack, 0.003); p.decay = juce::jlimit(0.05, 10.0, 0.25 / amount);
        p.sustain = scale(p.sustain, std::pow(0.3, amount), 0, 1); p.release = std::min(p.release, 0.2);
    } else if (word == "softer" || word == "smoother" || word == "gentler") {
        p.attack = add(p.attack, 0.08 * amount, 0, 10); p.fxDrive = add(p.fxDrive, -0.25 * amount, 0, 1); bright(-0.35);
    } else if (word == "punchier" || word == "harder") {
        p.attack = std::min(p.attack, 0.002); p.filterEnv = add(p.filterEnv, 1.0 * amount, -4, 4);
        p.filterDecay = 0.15; p.filterSustain = 0.3; p.fxDrive = add(p.fxDrive, 0.1 * amount, 0, 1);
    } else if (word == "longer") { p.release = add(p.release, 0.6 * amount, 0, 10); }
    else if (word == "shorter" || word == "tighter") { p.release = scale(p.release, std::pow(0.4, amount), 0, 10); p.decay = scale(p.decay, std::pow(0.7, amount), 0, 10); }
    else if (word == "wider" || word == "bigger" || word == "thicker" || word == "fatter") {
        p.fxChorus = add(p.fxChorus, 0.35 * amount, 0, 1);
        if (p.waveform == Waveform::unison) p.unisonDetune = add(p.unisonDetune, 6.0 * amount, 0, 50);
    } else if (word == "dirtier" || word == "grittier" || word == "distorted" || word == "rougher") p.fxDrive = add(p.fxDrive, 0.3 * amount, 0, 1);
    else if (word == "cleaner") { p.fxDrive = add(p.fxDrive, -0.4 * amount, 0, 1); p.fxCrush = add(p.fxCrush, -0.4 * amount, 0, 1); }
    else if (word == "squelchier" || word == "resonant") p.resonance = add(p.resonance, 0.25 * amount, 0, 1);
    else return false;
    return true;
}

struct Tweak { Patch patch{}; juce::StringArray changed; };   // `changed`: the words that did something
inline Tweak tweak(const Patch& before, const juce::String& request) {
    const auto said = words(request);
    Tweak out{before, {}};
    double amount = 1.0;
    bool inverted = false;
    for (const auto& word : said) {
        if (word == "much" || word == "very" || word == "lot" || word == "way") { amount = 2.0; continue; }
        if (word == "slightly" || word == "bit" || word == "little" || word == "touch") { amount = 0.5; continue; }
        if (word == "less" || word == "not") { inverted = true; continue; }
        auto meant = word;
        if (inverted)
            for (const auto& [a, b] : {std::pair{"bright", "darker"}, std::pair{"dark", "brighter"}, std::pair{"dirty", "cleaner"},
                                       std::pair{"distorted", "cleaner"}, std::pair{"long", "shorter"}, std::pair{"short", "longer"},
                                       std::pair{"soft", "harder"}, std::pair{"harsh", "softer"}})
                if (word == a) meant = b;
        const auto was = out.patch;
        if (applyTweak(out.patch, meant, amount)) {
            out.changed.add((inverted ? "less " : "") + word);
            inverted = false;
            amount = 1.0;
        } else out.patch = was;
    }
    return out;
}

// Factory sounds that suit the words, best first. The words can name a kind (pad, bass, lead...) and a colour.
inline std::vector<int> suggestSounds(const juce::String& request, std::size_t most = 5) {
    const auto said = words(request);
    struct Kind { std::initializer_list<const char*> asked, named; };
    static const Kind kinds[]{{{"pad"}, {"Pad"}}, {{"bass", "sub", "808"}, {"Bass", "808"}}, {{"lead"}, {"Lead"}},
        {{"pluck", "plucked"}, {"Pluck", "Harp", "Guitar"}}, {{"keys", "piano", "keyboard"}, {"Keys", "Piano"}}, {{"bell", "bells", "chime"}, {"Bell", "Glass", "Vibraphone"}},
        {{"strings", "string", "violin", "cello"}, {"Strings", "Cello", "Violin"}}, {{"brass", "horn", "horns"}, {"Brass"}}, {{"organ"}, {"Organ"}},
        {{"guitar"}, {"Guitar"}}, {{"kick", "snare", "hat", "drum", "drums", "clap"}, {"Drum", "Kick", "Clap", "Hat", "808 Kick"}}};
    std::vector<std::pair<double, int>> scored;
    for (int i = 0; i < presetCount; ++i) {
        const juce::String name{presetNames[static_cast<std::size_t>(i)]};
        const auto& p = presets[static_cast<std::size_t>(i)];
        double score = 0.0;
        bool kindAsked = false, kindFound = false;
        for (const auto& kind : kinds) {
            if (!std::any_of(kind.asked.begin(), kind.asked.end(), [&](const char* w) { return said.contains(w); })) continue;
            kindAsked = true;
            kindFound = kindFound || std::any_of(kind.named.begin(), kind.named.end(), [&](const char* w) { return name.contains(w); });
        }
        if (kindAsked && !kindFound) continue;
        // Drum sounds are only offered when asked for.
        if (!kindAsked && p.waveform == Waveform::drum) continue;
        const double brightness = std::log2(juce::jlimit(20.0, 20000.0, p.cutoff) / 2000.0);
        if (any(said, {"bright", "sharp", "shiny", "airy"})) score += brightness;
        if (any(said, {"dark", "warm", "mellow", "deep"})) score -= brightness;
        if (any(said, {"soft", "gentle", "ambient", "dreamy", "slow", "calm"})) score += 3.0 * std::min(1.0, p.attack + p.release / 3.0);
        if (any(said, {"short", "tight", "snappy", "punchy"})) score -= 2.0 * std::min(2.0, p.attack * 4.0 + p.release);
        if (any(said, {"wide", "big", "huge", "fat", "supersaw"})) score += p.waveform == Waveform::unison ? 3.0 : 0.0;
        if (any(said, {"digital", "metallic", "fm"})) score += p.waveform == Waveform::fm || p.waveform == Waveform::operators || p.waveform == Waveform::wavetable ? 2.0 : 0.0;
        if (any(said, {"acoustic", "natural", "real"})) score += p.waveform == Waveform::string || p.waveform == Waveform::modal ? 3.0 : 0.0;
        // A word from the sound's own name counts most.
        for (const auto& word : words(name))
            if (said.contains(word)) score += 4.0;
        scored.push_back({score, i});
    }
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<int> out;
    for (std::size_t i = 0; i < scored.size() && i < most; ++i) out.push_back(scored[i].second);
    return out;
}

// ---- Song layouts ----------------------------------------------------------------------------------------------

enum class Role { drums, bass, harmony, melody, other };
enum class Form { song, dance, brief };
inline Form formFor(const juce::String& request) {
    const auto said = words(request);
    if (any(said, {"dance", "edm", "house", "techno", "drop", "club"})) return Form::dance;
    if (any(said, {"short", "brief", "jingle", "quick"})) return Form::brief;
    return Form::song;
}
struct Block {
    const char* name;
    unsigned plays;   // a bit per Role
};
inline std::vector<Block> layout(Form form) {
    constexpr unsigned drums = 1u << 0, bass = 1u << 1, harmony = 1u << 2, melodyBit = 1u << 3, other = 1u << 4;
    constexpr unsigned all = drums | bass | harmony | melodyBit | other;
    constexpr unsigned intro = harmony | melodyBit | other, verse = drums | bass | harmony | other, bridge = harmony | melodyBit | bass | other,
                       outro = harmony | bass | other, build = drums | harmony | other, breakdown = harmony | melodyBit | other;
    switch (form) {
    case Form::dance: return {{"Intro", drums | harmony | other}, {"Build", build}, {"Drop", all}, {"Breakdown", breakdown}, {"Build 2", build}, {"Drop 2", all}, {"Outro", drums | bass | other}};
    case Form::brief: return {{"Intro", intro}, {"Verse", verse}, {"Chorus", all}, {"Outro", outro}};
    case Form::song: break;
    }
    return {{"Intro", intro}, {"Verse", verse}, {"Chorus", all}, {"Verse 2", verse}, {"Chorus 2", all}, {"Bridge", bridge}, {"Chorus 3", all}, {"Outro", outro}};
}
// Whether a part of that role plays in the block. A block that would be silent plays everything there is instead.
inline bool playsIn(const Block& block, Role role, unsigned present) {
    const unsigned plays = (block.plays & present) != 0 ? block.plays : present;
    return (plays & (1u << static_cast<unsigned>(role))) != 0;
}

} // namespace alien::sketch
