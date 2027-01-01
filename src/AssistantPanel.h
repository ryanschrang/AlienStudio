#pragma once
// INTEL-01: the chord assistant's window, an idea board. Three progressions are worked out on this computer as soon as it
// opens: hear them, lock or swap single chords, ask for more ideas, add one to the song. The online assistant is an extra:
// off until the user turns it on and saves their own key, what it is sent can be read first, and it is asked on a
// background thread only when its button is pressed. Nothing changes the song before Add to song.
#include "Assistant.h"
#include "ChordAudition.h"
#include "ProgressionLibrary.h"
#include "ChordIdeaRow.h"
#include "CircleOfFifths.h"
#include "UiLocale.h"
#include "TrackRegistry.h"
#include "VoiceLeading.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>

namespace alien::assistant {

// What the user chose, kept in a small settings file. Never the key.
struct Preferences {
    bool enabled{};
    Provider provider{Provider::anthropic};
    juce::String claudeModel{defaultClaudeModel}, openaiModel;

    static Preferences load(const juce::File& file) {
        Preferences p;
        juce::var json;
        if (!file.existsAsFile() || file.getSize() > 65536 || juce::JSON::parse(file.loadFileAsString(), json).failed() || !json.isObject()) return p;
        p.enabled = static_cast<bool>(json["enabled"]);
        p.provider = json["provider"].toString() == "openai" ? Provider::openai : Provider::anthropic;
        if (const auto m = json["claudeModel"].toString().trim(); m.isNotEmpty()) p.claudeModel = m.substring(0, 100);
        p.openaiModel = json["openaiModel"].toString().trim().substring(0, 100);
        return p;
    }
    bool save(const juce::File& file) const {
        auto* o = new juce::DynamicObject();
        o->setProperty("enabled", enabled);
        o->setProperty("provider", provider == Provider::openai ? "openai" : "anthropic");
        o->setProperty("claudeModel", claudeModel);
        o->setProperty("openaiModel", openaiModel);
        return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithText(juce::JSON::toString(juce::var(o)));
    }
};

using Answer = std::function<void(int status, juce::String body)>;
using Transport = std::function<void(const Request&, std::shared_ptr<std::atomic<bool>> cancelled, Answer)>;

// Sends on its own thread and answers on the message thread. A cancelled request answers nothing.
inline void sendOverHttps(const Request& request, std::shared_ptr<std::atomic<bool>> cancelled, Answer answer) {
    juce::Thread::launch([request, cancelled, answer = std::move(answer)] {
        int status = 0;
        juce::String body;
        const auto url = juce::URL(request.url).withPOSTData(request.body);
        const auto options = juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
                                 .withExtraHeaders(request.headers)
                                 .withConnectionTimeoutMs(120000)
                                 .withNumRedirectsToFollow(0)
                                 .withStatusCode(&status);
        if (auto stream = url.createInputStream(options)) {
            juce::MemoryOutputStream collected;
            char buffer[4096];
            while (!cancelled->load() && collected.getDataSize() < 1u << 20) {
                const int read = stream->read(buffer, sizeof(buffer));
                if (read <= 0) break;
                collected.write(buffer, static_cast<std::size_t>(read));
            }
            body = collected.toUTF8();
        }
        juce::MessageManager::callAsync([cancelled, answer, status, body] { if (!cancelled->load()) answer(status, body); });
    });
}

// Where the chords can start. `key` tells the choices apart while the song changes; `bar` counts from 0.
struct StartChoice { juce::String key, label; int bar{}; };
struct HearChoice { TrackId track; juce::String name; };

class Panel final : public juce::Component, private juce::Timer {
public:
    struct Host {
        std::function<std::uint32_t()> project;                            // changes when another project is opened
        std::function<std::vector<StartChoice>()> starts;                  // at least one, the usual one first
        std::function<music::IdeaContext(int startBar, int bars)> ideas;   // what the song holds there
        std::function<juce::String(const juce::String& request, int startBar, int bars)> summary;   // exactly what would be sent
        std::function<Plan(const std::vector<ProposedChord>&, int startBar)> plan;                  // against the song as it is now
        std::function<juce::String(const Plan&)> apply;                    // empty on success, else why not
        // REQ-42: the chords plus drums, bass and keys on new tracks, as one Undo step. `done` gets why not, or nothing.
        std::function<void(const Plan&, int startBar, int bars, std::function<void(juce::String)> done)> backing;
        std::function<std::vector<HearChoice>()> tracks;                   // that can sound a chord, the usual one first
        std::function<int(TrackId)> trackRow;                              // -1 when it can no longer sound
        std::function<bool()> canPlay;                                     // false while the song plays
        std::function<void(int row, int note, float velocity)> play;       // velocity 0 releases the note
        std::function<void()> silence;                                     // releases every previewed note, wherever it went
        std::function<double(int startBar, int bar, int bars)> milliseconds;
        std::function<void()> more;                                       // AI-01: opens the melody, sound and layout help
        std::function<juce::String(Provider)> loadKey;
        std::function<bool(Provider, const juce::String&)> saveKey;
        Transport send = sendOverHttps;
    };

