#pragma once
// DJ-06: which MIDI note or CC drives which DJ control. Message thread only (MidiTap copies what the audio thread
// needs). Saved for the user, not in a project.
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>
#include <juce_core/juce_core.h>

namespace alien::dj::controls {

inline constexpr int deckNone = -1;     // a control that belongs to no deck (crossfader, sampler, ...)
inline constexpr int deckFocused = 2;   // whichever deck the deck switch points at

struct Source {
    bool note{};
    int channel{-1};   // 0-15, or -1 for any
    int number{};
};

struct Binding {
    Source source;
    std::string id;
    int deck{deckNone};
};

class Map {
public:
    // One source drives one control and one control has one source.
    void bind(Source source, const std::string& id, int deck) {
        std::erase_if(bindings, [&](const Binding& b) {
            return (b.id == id && b.deck == deck) || (b.source.note == source.note && b.source.number == source.number
                && (b.source.channel == source.channel || b.source.channel < 0 || source.channel < 0));
        });
        bindings.push_back({source, id, deck});
    }
    void unbind(const std::string& id, int deck) {
        std::erase_if(bindings, [&](const Binding& b) { return b.id == id && b.deck == deck; });
    }
    const Binding* find(bool note, int channel, int number) const {
        for (const auto& b : bindings)
            if (b.source.note == note && b.source.number == number && (b.source.channel < 0 || b.source.channel == channel)) return &b;
        return nullptr;
    }
    const std::vector<Binding>& all() const noexcept { return bindings; }
    void clear() { bindings.clear(); }

    juce::String toJson() const {
        juce::Array<juce::var> list;
        for (const auto& b : bindings) {
            auto* o = new juce::DynamicObject();
            o->setProperty("note", b.source.note);
            o->setProperty("channel", b.source.channel);
            o->setProperty("number", b.source.number);
            o->setProperty("id", juce::String(b.id));
            o->setProperty("deck", b.deck);
            list.add(juce::var(o));
        }
        auto* root = new juce::DynamicObject();
        root->setProperty("bindings", list);
        return juce::JSON::toString(juce::var(root));
    }
    // Whatever can be read is read; a damaged file or entry is left out.
    static Map fromJson(const juce::String& text) {
        Map map;
        juce::var root;
        if (juce::JSON::parse(text, root).failed()) return map;
        if (const auto* list = root["bindings"].getArray()) {
            for (const auto& entry : *list) {
                const auto note = entry["note"], channel = entry["channel"], number = entry["number"], id = entry["id"], deck = entry["deck"];
                if (!note.isBool() || !channel.isInt() || !number.isInt() || !id.isString() || !deck.isInt()) continue;
                const int c = channel, n = number, d = deck;
                if (c < -1 || c > 15 || n < 0 || n > 127 || d < deckNone || d > deckFocused || id.toString().isEmpty()) continue;
                map.bind({static_cast<bool>(note), c, n}, id.toString().toStdString(), d);
            }
        }
        return map;
    }
private:
    std::vector<Binding> bindings;
};

// The factory user preset of the Akai MPK mini IV: pads send notes 36-51 (two banks), knobs CC 24-31.
inline Map mpkMiniIv() {
    Map map;
    const char* const bankA[8] = {"hotcue1", "hotcue2", "hotcue3", "hotcue4", "play", "cue", "sync", "deckswitch"};
    // Pads are on channel 10 (9 here); the keys send the same note numbers on channel 1.
    for (int k = 0; k < 8; ++k) map.bind({true, 9, 36 + k}, bankA[k], k == 7 ? deckNone : deckFocused);
    for (int k = 0; k < 8; ++k) map.bind({true, 9, 44 + k}, "sampler" + std::to_string(k + 1), deckNone);
    const char* const knobs[8] = {"eqlow", "eqmid", "eqhigh", "filter", "gain", "volume", "tempo", "crossfader"};
    for (int k = 0; k < 8; ++k) map.bind({false, -1, 24 + k}, knobs[k], k == 7 ? deckNone : deckFocused);
    return map;
}

// Keyboard shortcuts while the DJ window is in front: deck A on the left, deck B on the right.
struct Key { int code; const char* id; int deck; };
inline constexpr Key keys[] = {
    {'Q', "play", 0}, {'W', "cue", 0}, {'E', "sync", 0}, {'1', "hotcue1", 0}, {'2', "hotcue2", 0}, {'3', "hotcue3", 0}, {'4', "hotcue4", 0},
    {'A', "loop4", 0}, {'S', "reloop", 0}, {'Z', "benddown", 0}, {'X', "bendup", 0}, {'D', "slip", 0}, {'F', "brake", 0}, {'R', "reverse", 0},
    {'P', "play", 1}, {'O', "cue", 1}, {'I', "sync", 1}, {'7', "hotcue1", 1}, {'8', "hotcue2", 1}, {'9', "hotcue3", 1}, {'0', "hotcue4", 1},
    {'L', "loop4", 1}, {'K', "reloop", 1}, {',', "benddown", 1}, {'.', "bendup", 1}, {'J', "slip", 1}, {'H', "brake", 1}, {'U', "reverse", 1},
};

// No jumps: a knob does nothing until it reaches, or crosses, the on-screen value. Values are 0 to 1.
class Pickup {
public:
    bool accept(double incoming, double current) {
        constexpr double reach = 2.0 / 127.0;
        if (engaged && std::abs(current - accepted) > reach) engaged = false;   // moved by the mouse or another deck
        if (!engaged) engaged = std::abs(incoming - current) <= reach || (seen && (previous - current) * (incoming - current) <= 0.0);
        previous = incoming;
        seen = true;
        if (engaged) accepted = incoming;
        return engaged;
    }
    void reset() noexcept { engaged = false; seen = false; }
private:
    double previous{}, accepted{};
    bool engaged{}, seen{};
};

}  // namespace alien::dj::controls
