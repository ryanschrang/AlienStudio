#pragma once
#include "DeviceWiring.h"

// REQ-21 slice 2: a Plug Studio device as one effect. It runs its own chain of stock effects in series, so a rack holds,
// saves, bypasses, copies and undoes it like any other stock effect. Its eight knobs are the device's face macros, as
// ordinary automatable parameters. Its state is the whole device: the chain with each tool's own state, and the macros.
// EXT-01: a device may instead be wired (DeviceWiring.h): the tools then run as its wires say.
// Included by StockEffects.h, which declares Effect and create() first.

namespace alien::stock {

namespace userdevice {
inline constexpr Info info{"userdevice", "User device", "A device built in Plug Studio, in one slot"};
inline constexpr int macros = 8;
inline constexpr std::array<const char*, macros> ids{"macro1", "macro2", "macro3", "macro4", "macro5", "macro6", "macro7", "macro8"};

struct Block { juce::String id, state; bool bypass{}; float wet{1.0f}; };
struct Target { int block{}; juce::String parameter; float from{0.0f}, to{1.0f}; };
struct Macro { juce::String name; float value{}; std::vector<Target> targets; };
struct Spec {
    juce::String name;
    juce::uint32 colour{};
    std::vector<Block> blocks;
    std::array<Macro, macros> knobs;
    bool wired{};                     // false: the blocks run in a chain, and `wires` is not read
    std::vector<wiring::Wire> wires;
};
// A tool a device cannot hold: another device (no nesting), and outboard hardware, which the host cannot reach inside one.
inline bool canHold(const juce::String& id) { return id != info.id && id != "external"; }
}  // namespace userdevice

class UserDeviceEffect final : public Effect, private juce::AudioProcessorListener {
public:
    static constexpr int maxBlocks = 103;   // a rack's own effect limit

private:
    struct Block {
        // `saved`: the state as loaded. `settled`: what the tool itself wrote straight after taking it. A tool that rounds a
        // value while loading still writes `saved` until something changes, so reopening does not mark the project edited.
        juce::String id, saved, settled;
        bool bypass{};
        float wet{1.0f};
        std::unique_ptr<Effect> fx;
        EffectSlotMix mix;
    };
    struct Aim { juce::RangedAudioParameter* parameter{}; float from{}, to{}; };
    struct Chain {
        std::vector<std::unique_ptr<Block>> blocks;
        std::array<std::vector<Aim>, userdevice::macros> aims;
        std::array<float, userdevice::macros> turned{};   // the knob values already passed on
        bool wired{};
        std::vector<wiring::Wire> wires;
        std::unique_ptr<wiring::Runner> runner;           // null for a chain
    };

    static auto latencyOf(const Chain& target) noexcept {
        return [&target](int b) noexcept {
            const auto& block = target.blocks[static_cast<std::size_t>(b)];
            return block->fx != nullptr ? block->fx->getLatencySamples() : 0;
        };
    }

public:

    UserDeviceEffect() : Effect(userdevice::info, layout()) {
        for (std::size_t i = 0; i < knobs.size(); ++i)
            knobs[i] = static_cast<MacroParameter*>(parameters.getParameter(userdevice::ids[i]));
    }
    ~UserDeviceEffect() override { detach(chain.get()); }