    Panel(Host hostCalls, juce::File preferencesFile) : host(std::move(hostCalls)), file(std::move(preferencesFile)), prefs(Preferences::load(file)) {
        enable.setButtonText("Use an online assistant");
        enable.setTooltip("Off by default. Nothing is sent until you turn this on and press Ask online AI.");
        enable.setToggleState(prefs.enabled, juce::dontSendNotification);
        provider.addItem(providerName(Provider::anthropic), 1);
        provider.addItem(providerName(Provider::openai), 2);
        provider.setSelectedId(prefs.provider == Provider::openai ? 2 : 1, juce::dontSendNotification);
        key.setPasswordCharacter('*');
        key.setTextToShowWhenEmpty("Paste your key here, then press Save key", juce::Colours::grey);
        prompt.setTextToShowWhenEmpty("Anything else for the online AI? (optional)", juce::Colours::grey);
        prompt.setInputRestrictions(maxPromptLength);
        sent.setMultiLine(true);
        sent.setReadOnly(true);
        part.addItemList({"Any", "Intro", "Verse", "Chorus", "Bridge"}, 1);
        mood.addItemList({"Any", "Happy", "Sad", "Dreamy", "Tense", "Hopeful"}, 1);
        mood.addItem(locale::tr(locale::Id::moodDark), 7);
        mood.addItem(locale::tr(locale::Id::moodUplifting), 8);
        genre.addItem(locale::tr(locale::Id::styleAny), 1);
        genre.addItem("Pop", 2); genre.addItem("Rock", 3); genre.addItem("House", 4); genre.addItem("Hip-hop", 5); genre.addItem("Jazz", 6);
        genre.setSelectedId(1, juce::dontSendNotification);
        genreLabel.setText(locale::tr(locale::Id::styleLabel), juce::dontSendNotification);
        passing.setButtonText(locale::tr(locale::Id::ideaPassing));   // REQ-43
        passing.setTooltip(locale::tr(locale::Id::ideaPassingTip));
        lift.addItem(locale::tr(locale::Id::ideaLiftNone), 1);
        lift.addItem(locale::tr(locale::Id::ideaLiftHalf), 2);
        lift.addItem(locale::tr(locale::Id::ideaLiftWhole), 3);
        lift.setSelectedId(1, juce::dontSendNotification);
        keyChoiceLabel.setText(locale::tr(locale::Id::chordPadsKey), juce::dontSendNotification);
        keyChoice.addItem(locale::tr(locale::Id::chordPadsProjectKey), 1);
        for (int i = 0; i < 24; ++i)
            keyChoice.addItem(juce::String(timeline::chordRootName(i % 12)) + " " + locale::tr(i < 12 ? locale::Id::chordPadsMajor : locale::Id::chordPadsMinor), i + 2);
        keyChoice.setSelectedId(1, juce::dontSendNotification);
        libraryButton.setButtonText(locale::tr(locale::Id::progressionMenu));
        libraryButton.setTooltip(locale::tr(locale::Id::progressionMenuTip));
        libraryButton.onClick = [this] { showLibrary(); };
        moreHelp.setButtonText(locale::tr(locale::Id::sketchOpen));
        moreHelp.setTooltip(locale::tr(locale::Id::sketchOpenTip));
        moreHelp.onClick = [this] { stopPlaying(); host.more(); };
        moreHelp.setName("Assistant more help");
        addChildComponent(moreHelp);
        moreHelp.setVisible(host.more != nullptr);
        circleButton.setButtonText(locale::tr(locale::Id::circleButton));
        circleButton.setTooltip(locale::tr(locale::Id::circleTip));
        dragButton.setButtonText(locale::tr(locale::Id::dragMidi));
        dragButton.setTooltip(locale::tr(locale::Id::dragMidiTip));
        dragButton.file = [this] { return midiOfChosenRow(); };
        for (const int bars : {4, 8, 16}) length.addItem(juce::String(bars) + " bars", bars);
        part.setSelectedId(1, juce::dontSendNotification);
        mood.setSelectedId(1, juce::dontSendNotification);
        length.setSelectedId(8, juce::dontSendNotification);
        hear.setTextWhenNoChoicesAvailable("No track with an instrument");
        hear.setTextWhenNothingSelected("No track with an instrument");

        const std::initializer_list<std::pair<juce::Component*, const char*>> names{{&enable, "Assistant enabled"}, {&provider, "Assistant provider"},
            {&model, "Assistant model"}, {&key, "Assistant API key"}, {&saveKeyButton, "Save assistant key"}, {&prompt, "Assistant request"},
            {&sent, "What will be sent"}, {&askButton, "Send to assistant"}, {&cancelButton, "Cancel assistant request"}, {&status, "Assistant status"},
            {&settingsButton, "Assistant settings"}, {&sharedButton, "Assistant shared toggle"}, {&part, "Assistant part"}, {&mood, "Assistant mood"},
            {&length, "Assistant length"}, {&start, "Assistant start"}, {&hear, "Assistant hear on"}, {&heading, "Assistant key"},
            {&lockButton, "Lock chord"}, {&swapButton, "Swap chord"}, {&reason, "Chord reason"}, {&moreButton, "More ideas"},
            {&backingButton, "Add backing track"}, {&genre, "Assistant style"}, {&keyChoice, "Assistant key choice"},
            {&circleButton, "Circle of fifths"}, {&libraryButton, "My progressions"}, {&dragButton, "Drag chords as MIDI"},
            {&passing, "Assistant passing chords"}, {&lift, "Assistant key change"}};
        for (const auto& [component, name] : names) { component->setName(name); addAndMakeVisible(component); }
        for (auto* label : std::initializer_list<juce::Label*>{&steps, &providerLabel, &modelLabel, &keyLabel, &note, &partLabel, &moodLabel,
                 &lengthLabel, &startLabel, &hearLabel, &sharedNote, &genreLabel, &keyChoiceLabel})
            addAndMakeVisible(label);
        for (auto& board : boards) {
            addAndMakeVisible(board.view);
            const int index = static_cast<int>(&board - boards.data());
            board.view.onChord = [this, index](int chord) { select(index, chord); };
            board.view.onPlay = [this, index] { playRow(index); };
            board.view.onAdd = [this, index] { add(index); };
        }
        boards[0].view.setColour(ui::colours::accent);
        boards[1].view.setColour(ui::colours::solo);
        boards[2].view.setColour(ui::colours::warning);
        boards[online].view.setColour(ui::colours::text);
        progressionFolder = file.getSiblingFile("Progressions");
        boards[mine].view.setColour(ui::colours::textDim);
        boards[mine].view.setHeading(locale::tr(locale::Id::progressionMine));

        steps.setText("The three ideas need no setup. An online AI service can add a fourth:\n1. Turn on the online assistant.\n2. Make a key on "
                      "your provider's website. It is like a password for your account, and the provider charges that account for each "
                      "request.\n3. Paste the key below and press Save key.", juce::dontSendNotification);
        note.setText("Your key is kept in Windows Credential Manager, never in your projects. Requests go to the provider you choose, "
                     "under your account and its terms. Claude Opus 5.6 requires 30-day data retention on the account.", juce::dontSendNotification);
        sharedNote.setText("Fixed instructions are also sent so the reply can be read as chords.", juce::dontSendNotification);
        for (auto* label : {&steps, &note, &sharedNote, &reason, &status}) label->setMinimumHorizontalScale(1.0f);
        for (auto* label : {&steps, &note, &reason, &status}) label->setJustificationType(juce::Justification::topLeft);
        reason.setColour(juce::Label::textColourId, ui::colours::textDim);
        lockButton.setTooltip("Keeps this chord when you press More ideas");
        moreButton.setTooltip("Writes new chords, except the ones you locked");
        moreButton.getProperties().set("style", "accent");
        backingButton.setButtonText(locale::tr(locale::Id::backingButton));
        backingButton.setTooltip(locale::tr(locale::Id::backingTip));
        backingButton.getProperties().set("style", "accent");
        // Short explanations for someone new to chords.
        boards[0].view.setHelp(locale::tr(locale::Id::ideaSafeTip));
        boards[1].view.setHelp(locale::tr(locale::Id::ideaColourTip));
        boards[2].view.setHelp(locale::tr(locale::Id::ideaBoldTip));
        backingButton.onClick = [this] { addBacking(); };
        sharedButton.setClickingTogglesState(true);

        enable.onClick = [this] { prefs.enabled = enable.getToggleState(); changedSettings(); };
        provider.onChange = [this] { prefs.provider = provider.getSelectedId() == 2 ? Provider::openai : Provider::anthropic; showProvider(); changedSettings(); };
        model.onTextChange = [this] {
            (prefs.provider == Provider::openai ? prefs.openaiModel : prefs.claudeModel) = model.getText().trim();
            changedSettings();
        };
        saveKeyButton.onClick = [this] {
            const auto entered = key.getText().trim();
            const bool saved = host.saveKey(prefs.provider, entered);
            say(!saved ? "The key could not be saved on this computer." : entered.isEmpty() ? "The key was removed." : "The key was saved.");
            if (saved && entered.isNotEmpty() && prefs.enabled) settingsOpen = false;
            key.clear();
            refresh();
        };
        settingsButton.onClick = [this] { settingsOpen = !settingsOpen; stopPlaying(); say({}); refresh(); };
        sharedButton.onClick = [this] { stopPlaying(); refresh(); };
        prompt.onTextChange = [this] { refresh(); };
        askButton.onClick = [this] { ask(); };
        cancelButton.onClick = [this] { stopAsking(); say("Stopped."); refresh(); };
        part.onChange = mood.onChange = length.onChange = genre.onChange = keyChoice.onChange = lift.onChange = [this] { write(); };
        passing.onClick = [this] { write(); };
        circleButton.onClick = [this] { showCircle(); };
        start.onChange = [this] {
            if (const auto i = start.getSelectedItemIndex(); i >= 0 && i < static_cast<int>(starts.size())) chosenStart = starts[static_cast<std::size_t>(i)].key;
            refresh();
        };
        hear.onChange = [this] {
            stopPlaying();
            if (const auto i = hear.getSelectedItemIndex(); i >= 0 && i < static_cast<int>(tracks.size())) chosenTrack = tracks[static_cast<std::size_t>(i)].track;
            refresh();
        };
        moreButton.onClick = [this] { ++take; write(); };
        lockButton.onClick = [this] { if (auto* c = selected()) { c->locked = !c->locked; showRow(chosenRow); refresh(); } };
        swapButton.onClick = [this] { showSwaps(); };
        showProvider();
        projectShown = host.project();
        refresh();   // also sets the size
        startTimer(idleMs);   // the song can change while the window is open
    }
    ~Panel() override { stopAsking(); stopPlaying(); }

