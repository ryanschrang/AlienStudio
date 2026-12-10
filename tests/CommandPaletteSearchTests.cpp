#include "CommandPaletteSearch.h"
#include <cstdlib>
#include <iostream>

using namespace alien::palette;

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

static Entry entry(int id, const char* label, const char* group = "File", bool enabled = true) {
    Entry e;
    e.id = id; e.label = label; e.group = group; e.enabled = enabled;
    return e;
}

// The ids of the ranked entries, in order.
static std::vector<int> ids(const std::vector<Entry>& entries, const std::vector<Match>& matches) {
    std::vector<int> out;
    for (const auto& m : matches) out.push_back(entries[(size_t) m.index].id);
    return out;
}

int main() {
    const std::vector<Entry> menu{
        entry(1, "New project", "File"), entry(2, "Open...", "File"), entry(3, "Save", "File"),
        entry(4, "Save as...", "File"), entry(5, "Undo", "Edit"), entry(6, "Zoom in", "View"),
    };

    // Empty and blank queries keep every entry in order with score 0; the limit applies.
    for (const char* q : {"", "   ", "\t "}) {
        const auto all = rank(menu, q);
        require(all.size() == menu.size(), "a blank query returns every entry");
        for (size_t i = 0; i < all.size(); ++i)
            require(all[i].index == (int) i && all[i].score == 0, "a blank query keeps the original order with score 0");
    }
    require(rank(menu, "", 3).size() == 3 && rank(menu, "", 3)[2].index == 2, "the limit truncates a blank query to the first entries");
    require(rank(menu, "", 0).empty() && rank(menu, "save", 0).empty(), "a limit of 0 returns nothing");
    require(rank({}, "x").empty() && rank({}, "").empty(), "no entries gives no results");

    // Case-insensitive, both ways.
    require(ids(menu, rank(menu, "UNDO")) == std::vector<int>{5}, "an upper-case query matches a mixed-case label");
    require(ids(menu, rank(menu, "uNdO")) == std::vector<int>{5}, "mixed case matches");
    require(ids(menu, rank(menu, "zoom IN")) == std::vector<int>{6}, "every word is case-insensitive");

    // Non-matching entries are dropped; absent words give an empty result, not a crash.
    require(rank(menu, "normalize").empty(), "an absent word returns an empty result");
    require(rank(menu, "reverb").empty(), "another absent word returns an empty result");
    require(rank(menu, "zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz").empty(), "a query longer than any label returns nothing");
    require(ids(menu, rank(menu, "undo")) == std::vector<int>{5}, "only matching entries are kept");

    // Multi-word: every word must match the label or the group.
    require(ids(menu, rank(menu, "save as")) == std::vector<int>{4}, "both words must match: only 'Save as...' has both");
    require(ids(menu, rank(menu, "save zoom")).empty(), "a word that matches nothing drops the entry");
    require(ids(menu, rank(menu, "  save    as  ")) == std::vector<int>{4}, "extra whitespace between and around words is ignored");

    // A group word matches: "file open" finds Open in File only.
    require(ids(menu, rank(menu, "file open")) == std::vector<int>{2}, "a group word plus a label word finds the entry");
    require(ids(menu, rank(menu, "edit")) == std::vector<int>{5}, "a group word alone finds that group's entries");
    {
        const std::vector<Entry> nested{entry(10, "Song one", "File > Open recent"), entry(11, "Open...", "File"), entry(12, "Close", "File")};
        const auto r = rank(nested, "recent");
        require(ids(nested, r) == std::vector<int>{10}, "a word of a nested group matches");
        require(ids(nested, rank(nested, "file recent")) == std::vector<int>{10}, "two group words match");
    }

    // Subsequence: scattered letters match (pinned: "svs" finds "Save as..."), but order matters.
    require(ids(menu, rank(menu, "svs")) == std::vector<int>{4}, "scattered letters in order match 'Save as...'");
    require(ids(menu, rank(menu, "nwp")) == std::vector<int>{1}, "scattered letters match 'New project'");
    require(rank(menu, "sng").empty(), "'sng' is not a subsequence of any label or group here");
    require(rank(menu, "ovs").size() == 0, "letters out of order do not match");

    // Ranking order: prefix > start of a label word > contiguous run > scattered letters.
    {
        const std::vector<Entry> e{
            entry(1, "Orphan"),            // scattered: o..p
            entry(2, "Stop"),              // contiguous run inside a word
            entry(3, "Recent open"),       // start of a label word
            entry(4, "Open"),              // label prefix
        };
        const auto r = rank(e, "op");
        require(ids(e, r) == (std::vector<int>{4, 3, 2, 1}), "prefix > word start > contiguous > scattered");
        for (size_t i = 1; i < r.size(); ++i) require(r[i - 1].score > r[i].score, "scores strictly descend across the tiers");
    }

    // A shorter label wins near-ties.
    {
        const std::vector<Entry> e{entry(1, "Save project as"), entry(2, "Save as"), entry(3, "Save")};
        const auto r = rank(e, "sa");
        require(ids(e, r) == (std::vector<int>{3, 2, 1}), "among equal match kinds the shorter label ranks first");
    }

    // Enabled outranks disabled at equal score; equal scores keep the original order.
    {
        const std::vector<Entry> e{entry(1, "Save", "File", false), entry(2, "Save", "File", true), entry(3, "Save", "File", true),
                                   entry(4, "Save", "File", false)};
        const auto r = rank(e, "save");
        require(ids(e, r) == (std::vector<int>{2, 3, 1, 4}), "enabled first, then original order within each");
        require(r[0].score == r[2].score, "the scores really were equal");
    }
    {
        // A disabled entry with a clearly better match still beats an enabled worse match: score dominates.
        const std::vector<Entry> e{entry(1, "Stop", "File", true), entry(2, "Open", "File", false)};
        require(ids(e, rank(e, "op")) == (std::vector<int>{2, 1}), "a better score beats the enabled flag");
    }
    {
        const std::vector<Entry> e{entry(7, "Alpha"), entry(8, "Alpha"), entry(9, "Alpha")};
        require(ids(e, rank(e, "alp")) == (std::vector<int>{7, 8, 9}), "equal scores keep original order");
    }

    // The limit truncates after sorting, so the best entries survive.
    {
        const std::vector<Entry> e{entry(1, "Orphan"), entry(2, "Stop"), entry(3, "Recent open"), entry(4, "Open")};
        const auto r = rank(e, "op", 2);
        require(r.size() == 2 && ids(e, r) == (std::vector<int>{4, 3}), "limit keeps the best matches, not the first ones");
        require(r[0].index == 3 && r[1].index == 2, "Match::index is an index into the given entries");
        require(rank(e, "op", 100).size() == 4, "a large limit returns all matches");
    }

    // Default limit is 50.
    {
        std::vector<Entry> many;
        for (int i = 0; i < 80; ++i) many.push_back(entry(i, "Command"));
        require(rank(many, "").size() == 50 && rank(many, "comm").size() == 50, "the default limit is 50");
        require(rank(many, "comm", 80).size() == 80, "an explicit larger limit lifts it");
    }

    // Entries with empty fields do not crash and match on what exists.
    {
        const std::vector<Entry> e{entry(1, "", ""), entry(2, "Save", "")};
        require(ids(e, rank(e, "save")) == std::vector<int>{2}, "empty label and group are handled");
        require(rank(e, "").size() == 2, "empty entries still list under a blank query");
    }

    std::cout << "Passed\n";
    return 0;
}
