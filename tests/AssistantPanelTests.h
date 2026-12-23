#pragma once
#include "AssistantHost.h"

// INTEL-01 assistant dialog on a real project: off by default, nothing sent before Send, nothing changed before
// Accept, one Undo step. The transport and key store are fakes.
static void assistantPanelTests() {
    using namespace alien;
    ToneEngine engine; ProjectController c(engine);
    const auto file = juce::File::createTempFile("assistant.json");
    int refreshed = 0, sends = 0;
    auto host = assistant::projectHost(c, [&] { ++refreshed; });
    juce::String stored, sentBody;
    assistant::Answer answer;
    std::shared_ptr<std::atomic<bool>> flag;
    host.loadKey = [&](assistant::Provider) { return stored; };
    host.saveKey = [&](assistant::Provider, const juce::String& k) { stored = k; return true; };
    host.send = [&](const assistant::Request& r, std::shared_ptr<std::atomic<bool>> cancelled, assistant::Answer a) {
        ++sends; sentBody = r.body; flag = std::move(cancelled); answer = std::move(a);
    };
    assistant::Panel panel(host, file);
    const auto child = [&](const char* name) -> juce::Component* {
        for (auto* component : panel.getChildren()) if (component->getName() == name) return component;
        require(false, "assistant control exists"); return nullptr;
    };
    auto* enable = dynamic_cast<juce::Button*>(child("Assistant enabled"));
    auto* key = dynamic_cast<juce::TextEditor*>(child("Assistant API key"));
    auto* prompt = dynamic_cast<juce::TextEditor*>(child("Assistant request"));
    auto* shown = dynamic_cast<juce::TextEditor*>(child("What will be sent"));
    auto* send = dynamic_cast<juce::Button*>(child("Send to assistant"));
    auto* accept = dynamic_cast<juce::Button*>(child("Accept proposal"));
    auto* reject = dynamic_cast<juce::Button*>(child("Reject proposal"));
    auto* result = dynamic_cast<juce::TextEditor*>(child("Assistant proposal"));
    const auto click = [](juce::Button* b) { b->triggerClick(); pump(30); };
    require(!enable->getToggleState() && !send->isEnabled() && !prompt->isEnabled(), "off by default");
    click(enable);
    key->setText("test-key"); click(dynamic_cast<juce::Button*>(child("Save assistant key")));
    require(stored == "test-key" && key->getText().isEmpty() && !file.loadFileAsString().contains("test-key"), "the key goes to the store, not the settings file");
    prompt->setText("two bars", juce::sendNotificationSync); pump(20);
    require(send->isEnabled() && sends == 0 && shown->getText().contains("two bars") && shown->getText().contains("Chord track:"), "the user sees what will be sent first");
    click(send);
    require(sends == 1 && !send->isEnabled() && !accept->isEnabled(), "one request, waiting");
    const auto reply = [] {
        return juce::String(R"({"stop_reason":"end_turn","content":[{"type":"text","text":"{\"explanation\":\"Up a step.\",\"chords\":[{\"bar\":1,\"bars\":1,\"root\":\"D\",\"quality\":\"Minor\"},{\"bar\":2,\"bars\":1,\"root\":\"G\",\"quality\":\"Major\"}]}"}]})");
    };
    answer(200, reply());
    require(accept->isEnabled() && result->getText().contains("D Minor") && c.timeline().chords.empty(), "a proposal is shown and nothing changes yet");
    click(reject);
    require(!accept->isEnabled() && c.timeline().chords.empty(), "Reject discards it");
    click(send); answer(200, reply()); click(accept);
    require(c.timeline().chords.size() == 2 && refreshed == 1 && c.undoLabel() == "Add assistant chords", "Accept adds the chords");
    c.undo(); require(c.timeline().chords.empty(), "one Undo removes them");
    click(send);
    click(dynamic_cast<juce::Button*>(child("Cancel assistant request")));
    require(flag->load() && !accept->isEnabled(), "Cancel drops the request");
    answer(200, reply());
    require(!accept->isEnabled() && c.timeline().chords.empty(), "a late answer is ignored");
    file.deleteFile();
    std::cout << "PASS: assistant dialog" << std::endl;
}
