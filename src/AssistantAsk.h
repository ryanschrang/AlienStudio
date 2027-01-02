#pragma once
// AI-01: requests and questions in plain words, and mixing advice from the mixer settings. Rules only: no model, no
// network, and no project here. What is asked comes back as an answer, a list of changes, or words to look up among the
// app's menu commands. AssistantSketchHost.h turns that into commands; nothing changes until the user applies it.
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <vector>

namespace alien::ask {

enum class Kind { drums, bass, other };
struct Track { juce::String name; double gain{1.0}, pan{}; bool mute{}, solo{}; Kind kind{Kind::other}; };
struct State {
    std::vector<Track> tracks;
    int selected{-1};
    double master{1.0}, tempo{120.0};
    int bars{}, beatsPerBar{4};
    juce::String key;
};
enum class Op { tempo, volume, pan, mute, solo, rename, addTrack, removeTrack, master, loop, loopOff, key };
struct Change { Op op{}; int track{-1}; double value{}, value2{}; juce::String text; };
struct Reply {
    juce::String error, answer, appQuery;
    std::vector<Change> changes;
    bool question{};
};

namespace detail {

// Lower-case words. A point, minus, '#' and '%' stay where they are part of a number or a note name.
inline juce::StringArray words(const juce::String& request) {
    auto text = request.toLowerCase().substring(0, 400);
    for (int i = 0; i < text.length(); ++i) {
        const auto c = text[i];
        if (!juce::CharacterFunctions::isLetterOrDigit(c) && c != '.' && c != '-' && c != '#' && c != '%') text = text.replaceSection(i, 1, " ");
    }
    juce::StringArray out;
    out.addTokens(text, " ", "");
    for (auto& word : out) word = word.trimCharactersAtEnd(".-");
    out.removeEmptyStrings();
    return out;
}
inline bool any(const juce::StringArray& said, std::initializer_list<const char*> choices) {
    return std::any_of(choices.begin(), choices.end(), [&](const char* w) { return said.contains(w); });
}
inline bool isNumber(const juce::String& word) {
    const auto digits = word.trimCharactersAtEnd("%").trimCharactersAtStart("-");
    return digits.containsOnly("0123456789.") && digits.containsAnyOf("0123456789");
}
inline std::vector<double> numbers(const juce::StringArray& said) {
    std::vector<double> out;
    for (const auto& word : said)
        if (isNumber(word)) out.push_back(word.getDoubleValue());
    return out;
}
inline Reply refuse(juce::String why) { Reply r; r.error = std::move(why); return r; }
inline Reply change(Op op, int track = -1, double value = 0.0, double value2 = 0.0, juce::String text = {}) {
    Reply r;
    r.changes.push_back({op, track, value, value2, std::move(text)});
    return r;
}
inline Reply tell(juce::String answer) { Reply r; r.answer = std::move(answer); return r; }

// Where `phrase` starts in `said` as whole words, or -1.
inline int find(const juce::StringArray& said, const juce::StringArray& phrase) {
    if (phrase.isEmpty()) return -1;
    for (int i = 0; i + phrase.size() <= said.size(); ++i) {
        int n = 0;
        while (n < phrase.size() && said[i + n] == phrase[n]) ++n;
        if (n == phrase.size()) return i;
    }
    return -1;
}

// The track the words name: its name, "track 2", "this track", or drums and bass. `said` loses the words used, so
// that a number in them is not read again. -1 with no error when none is named.
struct Named { int track{-1}; juce::String error; };
inline Named trackIn(juce::StringArray& said, const State& s) {
    const int count = static_cast<int>(s.tracks.size());
    int best = -1, at = -1, length = 0;
    for (int i = 0; i < count; ++i) {
        const auto name = words(s.tracks[static_cast<std::size_t>(i)].name);
        const int found = find(said, name);
        if (found >= 0 && name.joinIntoString(" ").length() > length) {
            best = i; at = found; length = name.joinIntoString(" ").length();
        }
    }
    if (best >= 0) {
        said.removeRange(at, words(s.tracks[static_cast<std::size_t>(best)].name).size());
        return {best, {}};
    }
    for (int i = 0; i + 1 < said.size(); ++i)
        if ((said[i] == "track" || said[i] == "channel") && isNumber(said[i + 1])) {
            const int number = said[i + 1].getIntValue();
            said.removeRange(i, 2);
            if (number < 1 || number > count) return {-1, "There is no track " + juce::String(number) + "."};
            return {number - 1, {}};
        }
    if (any(said, {"this", "selected", "current"}) && s.selected >= 0 && s.selected < count) return {s.selected, {}};
    const bool drums = any(said, {"drums", "drum", "kick"}), bass = any(said, {"bass"});
    for (int i = 0; i < count; ++i) {
        const auto kind = s.tracks[static_cast<std::size_t>(i)].kind;
        if ((drums && kind == Kind::drums) || (bass && kind == Kind::bass)) return {i, {}};
    }
    return {};
}
inline Reply whichTrack() { return refuse("Say which track, by name or number, such as \"mute track 2\"."); }

// "D", "F#", "Bb", "f sharp", "b flat" with major or minor.
inline std::optional<Reply> keyIn(const juce::StringArray& said) {
    for (int i = 0; i < said.size(); ++i) {
        const auto& word = said[i];
        static constexpr int pitches[]{9, 11, 0, 2, 4, 5, 7};   // a to g
        if (word.length() > 2 || word[0] < 'a' || word[0] > 'g') continue;
        int root = pitches[word[0] - 'a'], next = i + 1;
        if (word.length() == 2) {
            if (word[1] == '#') ++root;
            else if (word[1] == 'b') --root;
            else continue;
        } else if (next < said.size() && (said[next] == "sharp" || said[next] == "flat"))
            root += said[next++] == "sharp" ? 1 : -1;
        if (next >= said.size() || (said[next] != "major" && said[next] != "minor")) continue;
        return change(Op::key, -1, (root + 12) % 12, said[next] == "minor" ? 1.0 : 0.0);
    }
    return std::nullopt;
}

// The words after `marker` as typed, for a new name.
inline juce::String nameAfter(const juce::String& request, const juce::String& marker) {
    const int at = request.toLowerCase().indexOf(marker);
    if (at < 0) return {};
    return request.substring(at + marker.length()).trim().trimCharactersAtEnd(".!?").unquoted().trim().substring(0, 48);
}

inline std::optional<Reply> question(const juce::StringArray& said, const State& s) {
    const auto list = [&](auto&& wanted) {
        juce::StringArray names;
        for (std::size_t i = 0; i < s.tracks.size(); ++i)
            if (wanted(s.tracks[i])) names.add(juce::String(static_cast<int>(i) + 1) + ". " + s.tracks[i].name);
        return names.joinIntoString(", ");
    };
    if (any(said, {"tempo", "bpm"})) return tell("The tempo is " + juce::String(s.tempo, s.tempo == std::floor(s.tempo) ? 0 : 2) + " BPM.");
    if (said.contains("key")) return tell(s.key.isEmpty() ? juce::String("No key is set for this project.") : "The key is " + s.key + ".");
    if (any(said, {"muted"})) {
        const auto names = list([](const Track& t) { return t.mute; });
        return tell(names.isEmpty() ? juce::String("No track is muted.") : "Muted: " + names + ".");
    }
    if (any(said, {"soloed", "solo"})) {
        const auto names = list([](const Track& t) { return t.solo; });
        return tell(names.isEmpty() ? juce::String("No track is soloed.") : "Soloed: " + names + ".");
    }
    if (said.contains("signature")) return tell("There are " + juce::String(s.beatsPerBar) + " beats in a bar at the start of the Song.");
    if (said.contains("tracks"))
        return tell("There are " + juce::String(static_cast<int>(s.tracks.size())) + " tracks: " + list([](const Track&) { return true; }) + ".");
    if (said.contains("long") || said.contains("bars")) return tell("The Song is " + juce::String(s.bars) + " bars long.");
    return std::nullopt;
}

inline std::optional<Reply> command(const juce::String& request, juce::StringArray said, const State& s) {
    while (said.size() > 1 && (said[0] == "please" || said[0] == "can" || said[0] == "could" || said[0] == "would" || said[0] == "you"))
        said.remove(0);
    const auto first = said[0];
    const bool small = any(said, {"bit", "little", "slightly", "touch"}), big = any(said, {"lot", "much", "way"});
    if ((first == "add" || first == "new" || first == "create" || first == "make") && said.contains("track")
        && !any(said, {"louder", "quieter"})) {
        auto name = nameAfter(request, " called ");
        if (name.isEmpty()) name = nameAfter(request, " named ");
        return change(Op::addTrack, -1, 0.0, 0.0, name);
    }
    if (first == "rename") {
        const auto name = nameAfter(request, " to ");
        const int to = said.indexOf("to");
        if (name.isEmpty() || to < 0) return refuse("Say the new name, such as \"rename track 2 to Lead\".");
        said.removeRange(to, said.size() - to);
        const auto named = trackIn(said, s);
        if (named.error.isNotEmpty()) return refuse(named.error);
        return named.track < 0 ? whichTrack() : change(Op::rename, named.track, 0.0, 0.0, name);
    }

    if (any(said, {"loop", "looping"})) {
        if (any(said, {"off"}) || first == "stop") return change(Op::loopOff);
        const auto values = numbers(said);
        if (!values.empty()) {
            const int from = static_cast<int>(values.front()), to = static_cast<int>(values.size() > 1 ? values[1] : values.front());
            if (from < 1 || to < from || to > s.bars) return refuse("The Song has bars 1 to " + juce::String(s.bars) + ".");
            return change(Op::loop, -1, from - 1, to);
        }
    }
    if (said.contains("key"))
        if (auto key = keyIn(said)) return key;
    if (any(said, {"tempo", "bpm"})) {
        const auto values = numbers(said);
        double bpm = 0.0;
        if (!values.empty()) bpm = values.back();
        else if (any(said, {"faster", "up", "raise"})) bpm = s.tempo + (big ? 20.0 : small ? 2.0 : 5.0);
        else if (any(said, {"slower", "down", "lower"})) bpm = s.tempo - (big ? 20.0 : small ? 2.0 : 5.0);
        else return std::nullopt;
        if (bpm < 20.0 || bpm > 999.0) return refuse("The tempo can be 20 to 999 BPM.");
        return change(Op::tempo, -1, bpm);
    }
    const bool master = said.contains("master");
    const bool muting = any(said, {"mute", "unmute", "silence"}), soloing = any(said, {"solo", "unsolo"});
    // Only a track is deleted this way: "remove the reverb from the drums" is not one.
    const bool removing = (first == "delete" || first == "remove") && (said.contains("track") || said.contains("channel")) && !said.contains("from");
    const bool panning = said.contains("pan") || any(said, {"centre", "center"}) || first == "pan";
    const bool turning = (said.contains("turn") && any(said, {"up", "down"})) || any(said, {"louder", "quieter", "volume", "fader"})
        || ((first == "raise" || first == "lower") && s.tracks.size() > 0);
    if (!muting && !soloing && !removing && !panning && !turning) return std::nullopt;

    if ((muting || soloing) && said.contains("all")) {
        const Op op = soloing ? Op::solo : Op::mute;
        const bool on = !any(said, {"unmute", "unsolo", "off"});
        Reply r;
        for (std::size_t i = 0; i < s.tracks.size(); ++i)
            if ((soloing ? s.tracks[i].solo : s.tracks[i].mute) != on) r.changes.push_back({op, static_cast<int>(i), on ? 1.0 : 0.0, 0.0, {}});
        return r.changes.empty() ? refuse("It is already that way.") : r;
    }
    const auto named = master ? Named{} : trackIn(said, s);
    if (named.error.isNotEmpty()) return refuse(named.error);
    const int track = named.track;
    if (removing) {
        if (track < 0) return std::nullopt;   // "delete" something else: a menu command
        return change(Op::removeTrack, track);
    }
    if (muting || soloing) {
        if (master) return std::nullopt;
        if (track < 0) return whichTrack();
        return change(soloing ? Op::solo : Op::mute, track, any(said, {"unmute", "unsolo", "off"}) ? 0.0 : 1.0);
    }
    if (panning) {
        if (track < 0) return whichTrack();
        if (any(said, {"centre", "center", "middle"})) return change(Op::pan, track, 0.0);
        if (!any(said, {"left", "right"})) return refuse("Say left, right or centre.");
        const auto values = numbers(said);
        const double amount = !values.empty() ? juce::jlimit(0.0, 1.0, std::abs(values.front()) / 100.0)
            : any(said, {"hard", "full", "fully"}) ? 1.0 : small ? 0.15 : 0.3;
        return change(Op::pan, track, said.contains("left") ? -amount : amount);
    }
    if (track < 0 && !master) return any(said, {"volume", "louder", "quieter"}) ? std::optional<Reply>(whichTrack()) : std::nullopt;
    const double now = master ? s.master : s.tracks[static_cast<std::size_t>(track)].gain;
    const auto values = numbers(said);
    const bool down = any(said, {"down", "quieter", "lower"});
    double gain = 0.0;
    const bool decibels = any(said, {"db", "decibels"}) || std::any_of(said.begin(), said.end(), [](const auto& w) { return w.endsWith("db"); });
    const bool percent = said.contains("percent") || std::any_of(said.begin(), said.end(), [](const auto& w) { return w.endsWithChar('%'); });
    double value = values.empty() ? 0.0 : values.back();
    if (values.empty())
        for (const auto& w : said)
            if (w.endsWith("db") && isNumber(w.dropLastCharacters(2))) value = w.dropLastCharacters(2).getDoubleValue();
    const bool stated = value != 0.0 || !values.empty();
    if (stated && decibels) {
        if (said.contains("by")) gain = now * std::pow(10.0, (down ? -std::abs(value) : std::abs(value)) / 20.0);
        else gain = std::pow(10.0, value / 20.0);
    } else if (stated && percent)
        gain = value / 100.0;
    else if (stated)
        return refuse("Say the level in dB or percent, such as \"-6 dB\" or \"80%\".");
    else {
        if (!down && !any(said, {"up", "louder", "raise"})) return refuse("Say up or down, or a level such as \"-6 dB\".");
        const double step = big ? 6.0 : small ? 1.5 : 3.0;
        gain = now * std::pow(10.0, (down ? -step : step) / 20.0);
    }
    return change(master ? Op::master : Op::volume, track, juce::jlimit(0.0, 2.0, gain));
}

} // namespace detail

inline Reply read(const juce::String& request, const State& s) {
    using namespace detail;
    const auto said = words(request);
    const juce::String example = "Say what you want, such as \"mute the drums\" or \"what is the tempo\".";
    if (said.isEmpty()) return refuse(example);
    const auto first = said[0];
    const bool howTo = (first == "how" && said.size() > 1 && (said[1] == "do" || said[1] == "can" || said[1] == "to")) || first == "where";
    const bool asking = !howTo && (first == "what" || first == "whats" || first == "which" || first == "how" || first == "is" || first == "are"
                                   || (request.trim().endsWithChar('?') && first != "can" && first != "could" && first != "would"));
    if (asking) {
        if (auto answer = question(said, s)) return *answer;
    } else if (!howTo) {
        if (auto done = command(request, said, s)) return *done;
    }
    juce::StringArray search;
    for (const auto& word : said) {
        static const char* filler[]{"how", "do", "i", "can", "could", "would", "you", "please", "the", "a", "an", "to", "my", "me", "is", "are",
                                    "where", "what", "open", "show", "go", "find", "run", "start", "of", "in", "on", "for", "and", "this",
                                    "that", "it", "like", "want", "s"};
        if (std::none_of(std::begin(filler), std::end(filler), [&](const char* f) { return word == f; })) search.add(word);
    }
    if (search.isEmpty()) return refuse(example);
    Reply r;
    r.appQuery = search.joinIntoString(" ");
    r.question = howTo || asking;
    return r;
}

// Advice from the mixer settings only: it does not listen. Each change has a line saying why, and applying them all
// leaves nothing further to suggest.
inline Reply mix(const State& s) {
    if (s.tracks.empty()) return detail::refuse("There are no tracks to mix.");
    Reply r;
    juce::StringArray lines;
    const auto add = [&](Op op, int track, double value, const juce::String& why) {
        r.changes.push_back({op, track, value, 0.0, {}});
        if (why.isNotEmpty()) lines.add(why);
    };
    const int count = static_cast<int>(s.tracks.size());
    const auto track = [&](int i) -> const Track& { return s.tracks[static_cast<std::size_t>(i)]; };
    for (int i = 0; i < count; ++i)
        if (track(i).solo) add(Op::solo, i, 0.0, track(i).name + " is soloed, so other tracks are silent. Solo off.");
    if (s.master > 1.001) add(Op::master, -1, 1.0, "The master is above 0 dB and can clip. Master to 0 dB.");
    double loudest = 0.0;
    for (const auto& t : s.tracks) loudest = std::max(loudest, t.gain);
    if (loudest > 1.001) {
        lines.add("Some faders are above 0 dB. All faders come down by the same amount, so the balance stays.");
        for (int i = 0; i < count; ++i)
            if (track(i).gain > 0.0) add(Op::volume, i, track(i).gain / loudest, {});
    }
    for (int i = 0; i < count; ++i)
        if (track(i).kind != Kind::other && std::abs(track(i).pan) > 0.1)
            add(Op::pan, i, 0.0, track(i).name + " carries the low end, which sits best in the middle. Pan to centre.");
    std::vector<int> centred;
    bool spread = false;
    for (int i = 0; i < count; ++i) {
        if (track(i).kind != Kind::other || track(i).mute) continue;
        if (std::abs(track(i).pan) < 0.01) centred.push_back(i);
        else spread = true;
    }
    if (!spread && centred.size() >= 3) {
        lines.add("Every part is in the middle. Spreading some left and right gives each more room.");
        for (std::size_t i = 0; i + 1 < centred.size(); i += 2) {
            add(Op::pan, centred[i], -0.3, track(centred[i]).name + " 30 left.");
            add(Op::pan, centred[i + 1], 0.3, track(centred[i + 1]).name + " 30 right.");
        }
    }
    if (r.changes.empty()) lines.add("I found nothing to change in the mixer settings.");
    lines.add("This reads the mixer, not the sound, so let your ears decide.");
    r.answer = lines.joinIntoString("\n");
    return r;
}

} // namespace alien::ask
