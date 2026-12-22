// PARITY-42: the project diff reports added, removed and changed values by path, in a stable order, compares lists by
// position, caps a huge diff, refuses what is not a project, and reads two saved projects' text.
#include "ProjectDiff.h"
#include <cstdlib>
#include <iostream>

using namespace alien::project_diff;

static void require(bool ok, const juce::String& message) {
    if (!ok) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}
static Result compare(const char* a, const char* b) {
    Result out; juce::String error;
    require(compareText(a, b, out, error), error);
    return out;
}

int main() {
    require(compare(R"({"version":1,"bpm":120,"clips":[[1,2],[3]]})", R"({"version":1,"bpm":120,"clips":[[1,2],[3]]})").same()
            && describe(Result{}) == "The projects are the same.", "identical projects have no differences");

    auto r = compare(R"({"bpm":120,"name":"a"})", R"({"bpm":128,"name":"a"})");
    require(r.changes.size() == 1 && r.changes[0].kind == Change::Kind::changed && r.changes[0].path == "bpm"
            && r.changes[0].before == "120" && r.changes[0].after == "128", "a changed value names its path and both values");

    r = compare(R"({"keep":1,"gone":true})", R"({"keep":1,"fresh":"x"})");
    require(r.changes.size() == 2 && r.changes[0].path == "fresh" && r.changes[0].kind == Change::Kind::added
            && r.changes[1].path == "gone" && r.changes[1].kind == Change::Kind::removed, "added and removed properties, in name order");

    r = compare(R"({"clips":[[{"pitch":60},{"pitch":62}]]})", R"({"clips":[[{"pitch":60},{"pitch":64},{"pitch":67}]]})");
    require(r.changes.size() == 2 && r.changes[0].path == "clips[0][1].pitch" && r.changes[0].after == "64"
            && r.changes[1].path == "clips[0][2]" && r.changes[1].kind == Change::Kind::added, "lists compare by position and report the extra elements");

    r = compare(R"({"a":[1,2,3]})", R"({"a":[1]})");
    require(r.changes.size() == 2 && r.changes[0].path == "a[1]" && r.changes[0].kind == Change::Kind::removed, "a shorter list removes the tail");

    r = compare(R"({"a":1})", R"({"a":"1"})");
    require(r.changes.size() == 1, "a number and text of the same digits differ");
    r = compare(R"({"a":{"b":1}})", R"({"a":[1]})");
    require(r.changes.size() == 1 && r.changes[0].path == "a", "an object against a list is one change at that path");

    // A huge diff stops at the cap and says so.
    juce::String many = "{\"a\":[", other = "{\"a\":[";
    for (int i = 0; i < 2500; ++i) { many << (i ? "," : "") << i; other << (i ? "," : "") << i + 1; }
    many << "]}"; other << "]}";
    r = compare(many.toRawUTF8(), other.toRawUTF8());
    require(r.changes.size() == maxChanges && r.truncated && describe(r).contains("stops at 2000"), "a huge diff stops at the cap");

    Result out; juce::String error;
    require(!compareText("not json", "{\"a\":1}", out, error) && error.contains("first"), "the first file must be a project");
    require(!compareText("{\"a\":1}", "[1]", out, error) && error.contains("second"), "the second file must be a project");

    const auto text = describe(compare(R"({"bpm":120,"clips":[[{"p":1}]],"x":1})", R"({"bpm":90,"clips":[[{"p":2}]],"y":1})"));
    require(text.startsWith("4 differences in 4 sections:") && text.contains("  bpm: 1") && text.contains("~ bpm: 120 -> 90")
            && text.contains("- x (was 1)") && text.contains("+ y = 1"), "the report counts sections and lists each difference");
    std::cout << "Project diff tests passed\n";
    return 0;
}
