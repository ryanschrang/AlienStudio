#pragma once
// MIDI-09: alternative tuning systems for the built-in instruments.
//
// A project tuning is a list of scale degrees in cents above its root, the last one being the period (1200 for an
// octave-repeating scale). Middle C (MIDI note 60) is the root and keeps its standard pitch, 261.6256 Hz; each key
// above or below moves one degree, so a 19-note scale spreads 19 keys across each period. An empty list is the
// standard 12-tone equal tuning (A = 440 Hz). Tunings come from Scala .scl files or the built-in list.
//
// Part 3: a Scala keyboard mapping (.kbm) can go with a tuning. It names the key that plays the scale's first degree
// (the middle note), a reference key and its frequency (A = 432 Hz, say), the range of keys that sound, and either a
// linear mapping (each key one degree on) or a pattern of keys repeated every `size` keys, each playing a degree or
// nothing (x), one formal octave further each repeat. The default mapping is the part 1 behaviour: linear, middle C
// the first degree at its standard pitch. A key the mapping leaves out plays nothing (frequency 0).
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

struct KeyboardMapping {
    static constexpr int maxSize = 128, maxDegree = 1023;
    std::string name;             // the .kbm file's name, for display; empty for the default mapping
    int size{0};                  // keys per repeat; 0 is linear
    int first{0}, last{127};      // the keys that sound
    int middle{60};               // the key that plays degree 0
    int reference{60};            // the key tuned to referenceHz
    double referenceHz{261.6255653005986};
    int octaveDegree{0};          // the degree a repeat moves by; 0 is the scale's period
    std::vector<int> keys;        // degree each key of a repeat plays (from the middle note), -1 for none; up to size
    bool isDefault() const { return *this == KeyboardMapping{}; }
    bool operator==(const KeyboardMapping&) const = default;
};

struct ProjectTuning {
    static constexpr int rootNote = 60;
    static constexpr double rootHz = 261.6255653005986;   // middle C in 12-tone equal tuning, A = 440 Hz
    static constexpr std::size_t maxDegrees = 128;
    static constexpr double maxPeriodCents = 9600.0;      // eight octaves
    static constexpr std::size_t maxNameLength = 200;

    std::string name;            // the .scl description or a built-in tuning's name; empty for the standard tuning
    std::vector<double> cents;   // degrees 1..N in cents above the root, rising; the last is the period
    KeyboardMapping mapping;     // part 3 (.kbm); the default is linear from middle C at its standard pitch

