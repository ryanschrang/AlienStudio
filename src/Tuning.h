#pragma once
// MIDI-09: alternative tuning systems for the built-in instruments.
//
// A project tuning is a list of scale degrees in cents above its root, the last one being the period (1200 for an
// octave-repeating scale). Middle C (MIDI note 60) is the root and keeps its standard pitch, 261.6256 Hz; each key
// above or below moves one degree, so a 19-note scale spreads 19 keys across each period. An empty list is the
// standard 12-tone equal tuning (A = 440 Hz). Tunings come from Scala .scl files or the built-in list.
//
// Pure C++ with no JUCE, so the parser and the table can be tested on their own.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace alien {

struct ProjectTuning {
    static constexpr int rootNote = 60;
    static constexpr double rootHz = 261.6255653005986;   // middle C in 12-tone equal tuning, A = 440 Hz
    static constexpr std::size_t maxDegrees = 128;
    static constexpr double maxPeriodCents = 9600.0;      // eight octaves
    static constexpr std::size_t maxNameLength = 200;

    std::string name;            // the .scl description or a built-in tuning's name; empty for the standard tuning
    std::vector<double> cents;   // degrees 1..N in cents above the root, rising; the last is the period

    bool standard() const noexcept { return cents.empty(); }
    bool valid() const noexcept {
        if (cents.size() > maxDegrees || name.size() > maxNameLength) return false;
        if (cents.empty()) return name.empty();
        double previous = 0.0;
        for (const double c : cents) {
            if (!std::isfinite(c) || c <= previous) return false;
            previous = c;
        }
        return cents.back() <= maxPeriodCents;
    }
    // The frequency a MIDI note plays at, in Hz. Never allocates; safe on any thread for a tuning nobody is changing.
    double frequency(int note) const noexcept {
        note = std::clamp(note, 0, 127);
        if (standard() || !valid()) return 440.0 * std::exp2((note - 69) / 12.0);
        const int count = static_cast<int>(cents.size());
        const int offset = note - rootNote;
        const int period = offset >= 0 ? offset / count : -((-offset + count - 1) / count);   // floor division
        const int degree = offset - period * count;                                             // 0 .. count - 1
        const double above = period * cents.back() + (degree == 0 ? 0.0 : cents[static_cast<std::size_t>(degree - 1)]);
        return std::clamp(rootHz * std::exp2(above / 1200.0), 0.01, 100000.0);
    }
    bool operator==(const ProjectTuning&) const = default;
};