    void paint(juce::Graphics& g) override { g.fillAll(ui::colours::surface); }
    void resized() override {
        auto area = getLocalBounds().reduced(12);
        const auto row = [&](int height) { auto r = area.removeFromTop(height); area.removeFromTop(6); return r; };
        auto r = row(28); settingsButton.setBounds(r.removeFromRight(90)); r.removeFromRight(6);
        if (host.more) { moreHelp.setBounds(r.removeFromRight(130)); r.removeFromRight(6); }
        heading.setBounds(r);
        status.setBounds(area.removeFromBottom(36));
        area.removeFromBottom(4);
        if (settingsOpen) {
            steps.setBounds(row(84));
            enable.setBounds(row(26));
            r = row(26); providerLabel.setBounds(r.removeFromLeft(90)); provider.setBounds(r.removeFromLeft(200));
            r = row(26); modelLabel.setBounds(r.removeFromLeft(90)); model.setBounds(r);
            r = row(26); keyLabel.setBounds(r.removeFromLeft(90)); saveKeyButton.setBounds(r.removeFromRight(90)); r.removeFromRight(6); key.setBounds(r);
            note.setBounds(row(56));
            return;
        }
        const auto field = [&](juce::Label& label, int labelWidth, juce::ComboBox& box, int width) {
            label.setBounds(r.removeFromLeft(labelWidth));
            box.setBounds(r.removeFromLeft(width));
            r.removeFromLeft(12);
        };
        r = row(26); field(partLabel, 40, part, 90); field(moodLabel, 48, mood, 110); field(genreLabel, 40, genre, 100); field(lengthLabel, 56, length, 90);
        r = row(26); field(startLabel, 40, start, 220); field(hearLabel, 60, hear, 190); field(keyChoiceLabel, 36, keyChoice, 140);
        r = row(26);   // the bottom row has no room for these beside More ideas and the backing track
        circleButton.setBounds(r.removeFromLeft(130)); r.removeFromLeft(6);
        dragButton.setBounds(r.removeFromLeft(150)); r.removeFromLeft(6);
        libraryButton.setBounds(r.removeFromLeft(160));
        r.removeFromLeft(6);
        passing.setBounds(r.removeFromLeft(130)); r.removeFromLeft(6);
        lift.setBounds(r);
        r = area.removeFromBottom(28);
        askButton.setBounds(r.removeFromRight(120)); r.removeFromRight(6);
        cancelButton.setBounds(askButton.getBounds());
        sharedButton.setBounds(r.removeFromRight(150)); r.removeFromRight(6);
        moreButton.setBounds(r.removeFromLeft(120)); r.removeFromLeft(6);
        if (host.backing) { backingButton.setBounds(r.removeFromLeft(170)); r.removeFromLeft(6); }
        prompt.setBounds(r);
        area.removeFromBottom(8);
        r = area.removeFromBottom(38);
        swapButton.setBounds(r.removeFromRight(80).withHeight(28)); r.removeFromRight(6);
        lockButton.setBounds(r.removeFromRight(80).withHeight(28)); r.removeFromRight(6);
        reason.setBounds(r);
        area.removeFromBottom(6);
        if (sharedButton.getToggleState()) {
            sharedNote.setBounds(area.removeFromBottom(20));
            sent.setBounds(area);
            return;
        }
        for (auto& board : boards) {
            if (board.chords.empty()) continue;
            board.view.setBounds(area.removeFromTop(rowHeight(board)));
            area.removeFromTop(rowGap);
        }
    }

