#pragma once
#include "AssistantHost.h"
#include <map>

// INTEL-01 chord assistant window on a real project: three rows with no key and nothing sent, every previewed note
// released, nothing changed before Add to song, one Undo step. The transport, the key store and the sound are fakes.
static void assistantPanelTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine);
    const auto file = juce::File::createTempFile("assistant.json");
    int refreshed = 0, sends = 0, silenced = 0, ons = 0;
    bool songPlays = false;
    std::map<std::pair<int, int>, int> held;
    const auto sounding = [&] { int n = 0; for (const auto& [note, count] : held) n += count; return n; };
    auto host = assistant::projectHost(c, engine, [&] { ++refreshed; });
    juce::String stored, sentBody;
    assistant::Answer answer;
    std::shared_ptr<std::atomic<bool>> flag;
    host.canPlay = [&] { return !songPlays; };
    host.play = [&](int row, int note, float velocity) { held[{row, note}] += velocity > 0 ? 1 : -1; ons += velocity > 0; };
    host.silence = [&] { ++silenced; };
    host.milliseconds = [](int, int, int bars) { return 40.0 * bars; };
    host.loadKey = [&](assistant::Provider) { return stored; };
    host.saveKey = [&](assistant::Provider, const juce::String& k) { stored = k; return true; };
    host.send = [&](const assistant::Request& r, std::shared_ptr<std::atomic<bool>> cancelled, assistant::Answer a) {
        ++sends; sentBody = r.body; flag = std::move(cancelled); answer = std::move(a);
    };
    auto owned = std::make_unique<assistant::Panel>(host, file);
    auto& panel = *owned;
    const std::function<juce::Component*(juce::Component&, const juce::String&)> find = [&](juce::Component& parent, const juce::String& name) -> juce::Component* {
        for (auto* component : parent.getChildren()) {
            if (component->getName() == name) return component;
            if (auto* inside = find(*component, name)) return inside;
        }
        return nullptr;
    };
    const auto child = [&](const juce::String& name) { auto* found = find(panel, name); require(found != nullptr, name.toRawUTF8()); return found; };
    const auto button = [&](const juce::String& name) { return dynamic_cast<juce::Button*>(child(name)); };
    const auto box = [&](const juce::String& name) { return dynamic_cast<juce::ComboBox*>(child(name)); };
    const auto text = [&](const juce::String& name) { return dynamic_cast<juce::Label*>(child(name))->getText(); };
    const auto click = [](juce::Button* b) { b->triggerClick(); pump(30); };
    const auto same = [](const std::vector<music::IdeaChord>& a, const std::vector<music::IdeaChord>& b) {
        return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const auto& x, const auto& y) { return x.root == y.root && x.quality == y.quality; });
    };

    // It opens with three rows, no key and nothing sent.
    for (int i = 0; i < 3; ++i) require(panel.row(i).size() == 8, "three rows of eight bars at once");
    require(panel.row(3).empty() && !child("Assistant API key")->isVisible() && child("Safe chord 1")->isVisible(), "no setup in the way");
    const int eightBars = panel.getHeight();
    require(child("Lock chord")->getY() - child("Bold")->getBottom() < 40, "no empty space under the rows");
    require(!button("Assistant enabled")->getToggleState() && sends == 0 && stored.isEmpty(), "the online assistant is off");
    require(text("Assistant key") == "Key: C major (no key set)", "the key is named");
    click(button("Send to assistant"));
    require(sends == 0 && child("Assistant API key")->isVisible() && text("Assistant status").contains("Nothing was sent"), "asking before setup sends nothing and opens Settings");
    click(button("Assistant settings"));
    require(!child("Assistant API key")->isVisible(), "Settings closes again");

    // Hearing: a chord, then a row, and every note is released.
    click(button("Safe chord 2"));
    require(sounding() >= 3 && ons >= 3, "a click plays the chord");
    click(button("Colour play"));
    require(sounding() >= 3 && button("Colour play")->getButtonText() == "Stop", "a new preview takes over");
    pump(600);
    require(sounding() == 0 && button("Colour play")->getButtonText() == "Play" && ons > 20, "the row plays to its end and falls silent");
    click(button("Bold play")); click(button("Bold play"));
    require(sounding() == 0, "Stop releases the notes");
    click(button("Bold play")); songPlays = true; pump(60);
    require(sounding() == 0 && silenced == 1, "starting the song ends a preview");
    pump(350);
    require(!button("Bold play")->isEnabled(), "and keeps it off");
    click(button("Safe chord 1")); require(sounding() == 0, "a click while the song plays only selects");
    songPlays = false; pump(350);
    require(button("Bold play")->isEnabled(), "until it stops");

    // Lock, swap and More ideas.
    const auto first = panel.row(0);
    click(button("Lock chord")); click(button("More ideas"));
    require(panel.row(0)[0].locked && panel.row(0)[0].root == first[0].root && !same(first, panel.row(0)), "More ideas keeps the locked chord and changes others");
    click(button("Safe chord 3"));
    const auto swaps = panel.swaps();
    require(swaps.size() == 8, "swaps are offered");
    panel.swapSelected(swaps[1].root, swaps[1].quality); pump(20);
    click(button("More ideas"));
    require(panel.row(0)[2].root == swaps[1].root && panel.row(0)[2].quality == swaps[1].quality && panel.row(0)[2].locked, "a swapped chord is kept");
    box("Assistant length")->setSelectedId(16, juce::sendNotificationSync);
    require(panel.row(1).size() == 16 && panel.row(0)[2].locked, "the length changes and locks stay");
    require(panel.getHeight() > eightBars && child("Bold chord 16")->getHeight() >= 30 && child("Bold")->getBottom() <= child("Lock chord")->getY(), "the window grows for rows of two lines");
    box("Assistant length")->setSelectedId(4, juce::sendNotificationSync);
    require(c.timeline().chords.empty() && refreshed == 0, "the song is still unchanged");

    // Add to song: one Undo.
    const auto added = panel.row(0);
    click(button("Safe add"));
    require(c.timeline().chords.size() == 4 && c.timeline().chords[2].root == added[2].root && refreshed == 1 && c.undoLabel() == "Add assistant chords", "Add writes the row");
    require(text("Assistant status").contains("One Undo removes it"), "and says so");
    require(box("Assistant start")->getNumItems() >= 2, "the next start can be after the last chord");
    click(button("Bold add"));
    require(c.timeline().chords.size() == 4 && text("Assistant status").contains("replacing 4 chords"), "chords in the way are replaced");
    c.undo(); c.undo(); require(c.timeline().chords.empty(), "Undo takes them away again");

    require(child("Circle of fifths")->getWidth() >= 100 && child("Drag chords as MIDI")->getWidth() >= 100, "buttons keep their room");

    // REQ-44: a row kept as a file comes back as its own row.
    panel.progressionFolder = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile("alien-progressions-" + juce::Uuid().toString());
    require(panel.saveRow(), "the row is saved");
    const auto kept = music::savedProgressions(panel.progressionFolder);
    require(kept.size() == 1 && panel.loadRow(kept[0]), "and listed and loaded");
    require(!panel.row(4).empty() && child("Mine chord 1")->isVisible(), "shown as my row");
    click(button("Mine play"));
    require(sounding() >= 3 && button("Mine play")->getButtonText() == "Stop", "my row's button stops it while it plays");
    click(button("Mine play"));
    require(sounding() == 0 && button("Mine play")->getButtonText() == "Play", "and plays it again afterwards");
    const auto moved = music::loadProgression(kept[0], {true, 2, ScaleType::major});
    require(moved && moved->size() == panel.row(4).size() && (*moved)[0].root == (panel.row(4)[0].root + 2) % 12, "it moves to the project's key");
    require(kept[0].replaceWithText("{\"format\":\"alien-progression\",\"version\":1,\"chords\":[{\"bar\":0}]}")
                && !music::loadProgression(kept[0], {}), "a damaged file is refused");
    panel.progressionFolder.deleteRecursively();

    // REQ-42: one button writes the chords with drums, bass and keys, as one Undo step.
    const int tracksBefore = c.document().trackCount();
    click(button("Add backing track"));
    pump(200);   // a drum kit's sounds are read off the message thread
    require(c.timeline().chords.size() == 4 && c.document().trackCount() == tracksBefore + 3 && c.undoLabel() == "Add backing track",
            "chords and three new tracks");
    int written = 0;
    for (const auto& region : c.timeline().regions) written += region.row >= tracksBefore;
    require(written >= 3, "each player wrote a part");
    c.undo();
    require(c.timeline().chords.empty() && c.document().trackCount() == tracksBefore, "one Undo removes it all");

    // The online assistant, once set up.
    click(button("Assistant settings")); click(button("Assistant enabled"));
    auto* key = dynamic_cast<juce::TextEditor*>(child("Assistant API key"));
    key->setText("test-key"); click(button("Save assistant key"));
    require(stored == "test-key" && key->getText().isEmpty() && !file.loadFileAsString().contains("test-key"), "the key goes to the store, not the settings file");
    require(!key->isVisible() && sends == 0, "saving the key closes Settings and sends nothing");
    box("Assistant part")->setSelectedId(5, juce::sendNotificationSync);
    box("Assistant mood")->setSelectedId(2, juce::sendNotificationSync);
    dynamic_cast<juce::TextEditor*>(child("Assistant request"))->setText("two bars", true);
    auto* shown = dynamic_cast<juce::TextEditor*>(child("What will be sent"));
    require(!shown->isVisible(), "What gets shared starts closed");
    click(button("Assistant shared toggle"));
    require(shown->isVisible() && shown->getText().contains("Write 4 bars of chords for a bridge. Mood: happy. Also: two bars") && shown->getText().contains("Chord track:")
            && !shown->getText().contains("JSON"), "and shows the request in plain words");
    const auto promised = shown->getText();
    require(sends == 0, "reading it sends nothing");
    click(button("Send to assistant"));
    juce::var body; require(juce::JSON::parse(sentBody, body).wasOk(), "a JSON request");
    require(sends == 1 && body["messages"][0]["content"].toString().removeCharacters("\r") == promised.removeCharacters("\r") && button("Cancel assistant request")->isVisible(),
            "exactly what was shown is sent, once");
    const juce::String reply = R"({"stop_reason":"end_turn","content":[{"type":"text","text":"{\"explanation\":\"Up a step.\",\"chords\":[{\"bar\":1,\"bars\":1,\"root\":\"D\",\"quality\":\"Minor\"},{\"bar\":2,\"bars\":2,\"root\":\"G\",\"quality\":\"Major\"}]}"}]})";
    answer(200, reply);
    require(panel.row(3).size() == 2 && child("Online chord 1")->isVisible() && text("Assistant status") == "Up a step." && c.timeline().chords.empty(), "the answer is a fourth row and changes nothing");
    require(child("Online")->getBottom() <= child("Lock chord")->getY(), "and there is room for it");
    click(button("Online chord 1")); click(button("Lock chord")); click(button("Send to assistant"));
    require(sentBody.contains("Keep these chords: D Minor in bar 1"), "asking again names the locked chord");
    answer(200, reply.replace(R"(\"D\")", R"(\"E\")"));
    require(panel.row(3)[0].root == 2 && panel.row(3)[0].locked, "and it stays whatever the answer says");
    click(button("Online add"));
    require(c.timeline().chords.size() == 2, "the online row is added like the others");
    c.undo(); require(c.timeline().chords.empty(), "one Undo removes it");
    click(button("Send to assistant")); click(button("Cancel assistant request"));
    require(flag->load(), "Stop drops the request");
    const auto before = panel.row(3);
    answer(200, reply);
    require(same(before, panel.row(3)), "a late answer is ignored");

    // Closing the window mid-row leaves no note sounding.
    click(button("Safe play")); require(sounding() >= 3, "playing");
    owned.reset();
    require(sounding() == 0, "closing the window releases the notes");

    // The melody by bar: a note clip counts; a drum track's and a muted one do not.
    {
        ProjectController song(engine);
        const auto place = [&](int row) {
            auto pasted = std::make_shared<song_clip::Pasted>();
            PianoRollPattern pattern;
            pattern.add(64, 0.0, 16.0, 0.8f);
            timeline::Region region;
            region.id = 1; region.row = row; region.source = -1; region.start = 0; region.length = 2 * 3840; region.clip = 1;
            pasted->placements[1] = {std::make_shared<const PianoRollPattern>(pattern), "Melody"};
            pasted->clips.regions.push_back(region);
            require(command::CommandEngine(song).batch({command::PasteSongClips{pasted, 0, 0}}, "Paste").ok, "a clip is placed");
        };
        place(0);
        require(assistant::melodyByBar(song.document(), 0, 4)[0] == (1u << 4), "the note is heard in its bar");
        require(assistant::melodyByBar(song.document(), 2, 2) == std::vector<std::uint16_t>({0, 0}), "and not after the clip");
        require(command::CommandEngine(song).batch({command::SetTrackSound{0, 0, true}}, "Drums").ok, "now a drum track");
        require(assistant::melodyByBar(song.document(), 0, 1)[0] == 0, "drums are not a melody");
    }
    file.deleteFile();
    std::cout << "PASS: chord assistant window" << std::endl;
}
