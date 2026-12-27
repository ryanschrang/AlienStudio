// PARITY-38: the instance that renders crossfade tails follows the insert's settings as they change (AraTailMirror.h).
#include "AraTailMirror.h"

#include <iostream>

static int failures = 0;
static void check(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; }
}

struct Knobs final : juce::AudioProcessor {
    Knobs() {
        addParameter(first = new juce::AudioParameterFloat(juce::ParameterID{"first", 1}, "First", juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f));
        addParameter(second = new juce::AudioParameterFloat(juce::ParameterID{"second", 1}, "Second", juce::NormalisableRange<float>(0.0f, 1.0f), 0.5f));
    }
    const juce::String getName() const override { return "Knobs"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
    juce::AudioParameterFloat* first{};
    juce::AudioParameterFloat* second{};
};

int main() {
    Knobs insert, tail;
    alien::ara::TailMirror mirror;
    check(!mirror.attached() && !mirror.takeStale(), "a new mirror is idle");

    mirror.attach(insert, tail);
    insert.second->setValueNotifyingHost(0.875f);
    check(tail.second->get() == 0.875f && tail.first->get() == 0.5f, "a parameter moved on the insert moves on the tail instance at once");
    insert.first->setValueNotifyingHost(0.125f);
    check(tail.first->get() == 0.125f, "and so does another");

    check(!mirror.takeStale(), "parameter moves alone do not ask for a whole copy");
    insert.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    check(mirror.takeStale(), "a change that is not a parameter asks for a whole copy");
    check(!mirror.takeStale(), "once");
    insert.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withLatencyChanged(true));
    check(!mirror.takeStale(), "a latency change does not");

    mirror.detach();
    insert.first->setValueNotifyingHost(1.0f);
    check(tail.first->get() == 0.125f, "after detach nothing is forwarded");
    {
        Knobs shortLived;
        alien::ara::TailMirror scoped;
        scoped.attach(insert, shortLived);
    }
    insert.first->setValueNotifyingHost(0.25f);   // would reach a dead instance if the mirror had not let go
    check(tail.first->get() == 0.125f, "a mirror that is gone has let go of the insert");

    if (failures == 0) std::cout << "ARA tail mirror passed\n";
    return failures == 0 ? 0 : 1;
}