    // REQ-44: keeps the row being looked at as a file, and brings a kept one back as the "Mine" row, in this key.
    juce::File progressionFolder;   // set by the constructor, beside the preferences
    bool saveRow() {
        const int index = chosenOrFirstRow();
        if (index < 0) return false;
        // The key the row was made in: with no project key set that is the one the ideas worked out.
        const auto key = music::ideaKey(request.song);
        const ProjectMusicalScale in{true, key.tonic, key.degrees[2] == 3 ? ScaleType::naturalMinor : ScaleType::major};
        const auto made = music::saveProgression(progressionFolder, boards[static_cast<std::size_t>(index)].chords, in);
        say(made == juce::File() ? locale::tr(locale::Id::progressionNotSaved)
                                 : locale::tr(locale::Id::progressionSaved) + " " + made.getFileNameWithoutExtension());
        return made != juce::File();
    }
    bool loadRow(const juce::File& saved) {
        auto chords = music::loadProgression(saved, request.song.scale);
        if (!chords) { say(locale::tr(locale::Id::progressionUnreadable)); return false; }
        stopPlaying();
        boards[mine].chords = std::move(*chords);
        explain(mine);
        showRow(mine);
        chosenRow = mine;
        chosenChord = 0;
        refresh();
        return true;
    }

    // What could take the place of the selected chord, best first, and putting one there. The Swap menu uses these.
    std::vector<music::ChordSuggestion> swaps() {
        const auto* c = selected();
        return c == nullptr ? std::vector<music::ChordSuggestion>{} : music::ideaSwaps(request, boards[static_cast<std::size_t>(chosenRow)].chords, static_cast<std::size_t>(chosenChord), 8);
    }
    void swapSelected(int root, ChordType quality) {
        auto* c = selected();
        if (c == nullptr) return;
        c->root = root;
        c->quality = quality;
        c->locked = true;   // a chord picked by hand is one to keep
        // REQ-43: passing chords lead into the chord that is there now.
        if (chosenRow < online)
            music::passingChords(request, static_cast<music::IdeaKind>(chosenRow), boards[static_cast<std::size_t>(chosenRow)].chords);
        explain(chosenRow);
        showRow(chosenRow);
        playChord(chosenRow, chosenChord);
        refresh();
    }
    const std::vector<music::IdeaChord>& row(int index) const { return boards[static_cast<std::size_t>(index)].chords; }

private:
    static constexpr int online = 3, mine = 4, idleMs = 300, playingMs = 10;
    struct Board {
        IdeaRow view;
        std::vector<music::IdeaChord> chords;
        explicit Board(const char* name) : view(name) {}
    };

    static constexpr int rowGap = 6;
    static int rowHeight(const Board& board) {
        const int lines = IdeaRow::linesFor(board.chords.size());
        return lines == 1 ? 58 : 10 + lines * 38;
    }
    // Just tall enough for the rows. Settings and What gets shared use the same space.
    int fittedHeight() const {
        int height = 274;   // everything above and below the rows, see resized()
        for (const auto& board : boards) if (!board.chords.empty()) height += rowHeight(board) + rowGap;
        return height;
    }