    // Message thread: the device this slot holds. `applyMacros` sets each mapped parameter from its knob, as a new slot
    // does; a saved slot already has those values in its tools' states.
    void load(const userdevice::Spec& spec, bool applyMacros) {
        const juce::ScopedLock state(stateLock);
        if (spec.wired && wiring::problem(spec.wires, static_cast<int>(spec.blocks.size())).isNotEmpty()) return;
        name = spec.name;
        colour = spec.colour;
        for (std::size_t i = 0; i < knobs.size(); ++i) {
            knobs[i]->setLabel(spec.knobs[i].name.isNotEmpty() ? spec.knobs[i].name : "Macro " + juce::String(static_cast<int>(i) + 1));
            knobs[i]->setValueNotifyingHost(juce::jlimit(0.0f, 1.0f, spec.knobs[i].value));
            mapped[i] = spec.knobs[i];
        }
        const auto count = std::min(spec.blocks.size(), static_cast<std::size_t>(maxBlocks));
        bool sameTools = chain != nullptr && chain->blocks.size() == count;
        for (std::size_t i = 0; sameTools && i < count; ++i)   // an empty state means the defaults: that needs a new tool
            sameTools = chain->blocks[i]->id == spec.blocks[i].id && spec.blocks[i].state.isNotEmpty();
        if (sameTools) {
            // The same tools (an Undo or Redo of a setting): they keep running, so tails are not cut.
            for (std::size_t i = 0; i < count; ++i) restore(*chain->blocks[i], spec.blocks[i]);
            const int tools = static_cast<int>(count);
            const bool kept = spec.wired && chain->runner != nullptr && chain->runner->sameShape(spec.wires, tools);
            auto runner = spec.wired && !kept ? std::make_unique<wiring::Runner>(spec.wires, tools, PluginRuntime::blockSize) : nullptr;
            {
                const juce::SpinLock::ScopedLockType lock(chainLock);
                for (std::size_t i = 0; i < count; ++i) {
                    chain->blocks[i]->bypass = spec.blocks[i].bypass;
                    chain->blocks[i]->wet = spec.blocks[i].wet;
                }
                if (kept) chain->runner->setLevels(spec.wires);
                else std::swap(chain->runner, runner);
                chain->wired = spec.wired;
                chain->wires = spec.wired ? spec.wires : std::vector<wiring::Wire>{};
                aim(*chain, applyMacros);
            }
        } else {
            auto next = std::make_unique<Chain>();
            for (std::size_t i = 0; i < count; ++i) {
                auto block = std::make_unique<Block>();
                block->id = spec.blocks[i].id;
                block->bypass = spec.blocks[i].bypass;
                block->wet = spec.blocks[i].wet;
                if (userdevice::canHold(block->id)) block->fx = create(block->id);
                restore(*block, spec.blocks[i]);
                if (block->fx != nullptr) block->fx->addListener(this);
                next->blocks.push_back(std::move(block));
            }
            next->wired = spec.wired;
            if (spec.wired) {
                next->wires = spec.wires;
                next->runner = std::make_unique<wiring::Runner>(spec.wires, static_cast<int>(count), PluginRuntime::blockSize);
            }
            aim(*next, applyMacros);
            if (prepared) prepare(*next);
            {
                const juce::SpinLock::ScopedLockType lock(chainLock);
                std::swap(chain, next);
            }
            detach(next.get());
        }
        updateLatency();
    }
    // Message thread: the device as it is now.
    userdevice::Spec spec() {
        const juce::ScopedLock state(stateLock);
        {
            const juce::SpinLock::ScopedLockType lock(chainLock);
            if (chain != nullptr) turn(*chain);   // a knob moved while nothing was processing
        }
        userdevice::Spec out;
        out.name = name;
        out.colour = colour;
        if (chain != nullptr) {
            out.wired = chain->wired;
            out.wires = chain->wires;
        }
        if (chain != nullptr)
            for (const auto& block : chain->blocks) {
                userdevice::Block b{block->id, block->saved, block->bypass, block->wet};
                if (block->fx != nullptr)
                    if (const auto current = written(*block->fx); current != block->settled || block->saved.isEmpty()) b.state = current;
                out.blocks.push_back(std::move(b));
            }
        for (std::size_t i = 0; i < knobs.size(); ++i) {
            out.knobs[i] = mapped[i];
            out.knobs[i].value = knobs[i]->get();
        }
        return out;
    }
    juce::String deviceName() const { const juce::ScopedLock state(stateLock); return name; }
    // The tool at `index` of the chain, or null.
    Effect* tool(std::size_t index) const noexcept {
        return chain != nullptr && index < chain->blocks.size() ? chain->blocks[index]->fx.get() : nullptr;
    }