namespace tuning {

inline std::string trimmed(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

// One pitch line of a .scl file: cents when it has a period ("701.955"), else a ratio ("3/2") or a whole number ("2").
// Anything after the value is a comment. Returns false for anything else.
inline bool parsePitch(const std::string& line, double& cents) {
    const auto text = trimmed(line);
    const auto end = text.find_first_of(" \t");
    const auto token = text.substr(0, end);
    if (token.empty()) return false;
    char* stop = nullptr;
    if (token.find('.') != std::string::npos) {
        cents = std::strtod(token.c_str(), &stop);
        return stop == token.c_str() + token.size() && std::isfinite(cents);
    }
    const auto slash = token.find('/');
    const auto numeratorText = token.substr(0, slash);
    const auto denominatorText = slash == std::string::npos ? std::string("1") : token.substr(slash + 1);
    auto whole = [](const std::string& t, double& value) {
        if (t.empty() || t.size() > 18 || !std::all_of(t.begin(), t.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
        value = std::strtod(t.c_str(), nullptr);
        return value > 0.0;
    };
    double numerator = 0.0, denominator = 0.0;
    if (!whole(numeratorText, numerator) || !whole(denominatorText, denominator)) return false;
    cents = 1200.0 * std::log2(numerator / denominator);
    return std::isfinite(cents);
}

// Reads a Scala .scl file. Lines starting with '!' are comments; the first other line is the description, the next
// the number of degrees, then one pitch per line. Refuses scales that do not rise, more than 128 degrees, or a
// period past eight octaves.
inline bool parseScala(const std::string& text, ProjectTuning& out, std::string& error) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        auto line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() != '!') lines.push_back(line);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (lines.size() < 2) { error = "This is not a Scala tuning file: it needs a description and a number of notes."; return false; }
    ProjectTuning result;
    result.name = trimmed(lines[0]).substr(0, ProjectTuning::maxNameLength);
    const auto countText = trimmed(lines[1]);
    const auto countToken = countText.substr(0, countText.find_first_of(" \t"));
    if (countToken.empty() || countToken.size() > 4 || !std::all_of(countToken.begin(), countToken.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        error = "The Scala file's note count is not a whole number."; return false;
    }
    const int count = std::atoi(countToken.c_str());
    if (count < 1 || count > static_cast<int>(ProjectTuning::maxDegrees)) { error = "A tuning has 1 to 128 notes."; return false; }
    std::size_t line = 2;
    for (int i = 0; i < count; ++i) {
        while (line < lines.size() && trimmed(lines[line]).empty()) ++line;
        double cents = 0.0;
        if (line >= lines.size()) { error = "The Scala file lists fewer notes than it says it has."; return false; }
        if (!parsePitch(lines[line], cents)) { error = "Note " + std::to_string(i + 1) + " of the Scala file is not a ratio or a cents value."; return false; }
        result.cents.push_back(cents);
        ++line;
    }
    if (result.name.empty()) result.name = "Scala tuning";
    if (!result.valid()) {
        error = result.cents.back() > ProjectTuning::maxPeriodCents ? "The tuning repeats over more than eight octaves."
                                                                    : "Each note of the tuning must be higher than the one before.";
        return false;
    }
    out = std::move(result);
    return true;
}

inline ProjectTuning equalDivisions(int steps, std::string name) {
    ProjectTuning t; t.name = std::move(name);
    for (int i = 1; i <= steps; ++i) t.cents.push_back(1200.0 * i / steps);
    return t;
}
inline ProjectTuning fromRatios(std::initializer_list<std::pair<int, int>> ratios, std::string name) {
    ProjectTuning t; t.name = std::move(name);
    for (const auto& [n, d] : ratios) t.cents.push_back(1200.0 * std::log2(static_cast<double>(n) / d));
    return t;
}
// The tunings offered without a file, after the standard one. Each keeps middle C at its usual pitch.
inline const std::vector<ProjectTuning>& builtIns() {
    static const std::vector<ProjectTuning> list{
        fromRatios({{16, 15}, {9, 8}, {6, 5}, {5, 4}, {4, 3}, {45, 32}, {3, 2}, {8, 5}, {5, 3}, {9, 5}, {15, 8}, {2, 1}}, "Just intonation in C (5-limit)"),
        fromRatios({{256, 243}, {9, 8}, {32, 27}, {81, 64}, {4, 3}, {729, 512}, {3, 2}, {128, 81}, {27, 16}, {16, 9}, {243, 128}, {2, 1}}, "Pythagorean in C"),
        equalDivisions(19, "19-tone equal"),
        equalDivisions(24, "24-tone equal (quarter tones)"),
        equalDivisions(31, "31-tone equal"),
        equalDivisions(5, "5-tone equal (slendro-like)"),
        equalDivisions(7, "7-tone equal"),
    };
    return list;
}

} // namespace tuning

// The tuning the audio thread reads: one frequency per MIDI note. The message thread writes it with set(); a note
// started while it changes takes either the old or the new pitch, never a mix within one note. No allocation or lock.
class TuningTable {
public:
    TuningTable() noexcept { set(ProjectTuning{}); }
    void set(const ProjectTuning& t) noexcept {
        for (int n = 0; n < 128; ++n) hz[static_cast<std::size_t>(n)].store(t.frequency(n), std::memory_order_relaxed);
    }
    double frequency(int note) const noexcept { return hz[static_cast<std::size_t>(std::clamp(note, 0, 127))].load(std::memory_order_relaxed); }
private:
    std::array<std::atomic<double>, 128> hz{};
};

} // namespace alien