    void timerCallback() override {
        const auto send = [this](int row, int pitch, float velocity) { host.play(row, pitch, velocity); };
        if (player.step() >= 0) {
            if (!host.canPlay() || host.project() != projectShown || !chosenTrack || host.trackRow(*chosenTrack) != playingTrack) {
                // The track may have moved or gone, so its own note-offs might not reach the notes.
                stopPlaying();
                host.silence();
            } else player.advance(juce::Time::getMillisecondCounterHiRes(), send);
            if (player.step() >= 0) { showState(); return; }
            startTimer(idleMs);
        }
        refresh();
    }

    // ---- The rows ----
    int bars() const { return length.getSelectedId(); }
    int startBar() const {
        for (const auto& s : starts) if (s.key == chosenStart) return s.bar;
        return starts.empty() ? 0 : starts.front().bar;
    }
    // Asks for the three offline rows again. Locked chords stay.
    void write() {
        stopPlaying();
        request.part = static_cast<music::IdeaPart>(part.getSelectedId() - 1);
        request.mood = static_cast<music::IdeaMood>(mood.getSelectedId() - 1);
        request.bars = bars();
        request.take = take;
        request.style = static_cast<music::IdeaStyle>(genre.getSelectedId() - 1);
        request.passing = passing.getToggleState();
        request.lift = static_cast<music::IdeaLift>(juce::jmax(0, lift.getSelectedId() - 1));
        writtenStart = startBar();
        request.song = ideasAt(writtenStart, request.bars);
        for (int i = 0; i < online; ++i) {
            auto& board = boards[static_cast<std::size_t>(i)];
            board.chords = music::chordIdea(request, static_cast<music::IdeaKind>(i), board.chords);
        }
        explain(online);
        for (int i = 0; i <= mine; ++i) showRow(i);
        if (selected() == nullptr) chosenRow = chosenChord = -1;
        say({});
        refresh();
    }
    void explain(int index) {
        auto& chords = boards[static_cast<std::size_t>(index)].chords;
        for (std::size_t i = 0; i < chords.size(); ++i) chords[i].reason = music::ideaReason(request, chords, i);
    }
    void showRow(int index) {
        auto& board = boards[static_cast<std::size_t>(index)];
        board.view.setChords(board.chords, writtenStart + 1);
    }
    music::IdeaChord* selected() {
        if (chosenRow < 0) return nullptr;
        auto& chords = boards[static_cast<std::size_t>(chosenRow)].chords;
        return chosenChord >= 0 && chosenChord < static_cast<int>(chords.size()) ? &chords[static_cast<std::size_t>(chosenChord)] : nullptr;
    }
    void select(int index, int chord) {
        chosenRow = index;
        chosenChord = chord;
        playChord(index, chord);
        refresh();
    }
    void showLibrary() {
        const auto saved = music::savedProgressions(progressionFolder);
        juce::PopupMenu menu;
        menu.addItem(1, locale::tr(locale::Id::progressionSave), chosenOrFirstRow() >= 0);
        menu.addItem(2, locale::tr(locale::Id::progressionFolderOpen));
        if (!saved.isEmpty()) menu.addSeparator();
        for (int i = 0; i < saved.size() && i < 200; ++i) menu.addItem(10 + i, saved[i].getFileNameWithoutExtension());
        juce::Component::SafePointer<Panel> safe(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(libraryButton), [safe, saved](int picked) {
            if (safe == nullptr) return;
            if (picked == 1) safe->saveRow();
            else if (picked == 2) { safe->progressionFolder.createDirectory(); safe->progressionFolder.revealToUser(); }
            else if (picked >= 10 && picked - 10 < saved.size()) safe->loadRow(saved[picked - 10]);
        });
    }
    void showSwaps() {
        const auto choices = swaps();
        juce::PopupMenu menu;
        for (std::size_t i = 0; i < choices.size(); ++i)
            menu.addItem(static_cast<int>(i) + 1, juce::String(music::chordSymbol(choices[i].root, choices[i].quality)) + "   " + choices[i].reason);
        juce::Component::SafePointer<Panel> safe(this);
        const int row = chosenRow, chord = chosenChord;
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(swapButton), [safe, choices, row, chord](int picked) {
            if (safe == nullptr || picked <= 0 || safe->chosenRow != row || safe->chosenChord != chord) return;
            const auto& c = choices[static_cast<std::size_t>(picked - 1)];
            safe->swapSelected(c.root, c.quality);
        });
    }
    static std::vector<ProposedChord> proposal(const std::vector<music::IdeaChord>& chords, bool lockedOnly = false) {
        std::vector<ProposedChord> out;
        for (const auto& c : chords) if (c.locked || !lockedOnly) out.push_back({c.bar, c.bars, c.root, c.quality, c.passRoot, c.passQuality});
        return out;
    }
    void add(int index) {
        refresh();   // the start may have moved since the rows were last shown
        const auto& chords = boards[static_cast<std::size_t>(index)].chords;
        if (chords.empty()) return;
        const auto plan = host.plan(proposal(chords), startBar());
        const auto error = plan.ok ? host.apply(plan) : plan.error;
        const auto replaced = static_cast<int>(plan.removed.size());
        refresh();
        say(error.isNotEmpty() ? error
            : "Added to the chord track" + (replaced == 0 ? juce::String() : ", replacing " + juce::String(replaced) + (replaced == 1 ? " chord" : " chords"))
                  + ". One Undo removes it.");
    }