    void prepareToPlay(double sampleRate, int) override {
        const juce::ScopedLock state(stateLock);
        const juce::SpinLock::ScopedLockType lock(chainLock);
        rate = sampleRate;
        if (chain != nullptr) prepare(*chain);
        prepared = true;
        updateLatency();
    }
    void releaseResources() override {
        const juce::ScopedLock state(stateLock);
        const juce::SpinLock::ScopedLockType lock(chainLock);
        if (chain != nullptr) for (auto& block : chain->blocks) if (block->fx != nullptr) block->fx->releaseResources();
    }
    void reset() override {
        const juce::SpinLock::ScopedTryLockType lock(chainLock);
        if (!lock.isLocked() || chain == nullptr) return;
        for (auto& block : chain->blocks) if (block->fx != nullptr) block->fx->reset();
        if (chain->runner != nullptr) chain->runner->reset();
    }
    void setNonRealtime(bool offline) noexcept override {
        juce::AudioProcessor::setNonRealtime(offline);
        const juce::SpinLock::ScopedLockType lock(chainLock);
        if (chain != nullptr) for (auto& block : chain->blocks) if (block->fx != nullptr) block->fx->setNonRealtime(offline);
    }
    double getTailLengthSeconds() const override { return tail.load(); }
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals noDenormals;
        if (!prepared || buffer.getNumChannels() < 2) return;
        const juce::SpinLock::ScopedTryLockType lock(chainLock);
        if (!lock.isLocked() || chain == nullptr) return;   // a state is being swapped in: the input passes
        turn(*chain);
        auto& blocks = chain->blocks;
        const auto run = [this, &blocks](int b, float* left, float* right, int count) noexcept {
            auto& block = *blocks[static_cast<std::size_t>(b)];
            if (block.fx == nullptr) return;
            std::copy_n(left, count, dry[0].data());
            std::copy_n(right, count, dry[1].data());
            float* channels[]{left, right};
            juce::AudioBuffer<float> view(channels, 2, count);
            midi.clear();
            block.fx->setPlayHead(getPlayHead());
            block.fx->processBlock(view, midi);
            // A tool that is off still runs and is mixed fully dry, so the slot's latency does not move.
            block.mix.process(left, right, dry[0].data(), dry[1].data(), count, block.fx->getLatencySamples(), block.bypass ? 0.0f : block.wet);
        };
        for (int start = 0; start < buffer.getNumSamples(); start += PluginRuntime::blockSize) {
            const int count = std::min(PluginRuntime::blockSize, buffer.getNumSamples() - start);
            auto* left = buffer.getWritePointer(0, start);
            auto* right = buffer.getWritePointer(1, start);
            if (chain->runner != nullptr)
                chain->runner->process(left, right, count, latencyOf(*chain), [&run, count](int b, float* l, float* r) noexcept { run(b, l, r, count); });
            else
                for (int b = 0; b < static_cast<int>(blocks.size()); ++b) run(b, left, right, count);
        }
    }
    void getStateInformation(juce::MemoryBlock& destination) override {
        const auto now = spec();
        juce::XmlElement xml(parameters.state.getType().toString());
        xml.setAttribute("version", now.wired ? 2 : 1);
        xml.setAttribute("name", now.name);
        xml.setAttribute("colour", juce::String::toHexString(static_cast<int>(now.colour)));
        for (const auto& b : now.blocks) {
            auto* e = xml.createNewChildElement("BLOCK");
            e->setAttribute("id", b.id);
            e->setAttribute("state", b.state);
            e->setAttribute("bypass", b.bypass ? 1 : 0);
            e->setAttribute("wet", static_cast<double>(b.wet));
        }
        for (std::size_t i = 0; i < now.knobs.size(); ++i) {
            const auto& macro = now.knobs[i];
            auto* e = xml.createNewChildElement("MACRO");
            e->setAttribute("name", macro.name);
            e->setAttribute("value", static_cast<double>(macro.value));
            for (const auto& t : macro.targets) {
                auto* target = e->createNewChildElement("TARGET");
                target->setAttribute("block", t.block);
                target->setAttribute("param", t.parameter);
                target->setAttribute("from", static_cast<double>(t.from));
                target->setAttribute("to", static_cast<double>(t.to));
            }
        }
        for (const auto& w : now.wires) {
            auto* e = xml.createNewChildElement("WIRE");
            e->setAttribute("from", w.from);
            e->setAttribute("to", w.to);
            e->setAttribute("level", static_cast<double>(w.level));
        }
        copyXmlToBinary(xml, destination);
    }
    void setStateInformation(const void* data, int size) override {
        const auto xml = getXmlFromBinary(data, size);
        if (!xml || !xml->hasTagName(parameters.state.getType().toString())) return;
        const auto number = [](const juce::XmlElement& e, const char* attribute, float fallback) {
            const auto v = static_cast<float>(e.getDoubleAttribute(attribute, fallback));
            return std::isfinite(v) ? juce::jlimit(0.0f, 1.0f, v) : fallback;
        };
        userdevice::Spec next;
        next.name = xml->getStringAttribute("name");
        next.colour = static_cast<juce::uint32>(xml->getStringAttribute("colour").getHexValue32());
        for (const auto* e : xml->getChildWithTagNameIterator("BLOCK"))
            next.blocks.push_back({e->getStringAttribute("id"), e->getStringAttribute("state"), e->getIntAttribute("bypass") != 0, number(*e, "wet", 1.0f)});
        std::size_t slot = 0;
        for (const auto* e : xml->getChildWithTagNameIterator("MACRO")) {
            if (slot >= next.knobs.size()) break;
            auto& macro = next.knobs[slot++];
            macro.name = e->getStringAttribute("name");
            macro.value = number(*e, "value", 0.0f);
            for (const auto* t : e->getChildWithTagNameIterator("TARGET"))
                macro.targets.push_back({t->getIntAttribute("block", -1), t->getStringAttribute("param"), number(*t, "from", 0.0f), number(*t, "to", 1.0f)});
        }
        // A wired state is taken whole or not at all: a wire that cannot be read leaves the slot as it was.
        next.wired = xml->getIntAttribute("version", 1) == 2;
        if (xml->getIntAttribute("version", 1) > 2) return;
        if (next.wired) {
            for (const auto* e : xml->getChildWithTagNameIterator("WIRE")) {
                if (!e->hasAttribute("from") || !e->hasAttribute("to") || !e->hasAttribute("level")) return;
                next.wires.push_back({e->getIntAttribute("from"), e->getIntAttribute("to"), static_cast<float>(e->getDoubleAttribute("level"))});
            }
            if (wiring::problem(next.wires, static_cast<int>(next.blocks.size())).isNotEmpty()) return;
        }
        load(next, false);
    }

private:
    class MacroParameter final : public juce::AudioParameterFloat {
    public:
        MacroParameter(const char* id, const juce::String& fallback)
            : juce::AudioParameterFloat(juce::ParameterID{id, 1}, fallback, juce::NormalisableRange<float>(0.0f, 1.0f), 0.0f,
                                        juce::AudioParameterFloatAttributes().withStringFromValueFunction(
                                            [](float v, int) { return juce::String(juce::roundToInt(v * 100.0f)) + " %"; })),
              label(fallback) {}
        juce::String getName(int maximum) const override { return label.substring(0, maximum); }
        void setLabel(const juce::String& text) { label = text; }
    private:
        juce::String label;
    };
    static Layout layout() {
        Layout l;
        for (int i = 0; i < userdevice::macros; ++i)
            l.add(std::make_unique<MacroParameter>(userdevice::ids[static_cast<std::size_t>(i)], "Macro " + juce::String(i + 1)));
        return l;
    }
    static void restore(Block& block, const userdevice::Block& from) {
        block.saved = from.state;
        juce::MemoryBlock bytes;
        if (block.fx != nullptr && from.state.isNotEmpty() && bytes.fromBase64Encoding(from.state))
            block.fx->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
        block.settled = block.fx != nullptr ? written(*block.fx) : juce::String{};
    }
    static juce::String written(Effect& effect) {
        juce::MemoryBlock bytes;
        effect.getStateInformation(bytes);
        return bytes.toBase64Encoding();
    }
    // Finds each macro target's parameter.
    void aim(Chain& target, bool apply) {
        for (std::size_t m = 0; m < mapped.size(); ++m) {
            target.aims[m].clear();
            for (const auto& t : mapped[m].targets) {
                if (t.block < 0 || static_cast<std::size_t>(t.block) >= target.blocks.size()) continue;
                auto* fx = target.blocks[static_cast<std::size_t>(t.block)]->fx.get();
                if (fx == nullptr) continue;
                if (auto* p = fx->parameters.getParameter(t.parameter)) target.aims[m].push_back({p, t.from, t.to});
            }
            target.turned[m] = apply ? -1.0f : knobs[m]->get();
        }
        turn(target);
    }
    // Passes each moved knob on to its targets. Any thread that holds the chain.
    void turn(Chain& target) noexcept {
        for (std::size_t m = 0; m < knobs.size(); ++m) {
            const float v = knobs[m]->get();
            if (v == target.turned[m]) continue;
            target.turned[m] = v;
            for (const auto& a : target.aims[m]) a.parameter->setValue(a.from + (a.to - a.from) * v);
        }
    }
    void prepare(Chain& target) {
        if (target.runner != nullptr) target.runner->reset();
        const double sampleRate = rate.load();
        for (auto& block : target.blocks) {
            if (block->fx == nullptr) continue;
            block->fx->setRateAndBufferSizeDetails(sampleRate, PluginRuntime::blockSize);
            block->fx->prepareToPlay(sampleRate, PluginRuntime::blockSize);
            const int latency = block->fx->getLatencySamples();
            block->mix.prepare(std::min(PluginRuntime::maxDelay, std::max(8192, latency * 2)), sampleRate, block->bypass ? 0.0f : block->wet);
        }
    }
    void updateLatency() {
        int latency = 0;
        double seconds = 0.0;
        if (chain != nullptr)
            for (const auto& block : chain->blocks)
                if (block->fx != nullptr) {
                    latency += block->fx->getLatencySamples();
                    seconds += block->fx->getTailLengthSeconds();
                }
        if (chain != nullptr && chain->runner != nullptr) latency = chain->runner->latency(latencyOf(*chain));
        tail = seconds;
        setLatencySamples(std::min(latency, PluginRuntime::maxDelay));
    }
    void detach(Chain* old) {
        if (old != nullptr) for (auto& block : old->blocks) if (block->fx != nullptr) block->fx->removeListener(this);
    }
    // A tool that changes something saved which is not a parameter (a learned noise, a recorded loop) says so for us.
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const juce::AudioProcessor::ChangeDetails& details) override {
        if (details.nonParameterStateChanged) updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
    }

    juce::CriticalSection stateLock;   // load, save and prepare
    juce::SpinLock chainLock;          // the audio thread only tries it
    std::unique_ptr<Chain> chain;
    std::atomic<double> tail{0.0};   // the tools' tails, added up at the last load or prepare
    std::array<MacroParameter*, userdevice::macros> knobs{};
    std::array<userdevice::Macro, userdevice::macros> mapped;
    juce::String name;
    juce::uint32 colour{};
    std::array<std::array<float, PluginRuntime::blockSize>, 2> dry{};
    juce::MidiBuffer midi;
};

}  // namespace alien::stock
