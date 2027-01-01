#pragma once
#include "DeviceAudition.h"
#include "PluginHost.h"

// REQ-21: the message thread's half of DeviceAudition.h: making the effects and setting them.
namespace alien {

inline std::unique_ptr<juce::AudioProcessor> DeviceAuditionChain::stockOf(const PluginState& state, juce::String& error) {
    juce::PluginDescription description;
    const auto xml = juce::parseXML(state.descriptionXml);
    if (xml == nullptr || !description.loadFromXml(*xml) || !stock::isStock(description)) { error = "Only Alien Studio's own effects can be auditioned."; return {}; }
    return instantiateStock(description, state, false, error);
}
inline std::shared_ptr<DeviceAuditionChain> DeviceAuditionChain::build(const PluginRackState& rack, int track, double rate, juce::String& error) {
    auto chain = std::shared_ptr<DeviceAuditionChain>(new DeviceAuditionChain(track, rate));
    for (const auto& effect : rack.effects) {
        auto processor = stockOf(effect, error);
        if (!processor) return {};
        processor->setRateAndBufferSizeDetails(rate, PluginRuntime::blockSize);
        processor->prepareToPlay(rate, PluginRuntime::blockSize);
        auto block = std::make_unique<Block>();
        block->device = effect.instanceId;
        block->description = effect.descriptionXml;
        block->state = effect.stateBase64;
        block->mix.prepare(PluginRuntime::maxDelay, rate, effect.wet);
        block->processor = std::move(processor);
        chain->blocks.push_back(std::move(block));
    }
    chain->follow(rack);
    return chain;
}
inline bool DeviceAuditionChain::follow(const PluginRackState& rack) {
    if (rack.effects.size() != blocks.size()) return false;
    for (std::size_t i = 0; i < blocks.size(); ++i)
        if (blocks[i]->device != rack.effects[i].instanceId || blocks[i]->description != rack.effects[i].descriptionXml) return false;
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        auto& block = *blocks[i];
        const auto& effect = rack.effects[i];
        block.wet.store(effect.wet, std::memory_order_relaxed);
        block.bypass.store(effect.bypass, std::memory_order_relaxed);
        // EXT-01: a wired device plays as its one slot; its wiring and tools are in the slot's state, not in parameters.
        if (dynamic_cast<stock::UserDeviceEffect*>(block.processor.get()) != nullptr) {
            juce::MemoryBlock bytes;
            if (effect.stateBase64 != block.state && bytes.fromBase64Encoding(effect.stateBase64))
                block.processor->setStateInformation(bytes.getData(), static_cast<int>(bytes.getSize()));
            block.state = effect.stateBase64;
            continue;
        }
        juce::String error;
        const auto wanted = stockOf(effect, error);
        if (!wanted) continue;
        const auto& from = wanted->getParameters();
        const auto& to = block.processor->getParameters();
        for (int p = 0; p < std::min(from.size(), to.size()); ++p) {
            float value = from[p]->getValue();
            if (const auto* named = dynamic_cast<const juce::AudioProcessorParameterWithID*>(from[p]))
                for (const auto& macro : rack.macros) for (const auto& target : macro.targets)   // as inserting the device sets them
                    if (target.instance == effect.instanceId && target.parameterId == named->paramID)
                        value = target.from + (target.to - target.from) * macro.value;
            if (std::abs(to[p]->getValue() - value) > 1.0e-6f) to[p]->setValue(value);
        }
    }
    return true;
}

} // namespace alien
