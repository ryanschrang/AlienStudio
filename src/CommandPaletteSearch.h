#pragma once

#include <juce_core/juce_core.h>

#include "CommandRegistry.h"

#include <algorithm>
#include <functional>
#include <vector>

// Pure ranking for the command palette. Message thread only: it allocates freely.
namespace alien::palette {

struct Entry {
    int id{0};
    juce::String label, group, shortcut;  // group e.g. "File" or "File > Open recent"
    bool enabled{true};
};

// UISCALE-05: the palette's rows for a command registry, in registration order: every command that has a
// number, is listed in the palette and is shown now. The label, group and enabled state are the command's
// own; shortcutFor gives the shortcut text for a command id (the keymap's, so a rebound key shows).
inline std::vector<Entry> entriesFor(const commands::Registry& registry,
                                     const std::function<juce::String(const juce::String&)>& shortcutFor = {}) {
    std::vector<Entry> out;
    out.reserve(static_cast<std::size_t>(registry.size()));
    for (const auto& command : registry) {
        if (command.number == 0 || !command.inPalette || !command.visible()) continue;
        const auto label = command.text();
        if (label.isEmpty()) continue;
        out.push_back({command.number, label, command.group(), shortcutFor ? shortcutFor(command.id) : juce::String(), command.enabled()});
    }
    return out;
}

struct Match {
    int index{0};  // index into the entries given to rank()
    int score{0};
};

namespace detail {

// True when every character of `word` occurs in `text` in order (not necessarily adjacent).
inline bool isSubsequence(const juce::String& word, const juce::String& text) {
    int at = 0;
    const int n = text.length();
    for (int i = 0; i < word.length(); ++i) {
        while (at < n && text[at] != word[i]) ++at;
        if (at >= n) return false;
        ++at;
    }
    return true;
}

// True when `word` occurs in `label` starting at the beginning of a word (after a non-alphanumeric or at 0).
inline bool startsALabelWord(const juce::String& word, const juce::String& label) {
    for (int from = 0;;) {
        const int at = label.indexOf(from, word);
        if (at < 0) return false;
        if (at == 0 || !juce::CharacterFunctions::isLetterOrDigit(label[at - 1])) return true;
        from = at + 1;
    }
}

// Score of one lower-cased query word against a lower-cased label and haystack (label + " " + group); 0 = no match.
inline int scoreWord(const juce::String& word, const juce::String& label, const juce::String& haystack) {
    if (label.startsWith(word)) return 1000;
    if (startsALabelWord(word, label)) return 800;
    if (label.contains(word)) return 600;
    if (haystack.contains(word)) return 400;
    if (isSubsequence(word, label)) return 200;
    if (isSubsequence(word, haystack)) return 100;
    return 0;
}

}  // namespace detail

// Case-insensitive. A blank query returns every entry in order with score 0. Otherwise the query is split on
// whitespace and every word must match label + " " + group as a subsequence. Result is best first: higher score,
// then enabled before disabled, then original order. The limit applies after sorting.
inline std::vector<Match> rank(const std::vector<Entry>& entries, const juce::String& query, int limit = 50) {
    std::vector<Match> out;
    if (limit <= 0) return out;

    juce::StringArray words;
    words.addTokens(query.toLowerCase(), " \t\r\n", "");
    words.removeEmptyStrings();

    if (words.isEmpty()) {
        const int count = std::min<int>(limit, (int) entries.size());
        out.reserve((size_t) count);
        for (int i = 0; i < count; ++i) out.push_back({i, 0});
        return out;
    }

    for (size_t i = 0; i < entries.size(); ++i) {
        const juce::String label = entries[i].label.toLowerCase();
        const juce::String haystack = label + " " + entries[i].group.toLowerCase();
        int total = 0;
        bool all = true;
        for (const auto& word : words) {
            const int s = detail::scoreWord(word, label, haystack);
            if (s == 0) { all = false; break; }
            total += s;
        }
        if (!all) continue;
        // Word tiers are 200 or more apart, so this only separates near-ties: the shorter label wins.
        total -= std::min(label.length(), 99);
        out.push_back({(int) i, total});
    }

    std::stable_sort(out.begin(), out.end(), [&](const Match& a, const Match& b) {
        if (a.score != b.score) return a.score > b.score;
        const bool ea = entries[(size_t) a.index].enabled, eb = entries[(size_t) b.index].enabled;
        return ea && !eb;
    });
    if ((int) out.size() > limit) out.resize((size_t) limit);
    return out;
}

}  // namespace alien::palette