    bool standard() const noexcept { return cents.empty(); }
    bool valid() const noexcept { return *problem() == '\0'; }
    // Why the tuning cannot be used, in words, or "" when it can. Static text: never allocates.
    const char* problem() const noexcept {
        if (cents.size() > maxDegrees) return "A tuning has 1 to 128 notes.";
        if (name.size() > maxNameLength || mapping.name.size() > maxNameLength) return "The name is too long.";
        if (cents.empty()) return !name.empty() ? "The standard tuning has no name."
                                : !mapping.isDefault() ? "A keyboard mapping needs a tuning." : "";
        double previous = 0.0;
        for (const double c : cents) {
            if (!std::isfinite(c) || c <= previous) return "Each note of the tuning must be higher than the one before.";
            previous = c;
        }
        if (cents.back() > maxPeriodCents) return "The tuning repeats over more than eight octaves.";
        const auto& m = mapping;
        if (m.size < 0 || m.size > KeyboardMapping::maxSize || static_cast<int>(m.keys.size()) > m.size)
            return "A keyboard mapping repeats every 0 to 128 keys and lists at most that many.";
        auto key = [](int k) { return k >= 0 && k <= 127; };
        if (!key(m.first) || !key(m.last) || m.first > m.last || !key(m.middle) || !key(m.reference))
            return "The keyboard mapping's keys must be MIDI notes 0-127, the first no higher than the last.";
        if (!std::isfinite(m.referenceHz) || m.referenceHz < 1.0 || m.referenceHz > 20000.0)
            return "The keyboard mapping's reference frequency must be 1 to 20,000 Hz.";
        if (m.octaveDegree < 0 || m.octaveDegree > KeyboardMapping::maxDegree || (m.size > 0 && m.octaveDegree > static_cast<int>(cents.size()) * 8))
            return "The keyboard mapping's octave degree is out of range.";
        for (const int k : m.keys) if (k < -1 || k > KeyboardMapping::maxDegree) return "The keyboard mapping lists a degree out of range.";
        double ignored = 0.0;
        if (!centsAt(m.reference, ignored)) return "The keyboard mapping's reference key plays no note.";
        return "";
    }
    // The frequency a MIDI note plays at, in Hz, or 0 for a key the mapping leaves silent. Never allocates; safe on
    // any thread for a tuning nobody is changing.
    double frequency(int note) const noexcept {
        note = std::clamp(note, 0, 127);
        if (standard() || !valid()) return 440.0 * std::exp2((note - 69) / 12.0);
        double above = 0.0, reference = 0.0;
        if (!centsAt(note, above) || !centsAt(mapping.reference, reference)) return 0.0;
        return std::clamp(mapping.referenceHz * std::exp2((above - reference) / 1200.0), 0.01, 100000.0);
    }
    bool operator==(const ProjectTuning&) const = default;
private:
    static int floorDiv(int a, int b) noexcept { return a >= 0 ? a / b : -((-a + b - 1) / b); }
    // Cents of scale degree `degree` (any whole number) above degree 0.
    double degreeCents(int degree) const noexcept {
        const int count = static_cast<int>(cents.size());
        const int period = floorDiv(degree, count), step = degree - period * count;
        return period * cents.back() + (step == 0 ? 0.0 : cents[static_cast<std::size_t>(step - 1)]);
    }
    // Cents of `note` above the mapping's middle note; false for a key the mapping leaves silent.
    bool centsAt(int note, double& out) const noexcept {
        const auto& m = mapping;
        if (note < m.first || note > m.last) return false;
        if (m.size == 0) { out = degreeCents(note - m.middle); return true; }
        const int offset = note - m.middle, repeat = floorDiv(offset, m.size), index = offset - repeat * m.size;
        if (index >= static_cast<int>(m.keys.size()) || m.keys[static_cast<std::size_t>(index)] < 0) return false;
        const double octave = m.octaveDegree == 0 ? cents.back() : degreeCents(m.octaveDegree);
        out = repeat * octave + degreeCents(m.keys[static_cast<std::size_t>(index)]);
        return true;
    }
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

// Reads a Scala keyboard mapping (.kbm): after '!' comments, the map size, first and last keys, middle note,
// reference key, reference frequency, formal octave degree, then one entry per key of the repeat (a degree or x).
// Missing trailing entries are silent keys. Whether it fits a tuning is ProjectTuning::problem()'s to say.
inline bool parseKeyboardMapping(const std::string& text, KeyboardMapping& out, std::string& error) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        auto line = trimmed(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (!line.empty() && line.front() != '!') lines.push_back(line.substr(0, line.find_first_of(" \t")));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (lines.size() < 7) { error = "This is not a Scala keyboard mapping: it needs seven settings before its keys."; return false; }
    auto whole = [](const std::string& t, int& value) {
        if (t.empty() || t.size() > 6) return false;
        const bool negative = t.front() == '-';
        const auto digits = t.substr(negative ? 1 : 0);
        if (digits.empty() || !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
        value = std::atoi(t.c_str());
        return true;
    };
    KeyboardMapping m;
    const char* names[] = {"map size", "first key", "last key", "middle note", "reference key"};
    int* fields[] = {&m.size, &m.first, &m.last, &m.middle, &m.reference};
    for (int i = 0; i < 5; ++i)
        if (!whole(lines[static_cast<std::size_t>(i)], *fields[i])) { error = std::string("The keyboard mapping's ") + names[i] + " is not a whole number."; return false; }
    char* stop = nullptr;
    m.referenceHz = std::strtod(lines[5].c_str(), &stop);
    if (stop != lines[5].c_str() + lines[5].size() || !std::isfinite(m.referenceHz)) { error = "The keyboard mapping's reference frequency is not a number."; return false; }
    if (!whole(lines[6], m.octaveDegree)) { error = "The keyboard mapping's octave degree is not a whole number."; return false; }
    if (m.size < 0 || m.size > KeyboardMapping::maxSize) { error = "A keyboard mapping repeats every 0 to 128 keys."; return false; }
    for (std::size_t i = 7; i < lines.size() && static_cast<int>(m.keys.size()) < m.size; ++i) {
        int degree = -1;
        if (lines[i] != "x" && lines[i] != "X" && !whole(lines[i], degree)) {
            error = "Key " + std::to_string(m.keys.size() + 1) + " of the keyboard mapping is not a degree or x."; return false;
        }
        m.keys.push_back(degree);
    }
    out = std::move(m);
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
