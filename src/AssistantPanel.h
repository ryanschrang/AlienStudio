#pragma once
// INTEL-01: the assistant's dialog. Off until the user turns it on and saves their own key. It shows the exact text
// that will be sent, sends it on a background thread only when Send is pressed, and changes nothing until Accept.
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
        std::function<Plan(const std::vector<ProposedChord>&)> plan;        // against the Song as it is now
        std::function<juce::String(const Plan&)> apply;                     // empty on success, else why not
        std::function<juce::String(Provider)> loadKey;
        std::function<bool(Provider, const juce::String&)> saveKey;
        Transport send = sendOverHttps;
    };

    Panel(Host hostCalls, juce::File preferencesFile) : host(std::move(hostCalls)), file(std::move(preferencesFile)), prefs(Preferences::load(file)) {
        enable.setButtonText("Use an online assistant");
        enable.setTooltip("Off by default. Nothing is sent until you turn this on and press Send.");
        enable.setToggleState(prefs.enabled, juce::dontSendNotification);
        provider.addItem(providerName(Provider::anthropic), 1);
        provider.addItem(providerName(Provider::openai), 2);
        provider.setSelectedId(prefs.provider == Provider::openai ? 2 : 1, juce::dontSendNotification);
        key.setPasswordCharacter('*');
        key.setTextToShowWhenEmpty("Paste your API key, then Save key", juce::Colours::grey);
        prompt.setTextToShowWhenEmpty("For example: four bars that lift into the chorus", juce::Colours::grey);
        prompt.setInputRestrictions(maxPromptLength);
        for (auto* view : {&sent, &result}) { view->setMultiLine(true); view->setReadOnly(true); }
        for (auto* child : std::initializer_list<juce::Component*>{&enable, &providerLabel, &provider, &modelLabel, &model, &keyLabel, &key,
                 &saveKeyButton, &promptLabel, &prompt, &sentLabel, &sent, &sendButton, &cancelButton, &result, &acceptButton, &rejectButton, &note})
            addAndMakeVisible(child);
        const std::initializer_list<std::pair<juce::Component*, const char*>> names{{&enable, "Assistant enabled"}, {&provider, "Assistant provider"},
            {&model, "Assistant model"}, {&key, "Assistant API key"}, {&saveKeyButton, "Save assistant key"}, {&prompt, "Assistant request"},
            {&sent, "What will be sent"}, {&sendButton, "Send to assistant"}, {&cancelButton, "Cancel assistant request"},
            {&result, "Assistant proposal"}, {&acceptButton, "Accept proposal"}, {&rejectButton, "Reject proposal"}};
        for (const auto& [component, name] : names) component->setName(name);
        note.setText("Requests go to the provider you choose, under your account and its terms. Keys are kept in Windows Credential Manager, "
                     "never in projects. Claude Opus 5.6 requires 30-day data retention on the account.", juce::dontSendNotification);
        note.setMinimumHorizontalScale(1.0f);
        enable.onClick = [this] { prefs.enabled = enable.getToggleState(); changedSettings(); };
        provider.onChange = [this] { prefs.provider = provider.getSelectedId() == 2 ? Provider::openai : Provider::anthropic; showProvider(); changedSettings(); };
        model.onTextChange = [this] {
            (prefs.provider == Provider::openai ? prefs.openaiModel : prefs.claudeModel) = model.getText().trim();
            changedSettings();
        };
        saveKeyButton.onClick = [this] {
            const bool saved = host.saveKey && host.saveKey(prefs.provider, key.getText().trim());
            result.setText(!saved ? "The key could not be saved on this computer." : key.getText().trim().isEmpty() ? "The key was removed." : "The key was saved.");
            key.clear();
            refresh();
        };
        prompt.onTextChange = [this] { discard(); refresh(); };
        sendButton.onClick = [this] { send(); };
        cancelButton.onClick = [this] { stop(); result.setText("Cancelled."); refresh(); };
        acceptButton.onClick = [this] { accept(); };
        rejectButton.onClick = [this] { discard(); result.setText("Rejected. Nothing was changed."); refresh(); };
        showProvider();
        refresh();
        setSize(560, 620);
    }
    ~Panel() override { stop(); }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        const auto row = [&](int height) { auto r = area.removeFromTop(height); area.removeFromTop(6); return r; };
        enable.setBounds(row(26));
        auto r = row(26); providerLabel.setBounds(r.removeFromLeft(90)); provider.setBounds(r.removeFromLeft(200));
        r = row(26); modelLabel.setBounds(r.removeFromLeft(90)); model.setBounds(r);
        r = row(26); keyLabel.setBounds(r.removeFromLeft(90)); saveKeyButton.setBounds(r.removeFromRight(90)); r.removeFromRight(6); key.setBounds(r);
        r = row(26); promptLabel.setBounds(r.removeFromLeft(90)); prompt.setBounds(r);
        sentLabel.setBounds(row(20));
        sent.setBounds(row(150));
        r = row(28); sendButton.setBounds(r.removeFromLeft(90)); r.removeFromLeft(6); cancelButton.setBounds(r.removeFromLeft(90));
        auto bottom = area.removeFromBottom(52); note.setBounds(bottom);
        r = area.removeFromBottom(28); acceptButton.setBounds(r.removeFromLeft(90)); r.removeFromLeft(6); rejectButton.setBounds(r.removeFromLeft(90));
        area.removeFromBottom(6);
        result.setBounds(area);
    }

private:
    Settings settings() const { return {prefs.provider, prefs.provider == Provider::openai ? prefs.openaiModel : prefs.claudeModel}; }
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
        const bool on = prefs.enabled, busy = cancelled != nullptr;
        for (auto* c : std::initializer_list<juce::Component*>{&provider, &model, &key, &saveKeyButton, &prompt}) c->setEnabled(on && !busy);
        keyLabel.setText(hasKey() ? "API key (set)" : "API key", juce::dontSendNotification);
        sent.setText(systemPrompt() + "\n\n" + (host.summary ? host.summary(prompt.getText()) : juce::String()));
        sendButton.setEnabled(on && !busy && hasKey() && settings().model.isNotEmpty() && prompt.getText().trim().isNotEmpty());
        cancelButton.setEnabled(busy);
        acceptButton.setEnabled(on && !busy && !proposal.empty());
        rejectButton.setEnabled(!busy && !proposal.empty());
    }
    void send() {
        refresh();
        if (!sendButton.isEnabled() || !host.summary || !host.send) return;
        const auto chosen = settings();
        const auto request = buildRequest(chosen, host.loadKey(prefs.provider), host.summary(prompt.getText()));
        proposal.clear();
        cancelled = std::make_shared<std::atomic<bool>>(false);
        result.setText("Waiting for " + juce::String(providerName(chosen.provider)) + "...");
        refresh();
        juce::Component::SafePointer<Panel> safe(this);
        const auto token = cancelled;
        host.send(request, token, [safe, token, chosen](int status, juce::String body) {
            if (safe == nullptr || token->load() || safe->cancelled != token) return;
            safe->received(parseReply(chosen, status, body));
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
    juce::ToggleButton enable;
    juce::Label providerLabel{{}, "Provider"}, modelLabel{{}, "Model"}, keyLabel{{}, "API key"}, promptLabel{{}, "Request"},
        sentLabel{{}, "What will be sent"}, note;
    juce::ComboBox provider;
    juce::TextEditor model, key, prompt, sent, result;
    juce::TextButton saveKeyButton{"Save key"}, sendButton{"Send"}, cancelButton{"Cancel"}, acceptButton{"Accept"}, rejectButton{"Reject"};
};

} // namespace alien::assistant
