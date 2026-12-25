#pragma once
// INTEL-01: the assistant's dialog. Off until the user turns it on and saves their own key. The request is picked with
// buttons, the song details shared can be read, it is sent on a background thread only when Suggest chords is pressed,
// and nothing changes until Add to song.
#include "Assistant.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <atomic>
#include <functional>
#include <memory>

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

class Panel final : public juce::Component {
public:
    struct Host {
        std::function<juce::String(const juce::String& request)> summary;   // exactly what would be sent
        std::function<int()> startBar;                                     // the first bar the chords would go in, from 1
        std::function<Plan(const std::vector<ProposedChord>&)> plan;        // against the Song as it is now
        std::function<juce::String(const Plan&)> apply;                     // empty on success, else why not
        std::function<juce::String(Provider)> loadKey;
        std::function<bool(Provider, const juce::String&)> saveKey;
        Transport send = sendOverHttps;
    };

    Panel(Host hostCalls, juce::File preferencesFile) : host(std::move(hostCalls)), file(std::move(preferencesFile)), prefs(Preferences::load(file)) {
        enable.setButtonText("Use an online assistant");
        enable.setTooltip("Off by default. Nothing is sent until you turn this on and press Suggest chords.");
        enable.setToggleState(prefs.enabled, juce::dontSendNotification);
        provider.addItem(providerName(Provider::anthropic), 1);
        provider.addItem(providerName(Provider::openai), 2);
        provider.setSelectedId(prefs.provider == Provider::openai ? 2 : 1, juce::dontSendNotification);
        key.setPasswordCharacter('*');
        key.setTextToShowWhenEmpty("Paste your key here, then press Save key", juce::Colours::grey);
        prompt.setTextToShowWhenEmpty("For example: end on the home chord", juce::Colours::grey);
        prompt.setInputRestrictions(maxPromptLength);
        for (auto* view : {&sent, &result}) { view->setMultiLine(true); view->setReadOnly(true); }
        for (auto* child : std::initializer_list<juce::Component*>{&intro, &settingsButton, &steps, &enable, &providerLabel, &provider,
                 &modelLabel, &model, &keyLabel, &key, &saveKeyButton, &note, &moodLabel, &partLabel, &lengthLabel, &promptLabel, &prompt,
                 &startLabel, &sharedButton, &sent, &sharedNote, &sendButton, &cancelButton, &result, &acceptButton, &rejectButton})
            addAndMakeVisible(child);
        const std::initializer_list<std::pair<juce::Component*, const char*>> names{{&enable, "Assistant enabled"}, {&provider, "Assistant provider"},
            {&model, "Assistant model"}, {&key, "Assistant API key"}, {&saveKeyButton, "Save assistant key"}, {&prompt, "Assistant request"},
            {&sent, "What will be sent"}, {&sendButton, "Send to assistant"}, {&cancelButton, "Cancel assistant request"},
            {&result, "Assistant proposal"}, {&acceptButton, "Accept proposal"}, {&rejectButton, "Reject proposal"},
            {&settingsButton, "Assistant settings"}, {&sharedButton, "Assistant shared toggle"}};
        for (const auto& [component, name] : names) component->setName(name);
        addChoices(moods, {"Happy", "Sad", "Dreamy", "Tense", "Hopeful"}, "Assistant mood ");
        addChoices(parts, {"Intro", "Verse", "Chorus", "Bridge"}, "Assistant part ");
        addChoices(lengths, {"4", "8", "16"}, "Assistant length ");
        for (auto* length : lengths) length->setButtonText(length->getButtonText() + " bars");
        lengths[1]->setToggleState(true, juce::dontSendNotification);
        steps.setText("To get started:\n1. Turn on the online assistant.\n2. Make a key on your provider's website. It is like a password "
                      "for your account, and the provider charges that account for each request.\n3. Paste the key below and press Save key.",
                      juce::dontSendNotification);
        note.setText("Your key is kept in Windows Credential Manager, never in your projects. Requests go to the provider you choose, "
                     "under your account and its terms. Claude Opus 5.6 requires 30-day data retention on the account.", juce::dontSendNotification);
        sharedNote.setText("Fixed instructions are also sent so the reply can be read as chords.", juce::dontSendNotification);
        for (auto* label : {&steps, &note, &sharedNote}) label->setMinimumHorizontalScale(1.0f);
        sharedButton.setClickingTogglesState(true);
        enable.onClick = [this] { prefs.enabled = enable.getToggleState(); changedSettings(); };
        provider.onChange = [this] { prefs.provider = provider.getSelectedId() == 2 ? Provider::openai : Provider::anthropic; showProvider(); changedSettings(); };
        model.onTextChange = [this] {
            (prefs.provider == Provider::openai ? prefs.openaiModel : prefs.claudeModel) = model.getText().trim();
            changedSettings();
        };
        saveKeyButton.onClick = [this] {
            const auto entered = key.getText().trim();
            const bool saved = host.saveKey && host.saveKey(prefs.provider, entered);
            result.setText(!saved ? "The key could not be saved on this computer." : entered.isEmpty() ? "The key was removed." : "The key was saved.");
            if (saved && entered.isNotEmpty() && prefs.enabled) settingsOpen = false;
            key.clear();
            refresh();
        };
        settingsButton.onClick = [this] { settingsOpen = !settingsOpen; refresh(); };
        sharedButton.onClick = [this] { refresh(); };
        prompt.onTextChange = [this] { discard(); refresh(); };
        sendButton.onClick = [this] { send(); };
        cancelButton.onClick = [this] { stop(); result.setText("Stopped."); refresh(); };
        acceptButton.onClick = [this] { accept(); };
        rejectButton.onClick = [this] { discard(); result.setText("Discarded. Your song is unchanged."); refresh(); };
        showProvider();
        settingsOpen = !(prefs.enabled && hasKey());
        setSize(560, 620);
        refresh();
    }
    ~Panel() override { stop(); }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        const auto row = [&](int height) { auto r = area.removeFromTop(height); area.removeFromTop(6); return r; };
        auto r = row(28); settingsButton.setBounds(r.removeFromRight(90)); intro.setBounds(r);
        if (settingsOpen) {
            steps.setBounds(row(96));
            enable.setBounds(row(26));
            r = row(26); providerLabel.setBounds(r.removeFromLeft(90)); provider.setBounds(r.removeFromLeft(200));
            r = row(26); modelLabel.setBounds(r.removeFromLeft(90)); model.setBounds(r);
            r = row(26); keyLabel.setBounds(r.removeFromLeft(90)); saveKeyButton.setBounds(r.removeFromRight(90)); r.removeFromRight(6); key.setBounds(r);
            note.setBounds(row(56));
            result.setBounds(row(48));
            return;
        }
        const auto choices = [&](juce::Label& label, const juce::OwnedArray<juce::TextButton>& buttons) {
            auto line = row(30);
            label.setBounds(line.removeFromLeft(70));
            const int width = line.getWidth() / 5;   // five across, so every row's buttons are the same size
            for (auto* button : buttons) button->setBounds(line.removeFromLeft(width).reduced(3, 0));
        };
        choices(moodLabel, moods);
        choices(partLabel, parts);
        choices(lengthLabel, lengths);
        promptLabel.setBounds(row(20));
        prompt.setBounds(row(28));
        startLabel.setBounds(row(22));
        sharedButton.setBounds(row(26).removeFromLeft(160));
        if (sharedButton.getToggleState()) {
            sent.setBounds(row(130));
            sharedNote.setBounds(row(20));
        }
        r = row(32); sendButton.setBounds(r.removeFromLeft(160)); r.removeFromLeft(6); cancelButton.setBounds(r.removeFromLeft(90));
        r = area.removeFromBottom(30); acceptButton.setBounds(r.removeFromLeft(130)); r.removeFromLeft(6); rejectButton.setBounds(r.removeFromLeft(90));
        area.removeFromBottom(6);
        result.setBounds(area);
    }