    // REQ-42: the row being looked at (or the first one), with a simple band under it.
    void addBacking() {
        refresh();
        if (backingBusy || !host.backing) return;
        int index = chosenRow;
        for (int i = 0; (index < 0 || boards[static_cast<std::size_t>(index)].chords.empty()) && i < static_cast<int>(boards.size()); ++i)
            index = boards[static_cast<std::size_t>(i)].chords.empty() ? -1 : i;
        if (index < 0) return;
        const auto plan = host.plan(proposal(boards[static_cast<std::size_t>(index)].chords), startBar());
        if (!plan.ok) { say(plan.error); return; }
        stopPlaying();
        backingBusy = true;
        backingButton.setEnabled(false);
        juce::Component::SafePointer<Panel> safe(this);
        host.backing(plan, startBar(), bars(), [safe](juce::String error) {
            if (safe == nullptr) return;
            safe->backingBusy = false;
            safe->refresh();
            safe->say(error.isNotEmpty() ? error : locale::tr(locale::Id::backingDone));
        });
    }

    // REQ-34: the key picker replaces the project's key for the ideas; the project keeps its own.
    music::IdeaContext ideasAt(int startBar, int bars) const {
        auto out = host.ideas(startBar, bars);
        const int picked = keyChoice.getSelectedId() - 2;
        if (picked >= 0) out.scale = {true, picked % 12, picked >= 12 ? ScaleType::naturalMinor : ScaleType::major};
        return out;
    }
    void showCircle() {
        auto circle = std::make_unique<CircleOfFifths>(request.song.scale);
        juce::Component::SafePointer<Panel> safe(this);
        circle->onChord = [safe](int root, ChordType quality) {
            if (safe != nullptr) safe->begin(-1, -1, {{nearestVoicing(root, quality, {}), 900.0}});
        };
        juce::CallOutBox::launchAsynchronously(std::move(circle), circleButton.getScreenBounds(), nullptr);
    }
    // The row being looked at (or the first one with chords), or -1.
    int chosenOrFirstRow() const {
        if (chosenRow >= 0 && !boards[static_cast<std::size_t>(chosenRow)].chords.empty()) return chosenRow;
        for (int i = 0; i < static_cast<int>(boards.size()); ++i)
            if (!boards[static_cast<std::size_t>(i)].chords.empty()) return i;
        return -1;
    }
    // A temporary MIDI file of that row, four beats a bar, to drop on the Piano Roll or another program.
    juce::File midiOfChosenRow() const {
        const int index = chosenOrFirstRow();
        if (index < 0) return {};
        juce::MidiMessageSequence sequence;
        const int quarter = 960;
        ChordPitches before;
        for (const auto& c : boards[static_cast<std::size_t>(index)].chords) {
            const double from = (c.bar - 1) * 4.0 * quarter, to = from + c.bars * 4.0 * quarter;
            const double half = c.passRoot >= 0 ? to - 2.0 * quarter : to;
            const auto write = [&](int root, ChordType quality, double start, double end) {
                before = nearestVoicing(root, quality, before);
                for (std::size_t i = 0; i < before.count; ++i) {
                    sequence.addEvent(juce::MidiMessage::noteOn(1, before.values[i], 0.8f), start);
                    sequence.addEvent(juce::MidiMessage::noteOff(1, before.values[i]), end);
                }
            };
            write(c.root, c.quality, from, half);
            if (c.passRoot >= 0) write(c.passRoot, c.passQuality, half, to);
        }
        sequence.sort();
        juce::MidiFile midi;
        midi.setTicksPerQuarterNote(quarter);
        midi.addTrack(sequence);
        const auto target = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Alien Studio chords.mid");
        target.deleteFile();
        juce::FileOutputStream out(target);
        return out.openedOk() && midi.writeTo(out, 0) ? target : juce::File();
    }

    // ---- Hearing them ----
    // Each chord is played where the hand would find it after the one before, as a keyboard player would.
    // A passing chord is a step of its own; `cells`, when given, gets the chord each step belongs to.
    std::vector<ChordAudition::Step> steppedRow(int index, std::vector<int>* cells = nullptr) const {
        std::vector<ChordAudition::Step> out;
        ChordPitches before;
        int cell = 0;
        for (const auto& c : boards[static_cast<std::size_t>(index)].chords) {
            before = nearestVoicing(c.root, c.quality, before);
            const double ms = host.milliseconds(writtenStart, c.bar, c.bars);
            const double pass = c.passRoot >= 0 ? host.milliseconds(writtenStart, c.bar + c.bars - 1, 1) / 2.0 : 0.0;
            out.push_back({before, ms - pass});
            if (c.passRoot >= 0) {
                before = nearestVoicing(c.passRoot, c.passQuality, before);
                out.push_back({before, pass});
            }
            if (cells != nullptr) cells->insert(cells->end(), c.passRoot >= 0 ? 2u : 1u, cell);
            ++cell;
        }
        return out;
    }
    void playChord(int index, int chord) {
        std::vector<int> cells;
        const auto all = steppedRow(index, &cells);
        std::vector<ChordAudition::Step> mine;
        for (std::size_t i = 0; i < all.size(); ++i)
            if (cells[i] == chord) { mine.push_back(all[i]); mine.back().ms = juce::jlimit(300.0, 1500.0, mine.back().ms); }
        if (!mine.empty()) begin(index, chord, std::move(mine));
    }
    void playRow(int index) {
        if (soundingRow == index && !oneChord) { stopPlaying(); refresh(); return; }
        std::vector<int> cells;
        auto all = steppedRow(index, &cells);
        begin(index, -1, std::move(all));
        stepCells = std::move(cells);
        refresh();
    }
    void begin(int index, int chord, std::vector<ChordAudition::Step> chords) {
        stopPlaying();
        const int track = chosenTrack ? host.trackRow(*chosenTrack) : -1;
        if (track < 0 || !host.canPlay() || chords.empty()) return;
        playingTrack = track;
        soundingRow = index;
        oneChord = chord >= 0;
        firstChord = juce::jmax(0, chord);
        player.start(track, std::move(chords), juce::Time::getMillisecondCounterHiRes(), [this](int row, int pitch, float velocity) { host.play(row, pitch, velocity); });
        startTimer(playingMs);
    }
    void stopPlaying() {
        player.stop([this](int row, int pitch, float velocity) { host.play(row, pitch, velocity); });
        soundingRow = -1;
        showState();
    }
    void showState() {
        if (player.step() < 0) soundingRow = -1;
        const bool canHear = chosenTrack.has_value() && host.canPlay();
        for (int i = 0; i < static_cast<int>(boards.size()); ++i)
            boards[static_cast<std::size_t>(i)].view.setState(i == chosenRow ? chosenChord : -1, i != soundingRow || player.step() < 0 ? -1
                                                             : oneChord ? firstChord : player.step() < static_cast<int>(stepCells.size()) ? stepCells[static_cast<std::size_t>(player.step())] : -1,
                                                             i == soundingRow && !oneChord, canHear);
    }

