#pragma once
// DJ-05: effect slots for the DJ decks, on the app's side of the module boundary.
//
// The DJ module is JUCE-free, so it cannot host effects itself. It calls insert() once per deck and chunk, after
// the deck's EQ and filter and before its fader, and this chain runs the deck's stock effects and hosted plugins
// on the audio in place. Each deck has three slots, run in order, each with bypass and a dry/wet mix.
//
// Threads. The audio thread only calls insert(). Everything else is for the message thread and takes a short
// spin lock on the deck's chain: while it holds it (to swap a slot) the audio thread plays that deck dry for the
// chunk instead of waiting. A plugin that crashes, throws or returns NaN is switched off and parked: like
// PluginRuntime, the chain never calls it again, not even to destroy it, because its state is unknown.
#include "DjModuleAbi.h"
#include "FaultGuard.h"
#include "StockEffects.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace alien::dj {

class DjFxChain {
public:
    static constexpr int decks = ALIEN_DJ_DECKS;
    static constexpr int slots = 3;

    struct SlotInfo {
        bool loaded{}, faulted{}, bypass{};
        float wet{1.0f};
        juce::String name, fault;
    };

    DjFxChain() = default;
    DjFxChain(const DjFxChain&) = delete;
    DjFxChain& operator=(const DjFxChain&) = delete;

    // Message thread, before audio starts (and again if the device changes). Prepares every loaded slot.
    void prepare(double sampleRate, int maxBlock) {
        rate = sampleRate; block = std::max(1, maxBlock);
        for (auto& channel : dry) channel.assign(static_cast<std::size_t>(block), 0.0f);
        for (int d = 0; d < decks; ++d) {
            Lock lock(chains[static_cast<std::size_t>(d)]);
            for (auto& slot : chains[static_cast<std::size_t>(d)].slot)
                if (slot && !slot->faulted.load()) prepareSlot(*slot);
        }
    }

    // Message thread. Takes a stock effect by its catalogue id. False, with `error` set, when it cannot go in.
    bool setStock(int deck, int slot, const juce::String& id, juce::String& error) {
        auto effect = stock::create(id);
        if (!effect) { error = "Unknown stock effect \"" + id + "\""; return false; }
        const juce::String name = effect->getName();
        return set(deck, slot, std::move(effect), name, error);
    }

    // Message thread. Puts a processor in a slot (replacing what was there). It must be a stereo effect.
    bool set(int deck, int slot, std::unique_ptr<juce::AudioProcessor> processor, const juce::String& name, juce::String& error) {
        if (!valid(deck, slot) || !processor) { error = "No such slot"; return false; }
        if (processor->getTotalNumInputChannels() != 2 || processor->getTotalNumOutputChannels() != 2) {
            error = name + " is not a stereo effect, so it cannot go on a deck";
            return false;
        }
        auto fresh = std::make_unique<Slot>();
        fresh->processor = std::move(processor);
        fresh->name = name;
        if (!prepareSlot(*fresh)) {
            error = name + " failed while it was being prepared, so it was not loaded";
            park(std::move(fresh));
            return false;
        }
        std::unique_ptr<Slot> old;
        {
            Lock lock(chains[static_cast<std::size_t>(deck)]);
            old = std::move(chains[static_cast<std::size_t>(deck)].slot[static_cast<std::size_t>(slot)]);
            chains[static_cast<std::size_t>(deck)].slot[static_cast<std::size_t>(slot)] = std::move(fresh);
        }
        retire(std::move(old));
        error.clear();
        return true;
    }

    void clear(int deck, int slot) {
        if (!valid(deck, slot)) return;
        std::unique_ptr<Slot> old;
        {
            Lock lock(chains[static_cast<std::size_t>(deck)]);
            old = std::move(chains[static_cast<std::size_t>(deck)].slot[static_cast<std::size_t>(slot)]);
        }
        retire(std::move(old));
    }

    void setBypass(int deck, int slot, bool bypassed) { if (auto* s = at(deck, slot)) s->bypass.store(bypassed); }
    void setWet(int deck, int slot, float wet) { if (auto* s = at(deck, slot)) s->wet.store(std::clamp(wet, 0.0f, 1.0f)); }
    // The deck's effective tempo in beats per minute, for effects that follow it (delay times, LFO rates).
    void setTempo(int deck, double bpm) {
        if (deck < 0 || deck >= decks) return;
        for (auto& slot : chains[static_cast<std::size_t>(deck)].slot)
            if (slot) slot->head.bpm.store(bpm > 1.0 ? bpm : 120.0);
        tempo[static_cast<std::size_t>(deck)].store(bpm > 1.0 ? bpm : 120.0);
    }

    SlotInfo info(int deck, int slot) const {
        SlotInfo out;
        if (const auto* s = at(deck, slot)) {
            out.loaded = true; out.name = s->name; out.bypass = s->bypass.load(); out.wet = s->wet.load();
            out.faulted = s->faulted.load(std::memory_order_acquire);
            if (out.faulted) out.fault = s->invalid.load() ? "returned invalid audio" : juce::String(fault::describe(s->fault));
        }
        return out;
    }
    // Message thread: for opening the slot's editor. Null when empty or faulted.
    juce::AudioProcessor* processor(int deck, int slot) const {
        const auto* s = at(deck, slot);
        return s != nullptr && !s->faulted.load() ? s->processor.get() : nullptr;
    }
    // How many processors have been parked after a fault (and never destroyed).
    std::size_t parkedCount() const { std::lock_guard<std::mutex> lock(parkMutex); return parked.size(); }