private:
    Settings settings() const { return {prefs.provider, prefs.provider == Provider::openai ? prefs.openaiModel : prefs.claudeModel}; }
    void addChoices(juce::OwnedArray<juce::TextButton>& group, const juce::StringArray& labels, const juce::String& prefix) {
        for (const auto& label : labels) {
            auto* button = group.add(new juce::TextButton(label));
            button->setName(prefix + label);
            addAndMakeVisible(button);
            button->onClick = [this, &group, button] { choose(group, *button); };
        }
    }
    // One choice in a row. Clicking a picked mood or part unpicks it; a length is always picked.
    void choose(juce::OwnedArray<juce::TextButton>& group, juce::TextButton& clicked) {
        const bool picked = &group == &lengths || !clicked.getToggleState();
        for (auto* button : group) button->setToggleState(button == &clicked && picked, juce::dontSendNotification);
        discard();
        refresh();
    }
    static juce::String chosen(const juce::OwnedArray<juce::TextButton>& group) {
        for (auto* button : group) if (button->getToggleState()) return button->getName().fromLastOccurrenceOf(" ", false, false);
        return {};
    }
    juce::String request() const { return composeRequest(chosen(moods), chosen(parts), chosen(lengths).getIntValue(), prompt.getText()); }
    void showProvider() {
        model.setText(settings().model, false);
        model.setTextToShowWhenEmpty("The model's name, from your provider", juce::Colours::grey);
        key.clear();
        discard();
    }
    void changedSettings() { prefs.save(file); discard(); refresh(); }
    void discard() {
        stop();
        proposal.clear();
        result.clear();
    }
    void stop() {
        if (cancelled) cancelled->store(true);
        cancelled.reset();
    }
    bool hasKey() const { return host.loadKey && host.loadKey(prefs.provider).isNotEmpty(); }
    void refresh() {
        const bool on = prefs.enabled, busy = cancelled != nullptr, ready = on && hasKey() && settings().model.isNotEmpty();
        for (auto* c : std::initializer_list<juce::Component*>{&provider, &model, &key, &saveKeyButton}) c->setEnabled(on && !busy);
        prompt.setEnabled(on && !busy);
        for (auto* group : {&moods, &parts, &lengths})
            for (auto* button : *group) { button->setEnabled(on && !busy); button->setVisible(!settingsOpen); }
        keyLabel.setText(hasKey() ? "Key (saved)" : "Key", juce::dontSendNotification);
        intro.setText(settingsOpen ? "Settings" : ready ? "Pick what you want, then press Suggest chords." : "Open Settings to finish setting up.",
                      juce::dontSendNotification);
        settingsButton.setButtonText(settingsOpen ? "Done" : "Settings");
        startLabel.setText(host.startBar ? "Chords will start at bar " + juce::String(host.startBar()) + " (where the song loop starts)." : juce::String(),
                           juce::dontSendNotification);
        sharedButton.setButtonText(sharedButton.getToggleState() ? "Hide what gets shared" : "What gets shared");
        sent.setText(host.summary ? host.summary(request()) : juce::String());
        sendButton.setEnabled(ready && !busy);
        cancelButton.setEnabled(busy);
        acceptButton.setEnabled(on && !busy && !proposal.empty());
        rejectButton.setEnabled(!busy && !proposal.empty());
        for (auto* c : std::initializer_list<juce::Component*>{&steps, &enable, &providerLabel, &provider, &modelLabel, &model, &keyLabel, &key,
                 &saveKeyButton, &note})
            c->setVisible(settingsOpen);
        for (auto* c : std::initializer_list<juce::Component*>{&moodLabel, &partLabel, &lengthLabel, &promptLabel, &prompt, &startLabel,
                 &sharedButton, &sendButton, &cancelButton, &acceptButton, &rejectButton})
            c->setVisible(!settingsOpen);
        result.setVisible(!settingsOpen || !result.isEmpty());   // no empty box under Settings
        for (auto* c : std::initializer_list<juce::Component*>{&sent, &sharedNote}) c->setVisible(!settingsOpen && sharedButton.getToggleState());
        resized();
    }
    void send() {
        refresh();
        if (!sendButton.isEnabled() || !host.summary || !host.send) return;
        const auto with = settings();
        const auto toSend = buildRequest(with, host.loadKey(prefs.provider), host.summary(request()));
        proposal.clear();
        cancelled = std::make_shared<std::atomic<bool>>(false);
        result.setText("Asking " + juce::String(providerName(with.provider)) + "...");
        refresh();
        juce::Component::SafePointer<Panel> safe(this);
        const auto token = cancelled;
        host.send(toSend, token, [safe, token, with](int status, juce::String body) {
            if (safe == nullptr || token->load() || safe->cancelled != token) return;
            safe->received(parseReply(with, status, body));
        });
    }
    void received(const Reply& reply) {
        cancelled.reset();
        if (!reply.ok) { result.setText(reply.error); refresh(); return; }
        const auto plan = host.plan ? host.plan(reply.chords) : Plan{};
        if (!plan.ok) { result.setText(plan.error); refresh(); return; }
        proposal = reply.chords;
        result.setText(reply.explanation + "\n\n" + plan.preview);
        refresh();
    }
    void accept() {
        if (proposal.empty() || !host.plan || !host.apply) return;
        const auto plan = host.plan(proposal);   // again: the Song may have changed since the preview
        const auto error = plan.ok ? host.apply(plan) : plan.error;
        proposal.clear();
        result.setText(error.isEmpty() ? juce::String("Added to the chord track. One Undo removes it.") : error);
        refresh();
    }

    Host host;
    juce::File file;
    Preferences prefs;
    std::vector<ProposedChord> proposal;
    std::shared_ptr<std::atomic<bool>> cancelled;
    bool settingsOpen{};
    juce::ToggleButton enable;
    juce::Label intro, steps, providerLabel{{}, "Service"}, modelLabel{{}, "Model"}, keyLabel{{}, "Key"}, note, moodLabel{{}, "Mood"},
        partLabel{{}, "Part"}, lengthLabel{{}, "Length"}, promptLabel{{}, "Anything else? (optional)"}, startLabel, sharedNote;
    juce::ComboBox provider;
    juce::TextEditor model, key, prompt, sent, result;
    juce::OwnedArray<juce::TextButton> moods, parts, lengths;
    juce::TextButton settingsButton{"Settings"}, sharedButton{"What gets shared"}, saveKeyButton{"Save key"}, sendButton{"Suggest chords"},
        cancelButton{"Stop"}, acceptButton{"Add to song"}, rejectButton{"Discard"};
};

} // namespace alien::assistant