    // ---- The online assistant ----
    Settings settings() const { return {prefs.provider, prefs.provider == Provider::openai ? prefs.openaiModel : prefs.claudeModel}; }
    bool hasKey() const { return host.loadKey(prefs.provider).isNotEmpty(); }
    bool ready() const { return prefs.enabled && settings().model.isNotEmpty() && hasKey(); }
    juce::String asked() const {
        const auto picked = [](const juce::ComboBox& box) { return box.getSelectedId() > 1 ? box.getText() : juce::String(); };
        return composeRequest(picked(mood), picked(part), bars(), prompt.getText(), proposal(boards[online].chords, true));
    }
    void showProvider() {
        model.setText(settings().model, false);
        model.setTextToShowWhenEmpty("The model's name, from your provider", juce::Colours::grey);
        key.clear();
    }
    void changedSettings() { prefs.save(file); stopAsking(); say({}); refresh(); }
    void stopAsking() {
        if (cancelled) cancelled->store(true);
        cancelled.reset();
    }
    void ask() {
        if (cancelled) return;
        if (!ready()) {
            settingsOpen = true;
            stopPlaying();
            say("Nothing was sent. Set up the online assistant here first.");
            refresh();
            return;
        }
        refresh();
        const auto with = settings();
        const auto toSend = buildRequest(with, host.loadKey(prefs.provider), host.summary(asked(), startBar(), bars()));
        cancelled = std::make_shared<std::atomic<bool>>(false);
        say("Asking " + juce::String(providerName(with.provider)) + "...");
        refresh();
        juce::Component::SafePointer<Panel> safe(this);
        const auto token = cancelled;
        host.send(toSend, token, [safe, token, with](int code, juce::String body) {
            if (safe == nullptr || token->load() || safe->cancelled != token) return;
            safe->received(parseReply(with, code, body));
        });
    }
    void received(const Reply& reply) {
        cancelled.reset();
        if (!reply.ok) { say(reply.error); refresh(); return; }
        stopPlaying();
        auto& chords = boards[online].chords;
        const auto kept = proposal(chords, true);
        chords.clear();
        for (const auto& c : keepLocked(reply.chords, kept))
            chords.push_back({c.bar, c.bars, c.root, c.quality, std::any_of(kept.begin(), kept.end(), [&](const auto& k) { return k.bar == c.bar; }), {}});
        if (chosenRow == online) chosenRow = chosenChord = -1;
        explain(online);
        showRow(online);
        sharedButton.setToggleState(false, juce::dontSendNotification);
        say(reply.explanation);
        refresh();
    }

    // ---- What is shown ----
    void say(const juce::String& text) { status.setText(text, juce::dontSendNotification); }
    // Leaves an unchanged list alone, so an open menu is not disturbed.
    static void fill(juce::ComboBox& box, const juce::StringArray& names, juce::StringArray& shown, int selectedIndex) {
        if (names != shown) {
            box.clear(juce::dontSendNotification);
            box.addItemList(names, 1);
            shown = names;
        }
        box.setSelectedItemIndex(selectedIndex, juce::dontSendNotification);
    }
    // Reads the song again and shows what can be pressed. The timer calls it.
    void refresh() {
        if (host.project() != projectShown) {   // another project was opened: nothing here belongs to it
            projectShown = host.project();
            stopAsking();
            stopPlaying();
            for (auto& board : boards) board.chords.clear();
            chosenRow = chosenChord = writtenStart = -1;
            chosenStart.clear();
            chosenTrack.reset();
            take = 1;
            say({});
        }
        starts = host.starts();
        tracks = host.tracks();
        juce::StringArray startNames, trackNames;
        int startIndex = 0, trackIndex = tracks.empty() ? -1 : 0;
        for (std::size_t i = 0; i < starts.size(); ++i) {
            startNames.add(starts[i].label);
            if (starts[i].key == chosenStart) startIndex = static_cast<int>(i);
        }
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            trackNames.add(tracks[i].name);
            if (chosenTrack == tracks[i].track) trackIndex = static_cast<int>(i);
        }
        chosenStart = starts.empty() ? juce::String() : starts[static_cast<std::size_t>(startIndex)].key;
        chosenTrack = trackIndex < 0 ? std::nullopt : std::optional{tracks[static_cast<std::size_t>(trackIndex)].track};
        fill(start, startNames, shownStarts, startIndex);
        fill(hear, trackNames, shownTracks, trackIndex);
        hear.setEnabled(!tracks.empty());
        // The rows were written for one place and one key. Elsewhere, what they say about the melody would be wrong.
        if (startBar() != writtenStart || !(ideasAt(startBar(), 0).scale == request.song.scale)) { write(); return; }

