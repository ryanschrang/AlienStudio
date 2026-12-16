#include "TrackFolders.h"
#include <cstdio>

using alien::TrackFolders;
using alien::TrackId;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
    const TrackId a{1}, b{2}, c{3}, d{4};
    TrackFolders f;
    CHECK(f.empty() && f.valid());

    CHECK(f.create("x", {}) == 0);              // no members
    CHECK(f.create("x", {TrackId{}}) == 0);     // empty id
    CHECK(f.create("x", {a, a}) == 0);          // repeated member
    const auto drums = f.create("Drums", {a, b, c});
    CHECK(drums == 1 && f.valid());
    CHECK(f.create("Again", {c, d}) == 0);      // c is already in a folder
    CHECK(f.folderOf(b) && f.folderOf(b)->id == drums);
    CHECK(!f.folderOf(d));

    // Expanded folders hide nothing; collapsed ones hide all but the first member.
    CHECK(!f.hidden(a) && !f.hidden(b) && !f.hidden(c));
    CHECK(f.setCollapsed(drums, true));
    CHECK(!f.hidden(a) && f.hidden(b) && f.hidden(c) && !f.hidden(d));
    CHECK(f.toggle(drums) && !f.hidden(b));
    CHECK(!f.setCollapsed(99, true) && !f.toggle(99));

    // Removing the first member promotes the next one to the visible row.
    f.setCollapsed(drums, true);
    CHECK(f.removeTrack(a));
    CHECK(!f.hidden(b) && f.hidden(c));
    CHECK(f.removeTrack(b) && f.removeTrack(c));
    CHECK(f.empty());                            // an emptied folder goes away
    CHECK(!f.removeTrack(d));

    // addMember appends, and refuses a track that is already in a folder.
    TrackFolders h;
    const auto hid = h.create("H", {a});
    CHECK(h.addMember(hid, b) && h.folderOf(b)->id == hid && h.find(hid)->members.size() == 2);
    CHECK(!h.addMember(hid, b) && !h.addMember(99, c) && !h.addMember(hid, TrackId{}));
    h.setCollapsed(hid, true);
    CHECK(h.hidden(b) && !h.hidden(a));

    // Names are capped; ids are never reused after a removal.
    const auto next = f.create(std::string(200, 'n'), {a});
    CHECK(next == 2 && f.find(next)->name.size() == alien::maxFolderNameLength);
    CHECK(f.rename(next, "Short") && f.find(next)->name == "Short");
    CHECK(f.remove(next) && !f.remove(next));
    CHECK(f.create("Fresh", {a}) == 3);

    // Pruning after a track is deleted.
    TrackFolders g;
    g.create("G", {a, b});
    g.create("H", {c});
    CHECK(g.prune([&](TrackId id) { return id != b && id != c; }));
    CHECK(g.all().size() == 1 && g.all()[0].members.size() == 1);
    CHECK(!g.prune([](TrackId) { return true; }));

    // Limit.
    TrackFolders big;
    for (std::uint64_t i = 1; i <= alien::maxTrackFolders; ++i) CHECK(big.create("f", {TrackId{i}}) != 0);
    CHECK(big.create("over", {TrackId{1000}}) == 0);

    // restore refuses damaged state and keeps what it had.
    TrackFolders r;
    r.create("keep", {a});
    CHECK(!r.restore({{0, "z", false, {b}}}, 5));                       // id 0
    CHECK(!r.restore({{1, "z", false, {b}}, {1, "y", false, {c}}}, 5)); // duplicate id
    CHECK(!r.restore({{1, "z", false, {b}}, {2, "y", false, {b}}}, 5)); // shared member
    CHECK(!r.restore({{5, "z", false, {b}}}, 5));                       // id not below next
    CHECK(!r.restore({{1, "z", false, {}}}, 5));                        // empty folder
    CHECK(r.all().size() == 1 && r.all()[0].name == "keep");
    CHECK(r.restore({{1, "ok", true, {b, c}}}, 7) && r.hidden(c) && r.nextFolderId() == 7);

    std::printf(failures ? "%d failure(s)\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
