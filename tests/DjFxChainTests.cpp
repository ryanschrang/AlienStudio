// DJ-05: the deck effect chain: order, bypass, wet/dry, tempo, faults, live swaps, and no allocation in insert().
#include "DjFxChain.h"
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>

using namespace alien::dj;

static thread_local std::size_t allocations{};
static thread_local bool counting{};
void* operator new(std::size_t n) { if (counting) ++allocations; if (auto* p = std::malloc(n ? n : 1)) return p; throw std::bad_alloc(); }
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

static int failures = 0;
static void check(bool ok, const char* message) { if (!ok) { std::cerr << "FAILED: " << message << '\n'; ++failures; } }

// A stereo test effect. mode: 0 gain, 1 NaN, 2 throws, 3 records the host tempo.
class Probe final : public juce::AudioProcessor {
public:
    Probe(int m, float g = 0.5f) : juce::AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::stereo()).withOutput("Out", juce::AudioChannelSet::stereo())), mode(m), gain(g) {}
    const juce::String getName() const override { return "Probe"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override {
        if (mode == 2) throw std::runtime_error("boom");
        if (mode == 3) { if (auto* h = getPlayHead()) if (auto p = h->getPosition()) if (auto bpm = p->getBpm()) seenBpm = *bpm; return; }
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int i = 0; i < b.getNumSamples(); ++i) b.getWritePointer(c)[i] = mode == 1 ? std::nanf("") : b.getReadPointer(c)[i] * gain;
    }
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
    int mode; float gain; double seenBpm{0.0};
};

static float run(DjFxChain& c, int deck, float in = 0.8f, int n = 256) {
    std::vector<float> l(static_cast<std::size_t>(n), in), r(static_cast<std::size_t>(n), in);
    DjFxChain::insert(&c, deck, l.data(), r.data(), n);
    return l.back();
}

int main() {
    juce::ScopedJuceInitialiser_GUI juceInit;
    DjFxChain chain; chain.prepare(48000.0, 512);
    juce::String error;
    check(run(chain, 0) == 0.8f && run(chain, 1) == 0.8f, "an empty chain leaves the audio bit for bit");

    check(chain.set(0, 0, std::make_unique<Probe>(0, 0.5f), "Half", error), "a stereo effect loads");
    check(run(chain, 0) == 0.4f && run(chain, 1) == 0.8f, "an effect changes its own deck only");
    check(chain.set(0, 1, std::make_unique<Probe>(0, 0.5f), "Half 2", error) && std::abs(run(chain, 0) - 0.2f) < 1e-6f, "slots run in order");
    chain.setBypass(0, 0, true);
    check(std::abs(run(chain, 0) - 0.4f) < 1e-6f, "bypass skips a slot");
    chain.setBypass(0, 0, false); chain.setWet(0, 0, 0.5f);
    check(std::abs(run(chain, 0) - 0.3f) < 1e-6f, "wet 0.5 mixes dry and processed: (0.8+0.4)/2 = 0.6, then the second slot halves it");
    chain.setWet(0, 0, 0.0f);
    check(std::abs(run(chain, 0) - 0.4f) < 1e-6f, "wet 0 plays the slot as bypassed");
    chain.clear(0, 0); chain.clear(0, 1);
    check(run(chain, 0) == 0.8f && !chain.info(0, 0).loaded, "clearing restores the dry sound");

    check(!chain.set(2, 0, std::make_unique<Probe>(0), "x", error) && !chain.set(0, 3, std::make_unique<Probe>(0), "x", error), "a bad slot is refused");
    check(chain.setStock(0, 0, "utility", error) && chain.info(0, 0).name == "Alien Utility" && chain.info(0, 0).loaded, "a stock effect loads by id");
    check(std::abs(run(chain, 0) - 0.8f) < 1e-4f, "stock Utility at its defaults passes the audio");
    check(!chain.setStock(0, 1, "nonesuch", error) && error.isNotEmpty(), "an unknown stock id is refused with a reason");
    chain.clear(0, 0);

    {   // host tempo reaches the effect
        auto probe = std::make_unique<Probe>(3); auto* raw = probe.get();
        chain.set(1, 0, std::move(probe), "Tempo", error);
        chain.setTempo(1, 128.0); run(chain, 1);
        check(std::abs(raw->seenBpm - 128.0) < 1e-9, "the effect sees the deck's tempo");
        chain.clear(1, 0);
    }
    {   // faults: NaN and exceptions switch the slot off, the dry audio carries on, and the processor is parked not destroyed
        const auto before = chain.parkedCount();
        chain.set(0, 0, std::make_unique<Probe>(1), "Nan", error);
        const auto out = run(chain, 0);
        check(std::isfinite(out) && chain.info(0, 0).faulted, "NaN output faults the slot");
        check(run(chain, 0) == 0.8f, "after a fault the audio passes dry");
        check(chain.info(0, 0).fault.contains("invalid"), "the fault says why");
        chain.clear(0, 0);
        check(chain.parkedCount() == before + 1, "a faulted processor is parked, never destroyed");
        chain.set(0, 0, std::make_unique<Probe>(2), "Throws", error);
        run(chain, 0);
        check(chain.info(0, 0).faulted && run(chain, 0) == 0.8f, "a thrown exception faults the slot and the audio goes on");
        chain.clear(0, 0);
    }
    {   // no allocation in insert, with mixing
        chain.set(0, 0, std::make_unique<Probe>(0), "A", error); chain.set(0, 1, std::make_unique<Probe>(0), "B", error);
        chain.setWet(0, 1, 0.5f);
        std::vector<float> l(256, 0.5f), r(256, 0.5f);
        DjFxChain::insert(&chain, 0, l.data(), r.data(), 256);
        counting = true; allocations = 0;
        for (int i = 0; i < 100; ++i) DjFxChain::insert(&chain, 0, l.data(), r.data(), 256);
        counting = false;
        check(allocations == 0, "insert allocates nothing");
        chain.clear(0, 0); chain.clear(0, 1);
    }
    {   // swapping while the audio thread runs
        std::atomic<bool> stop{false};
        std::thread audio([&] { std::vector<float> l(256, 0.3f), r(256, 0.3f); while (!stop) DjFxChain::insert(&chain, 0, l.data(), r.data(), 256); });
        for (int i = 0; i < 300; ++i) { chain.set(0, i % 3, std::make_unique<Probe>(0), "S", error); if (i % 2) chain.clear(0, (i + 1) % 3); }
        stop = true; audio.join();
        check(true, "live swaps survive");
    }
    if (failures == 0) std::cout << "DjFxChainTests passed\n";
    return failures == 0 ? 0 : 1;
}