        const bool busy = cancelled != nullptr, sharing = sharedButton.getToggleState() && !settingsOpen;
        for (auto* c : std::initializer_list<juce::Component*>{&provider, &model, &key, &saveKeyButton}) c->setEnabled(prefs.enabled && !busy);
        const bool saved = settingsOpen && hasKey();
        keyLabel.setText(saved ? "Key (saved)" : "Key", juce::dontSendNotification);
        heading.setText(settingsOpen ? juce::String("Settings") : "Key: " + juce::String(music::ideaKeyText(request.song)), juce::dontSendNotification);
        settingsButton.setButtonText(settingsOpen ? "Done" : "Settings");
        sharedButton.setButtonText(sharing ? "Back to the ideas" : "What gets shared");
        if (sharing)
            if (const auto now = host.summary(asked(), startBar(), bars()); now != sent.getText()) sent.setText(now, false);

        const auto* chosen = selected();
        reason.setText(chosen == nullptr ? juce::String("Click a chord to hear it, keep it or swap it.")
                                         : juce::String(music::chordSymbol(chosen->root, chosen->quality)) + ": " + chosen->reason, juce::dontSendNotification);
        lockButton.setButtonText(chosen != nullptr && chosen->locked ? "Unlock" : "Lock");
        lockButton.setEnabled(chosen != nullptr);
        swapButton.setEnabled(chosen != nullptr);

        for (auto* c : std::initializer_list<juce::Component*>{&steps, &enable, &providerLabel, &provider, &modelLabel, &model, &keyLabel, &key,
                 &saveKeyButton, &note})
            c->setVisible(settingsOpen);
        for (auto* c : std::initializer_list<juce::Component*>{&partLabel, &part, &moodLabel, &mood, &lengthLabel, &length, &startLabel, &start,
                 &hearLabel, &hear, &moreButton, &genreLabel, &genre, &keyChoiceLabel, &keyChoice, &dragButton, &circleButton, &libraryButton})
            c->setVisible(!settingsOpen);
        backingButton.setVisible(!settingsOpen && host.backing != nullptr);
        backingButton.setEnabled(!backingBusy && std::any_of(boards.begin(), boards.end(), [](const Board& b) { return !b.chords.empty(); }));
        for (auto* c : std::initializer_list<juce::Component*>{&reason, &lockButton, &swapButton}) c->setVisible(!settingsOpen && !sharing);
        // The online assistant's own controls stay out of the way until it is turned on.
        for (auto* c : std::initializer_list<juce::Component*>{&prompt, &sharedButton}) c->setVisible(!settingsOpen && prefs.enabled);
        askButton.setVisible(!settingsOpen && !busy);
        cancelButton.setVisible(!settingsOpen && busy);
        for (auto* c : std::initializer_list<juce::Component*>{&sent, &sharedNote}) c->setVisible(sharing);
        for (auto& board : boards) board.view.setVisible(!settingsOpen && !sharing && !board.chords.empty());
        showState();
        if (const int height = fittedHeight(); getWidth() != 760 || getHeight() != height) setSize(760, height);
        else resized();
    }

    Host host;
    juce::File file;
    Preferences prefs;
    std::array<Board, 5> boards{Board{"Safe"}, Board{"Colour"}, Board{"Bold"}, Board{"Online"}, Board{"Mine"}};
    music::IdeaRequest request;
    std::uint32_t projectShown{}, take{1};
    int writtenStart{-1}, chosenRow{-1}, chosenChord{-1};
    ChordAudition player;
    int playingTrack{-1}, soundingRow{-1}, firstChord{};
    bool oneChord{}, settingsOpen{};
    std::vector<int> stepCells;   // REQ-43: the chord each step of the sounding row belongs to
    std::vector<StartChoice> starts;
    std::vector<HearChoice> tracks;
    juce::String chosenStart;
    std::optional<TrackId> chosenTrack;
    juce::StringArray shownStarts, shownTracks;
    std::shared_ptr<std::atomic<bool>> cancelled;
    juce::ToggleButton enable;
    juce::Label heading, steps, providerLabel{{}, "Service"}, modelLabel{{}, "Model"}, keyLabel{{}, "Key"}, note, partLabel{{}, "Part"},
        moodLabel{{}, "Mood"}, lengthLabel{{}, "Length"}, startLabel{{}, "Start"}, hearLabel{{}, "Hear on"}, reason, sharedNote, status;
    // Dragged out of the window as a MIDI file.
    class DragMidi final : public juce::TextButton {
    public:
        std::function<juce::File()> file;
        void mouseDrag(const juce::MouseEvent& event) override {
            if (dragging || event.getDistanceFromDragStart() < 6 || !file) return;
            const auto made = file();
            if (!made.existsAsFile()) return;
            dragging = true;
            juce::Component::SafePointer<DragMidi> safe(this);
            juce::DragAndDropContainer::performExternalDragDropOfFiles({made.getFullPathName()}, false, this,
                [safe] { if (safe != nullptr) safe->dragging = false; });
        }
    private:
        bool dragging{};
    };
    juce::ComboBox provider, part, mood, length, start, hear, genre, keyChoice, lift;
    juce::ToggleButton passing;   // REQ-43
    juce::Label genreLabel, keyChoiceLabel;
    juce::TextButton circleButton, libraryButton, moreHelp;
    DragMidi dragButton;
    juce::TextEditor model, key, prompt, sent;
    juce::TextButton settingsButton{"Settings"}, sharedButton{"What gets shared"}, saveKeyButton{"Save key"}, askButton{"Ask online AI"},
        cancelButton{"Stop asking"}, moreButton{"More ideas"}, lockButton{"Lock"}, swapButton{"Swap"}, backingButton;
    bool backingBusy{};
};

} // namespace alien::assistant