    // Audio thread. The signature the module calls (AlienDjInsertFn).
    static void insert(void* user, int deck, float* left, float* right, int frames) noexcept {
        static_cast<DjFxChain*>(user)->run(deck, left, right, frames);
    }

private:
    struct Head final : juce::AudioPlayHead {
        std::atomic<double> bpm{120.0};
        juce::Optional<PositionInfo> getPosition() const override {
            PositionInfo info;
            info.setBpm(bpm.load());
            info.setIsPlaying(true);
            return info;
        }
    };
    struct Slot {
        std::unique_ptr<juce::AudioProcessor> processor;
        juce::String name;
        Head head;
        std::atomic<bool> bypass{false}, faulted{false}, invalid{false};
        std::atomic<float> wet{1.0f};
        fault::Fault fault;   // written by the audio thread before `faulted` is released
    };
    struct Chain {
        std::array<std::unique_ptr<Slot>, slots> slot;
        std::atomic_flag busy = ATOMIC_FLAG_INIT;
    };
    // The message thread waits for the lock (the audio thread holds it for one chunk at most); the audio
    // thread only ever tries it.
    struct Lock {
        explicit Lock(Chain& c) : chain(c) { while (chain.busy.test_and_set(std::memory_order_acquire)) std::this_thread::yield(); }
        ~Lock() { chain.busy.clear(std::memory_order_release); }
        Chain& chain;
    };

    static bool valid(int deck, int slot) noexcept { return deck >= 0 && deck < decks && slot >= 0 && slot < slots; }
    Slot* at(int deck, int slot) const noexcept {
        return valid(deck, slot) ? chains[static_cast<std::size_t>(deck)].slot[static_cast<std::size_t>(slot)].get() : nullptr;
    }

    bool prepareSlot(Slot& slot) {
        slot.head.bpm.store(120.0);
        fault::Fault f;
        const bool ready = fault::guarded([&] {
            slot.processor->setPlayHead(&slot.head);
            slot.processor->setRateAndBufferSizeDetails(rate, block);
            slot.processor->prepareToPlay(rate, block);
        }, f);
        if (!ready) { slot.fault = f; slot.faulted.store(true, std::memory_order_release); }
        return ready;
    }

    // A slot that has faulted is never destroyed; one that has not is released and deleted under a guard.
    void retire(std::unique_ptr<Slot> slot) {
        if (!slot) return;
        if (slot->faulted.load(std::memory_order_acquire)) { park(std::move(slot)); return; }
        fault::Fault f;
        Slot* raw = slot.release();
        if (!fault::guarded([&] { raw->processor->releaseResources(); delete raw; }, f)) {
            std::lock_guard<std::mutex> lock(parkMutex);
            parked.push_back(raw);   // it faulted while unloading: leave it where it is
        }
    }
    void park(std::unique_ptr<Slot> slot) {
        if (!slot) return;
        std::lock_guard<std::mutex> lock(parkMutex);
        parked.push_back(slot.release());
    }

    void run(int deck, float* left, float* right, int frames) noexcept {
        if (deck < 0 || deck >= decks || frames <= 0 || frames > block) return;
        auto& chain = chains[static_cast<std::size_t>(deck)];
        if (chain.busy.test_and_set(std::memory_order_acquire)) return;   // being edited: this chunk plays dry
        for (auto& owned : chain.slot) {
            Slot* slot = owned.get();
            if (!slot || slot->bypass.load(std::memory_order_relaxed) || slot->faulted.load(std::memory_order_relaxed)) continue;
            const float wet = slot->wet.load(std::memory_order_relaxed);
            if (wet <= 0.0f) continue;
            const bool mix = wet < 0.999f;
            if (mix) {
                std::copy(left, left + frames, dry[0].data());
                std::copy(right, right + frames, dry[1].data());
            }
            float* channels[2] = {left, right};
            juce::AudioBuffer<float> view(channels, 2, frames);
            midi.clear();
            fault::Fault f;
            const bool completed = fault::guarded([&] { slot->processor->processBlock(view, midi); }, f);
            bool finite = completed;
            if (completed)
                for (int i = 0; i < frames; ++i)
                    if (!std::isfinite(left[i]) || !std::isfinite(right[i])) { finite = false; break; }
            if (!finite) {
                if (!completed) slot->fault = f; else slot->invalid.store(true);
                slot->faulted.store(true, std::memory_order_release);
                // Put back what came in, so this chunk is not the plugin's damage.
                if (mix) { std::copy(dry[0].data(), dry[0].data() + frames, left); std::copy(dry[1].data(), dry[1].data() + frames, right); }
                else { std::fill(left, left + frames, 0.0f); std::fill(right, right + frames, 0.0f); }
                continue;
            }
            if (mix) {
                const float keep = 1.0f - wet;
                for (int i = 0; i < frames; ++i) {
                    left[i] = dry[0][static_cast<std::size_t>(i)] * keep + left[i] * wet;
                    right[i] = dry[1][static_cast<std::size_t>(i)] * keep + right[i] * wet;
                }
            }
        }
        chain.busy.clear(std::memory_order_release);
    }

    std::array<Chain, decks> chains;
    std::array<std::atomic<double>, decks> tempo{};
    std::array<std::vector<float>, 2> dry;
    juce::MidiBuffer midi;
    double rate{48000.0};
    int block{512};
    mutable std::mutex parkMutex;
    std::vector<Slot*> parked;   // never destroyed: see the file comment
};

} // namespace alien::dj
