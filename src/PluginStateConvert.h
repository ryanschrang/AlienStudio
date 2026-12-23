#pragma once

// REQ-30: plugin settings saved by another DAW, turned into the bytes PluginState keeps, and back.
// VST3 presets (.vstpreset) hold the processor's and controller's chunks; JUCE's VST3 host wraps the same two
// chunks in XML inside AudioProcessor::copyXmlToBinary's envelope (juce_VST3PluginFormat.cpp,
// get/setStateInformation). A CLAP preset is the plugin's own state stream, which ClapHost passes through.
// Only juce_core, so it is testable without a plugin.

#include <juce_core/juce_core.h>

namespace alien::plugin_state {

inline constexpr int xmlMagic = 0x21324356;   // AudioProcessor::copyXmlToBinary
inline constexpr std::size_t maxStateBytes = 18 * 1024 * 1024;

struct Vst3Chunks {
    juce::String classId;   // 32 hex characters
    juce::MemoryBlock component, controller;
};

inline bool readVstPreset(const juce::MemoryBlock& bytes, Vst3Chunks& out) {
    constexpr juce::int64 header = 48;
    const auto size = static_cast<juce::int64>(bytes.getSize());
    if (size < header || size > static_cast<juce::int64>(maxStateBytes) + 65536) return false;
    juce::MemoryInputStream in(bytes, false);
    char tag[4]{};
    if (in.read(tag, 4) != 4 || std::memcmp(tag, "VST3", 4) != 0) return false;
    in.readInt();   // version
    char id[32]{};
    if (in.read(id, 32) != 32) return false;
    const auto list = in.readInt64();
    if (list < header || list > size - 8 || !in.setPosition(list) || in.read(tag, 4) != 4 || std::memcmp(tag, "List", 4) != 0) return false;
    const int count = in.readInt();
    if (count < 0 || count > 16) return false;
    Vst3Chunks result;
    result.classId = juce::String(id, 32);
    bool component = false;
    for (int i = 0; i < count; ++i) {
        char chunk[4]{};
        if (in.getNumBytesRemaining() < 20 || in.read(chunk, 4) != 4) return false;
        const auto offset = in.readInt64(), length = in.readInt64();
        if (offset < 0 || length < 0 || offset > size || length > size - offset) return false;
        auto* to = std::memcmp(chunk, "Comp", 4) == 0 ? &result.component
                 : std::memcmp(chunk, "Cont", 4) == 0 ? &result.controller : nullptr;
        if (to == nullptr) continue;
        to->replaceAll(static_cast<const char*>(bytes.getData()) + offset, static_cast<std::size_t>(length));
        component = component || to == &result.component;
    }
    if (!component) return false;
    out = std::move(result);
    return true;
}

inline juce::MemoryBlock writeVstPreset(const Vst3Chunks& chunks) {
    juce::MemoryOutputStream out;
    out.write("VST3", 4);
    out.writeInt(1);
    char id[32]{};
    std::memcpy(id, chunks.classId.toRawUTF8(), std::min<std::size_t>(32, chunks.classId.getNumBytesAsUTF8()));
    out.write(id, 32);
    const bool controller = !chunks.controller.isEmpty();
    const auto componentAt = static_cast<juce::int64>(48);
    const auto controllerAt = componentAt + static_cast<juce::int64>(chunks.component.getSize());
    const auto list = controllerAt + static_cast<juce::int64>(chunks.controller.getSize());
    out.writeInt64(list);
    out.write(chunks.component.getData(), chunks.component.getSize());
    out.write(chunks.controller.getData(), chunks.controller.getSize());
    out.write("List", 4);
    out.writeInt(controller ? 2 : 1);
    out.write("Comp", 4); out.writeInt64(componentAt); out.writeInt64(static_cast<juce::int64>(chunks.component.getSize()));
    if (controller) { out.write("Cont", 4); out.writeInt64(controllerAt); out.writeInt64(static_cast<juce::int64>(chunks.controller.getSize())); }
    return out.getMemoryBlock();
}

// What a hosted VST3's setStateInformation takes.
inline juce::MemoryBlock juceVst3State(const Vst3Chunks& chunks) {
    juce::XmlElement state("VST3PluginState");
    state.createNewChildElement("IComponent")->addTextElement(chunks.component.toBase64Encoding());
    if (!chunks.controller.isEmpty()) state.createNewChildElement("IEditController")->addTextElement(chunks.controller.toBase64Encoding());
    juce::MemoryOutputStream out;
    out.writeInt(xmlMagic);
    out.writeInt(0);
    state.writeTo(out, juce::XmlElement::TextFormat().singleLine());
    out.writeByte(0);
    auto block = out.getMemoryBlock();
    const auto length = juce::ByteOrder::swapIfBigEndian(static_cast<juce::uint32>(block.getSize() - 9));
    block.copyFrom(&length, 4, 4);
    return block;
}

// The chunks inside a hosted VST3's saved state; false for anything else.
inline bool fromJuceVst3State(const juce::MemoryBlock& block, Vst3Chunks& out) {
    if (block.getSize() < 9 || juce::ByteOrder::littleEndianInt(block.getData()) != static_cast<juce::uint32>(xmlMagic)) return false;
    const auto xml = juce::parseXML(juce::String::fromUTF8(static_cast<const char*>(block.getData()) + 8,
                                                           static_cast<int>(block.getSize() - 9)));
    if (xml == nullptr || !xml->hasTagName("VST3PluginState")) return false;
    const auto* component = xml->getChildByName("IComponent");
    if (component == nullptr || !out.component.fromBase64Encoding(component->getAllSubText())) return false;
    out.controller.reset();
    if (const auto* controller = xml->getChildByName("IEditController"))
        if (!out.controller.fromBase64Encoding(controller->getAllSubText())) return false;
    return true;
}

} // namespace alien::plugin_state
