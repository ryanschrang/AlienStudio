#pragma once
// SysEx dumps (PARITY-41): capture from a MIDI input, keep them as .syx files, send them back. A .syx file is the
// messages one after another, each from F0 to F7, as hardware librarians write them. Message and MIDI-input threads
// only: nothing here runs on the audio thread.
#include <juce_core/juce_core.h>
#include <atomic>
#include <cstdint>
#include <utility>
#include <vector>

namespace alien::sysex {

using Message = std::vector<std::uint8_t>;   // F0, data bytes below 0x80, F7

inline constexpr std::size_t maxMessageBytes = 1u << 20;
inline constexpr std::size_t maxMessages = 4096;
inline constexpr std::size_t maxTotalBytes = 16u << 20;

inline bool valid(const std::uint8_t* data, std::size_t size) noexcept {
    if (data == nullptr || size < 3 || size > maxMessageBytes || data[0] != 0xf0 || data[size - 1] != 0xf7) return false;
    for (std::size_t i = 1; i + 1 < size; ++i)
        if (data[i] >= 0x80) return false;
    return true;
}

struct Parsed {
    std::vector<Message> messages;
    juce::String error;   // empty when the whole input was read
};

// Every message or none: a damaged dump must not be half-sent to hardware.
inline Parsed parse(const std::uint8_t* data, std::size_t size) {
    const auto fail = [](const char* why) { Parsed p; p.error = why; return p; };
    if (data == nullptr || size == 0) return fail("The file is empty.");
    if (size > maxTotalBytes) return fail("The file is too large for a SysEx dump.");
    Parsed result;
    for (std::size_t at = 0; at < size;) {
        if (data[at] != 0xf0) return fail("This is not a SysEx file: a message does not start with F0.");
        std::size_t end = at + 1;
        while (end < size && data[end] < 0x80) ++end;
        if (end >= size || data[end] != 0xf7) return fail("A SysEx message is cut off or damaged.");
        const auto length = end - at + 1;
        if (!valid(data + at, length)) return fail("A SysEx message is empty or too large.");
        if (result.messages.size() >= maxMessages) return fail("The file holds too many messages.");
        result.messages.emplace_back(data + at, data + end + 1);
        at = end + 1;
    }
    return result;
}

inline std::vector<std::uint8_t> serialize(const std::vector<Message>& messages) {
    std::vector<std::uint8_t> bytes;
    for (const auto& message : messages) bytes.insert(bytes.end(), message.begin(), message.end());
    return bytes;
}

inline Parsed load(const juce::File& file) {
    juce::MemoryBlock bytes;
    if (file.getSize() > static_cast<juce::int64>(maxTotalBytes) || !file.loadFileAsData(bytes)) {
        Parsed p;
        p.error = "Could not read " + file.getFileName() + ".";
        return p;
    }
    return parse(static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize());
}

// Returns an empty string, or why nothing was saved. An existing file is replaced only by a complete one.
inline juce::String save(const juce::File& file, const std::vector<Message>& messages) {
    if (messages.empty()) return "There is nothing to save.";
    const auto bytes = serialize(messages);
    return file.replaceWithData(bytes.data(), bytes.size()) ? juce::String()
                                                            : "Could not write " + file.getFileName() + ".";
}

// One line for the list: the size, and the maker the message names.
inline juce::String describe(const Message& message) {
    juce::String text = juce::String(static_cast<int>(message.size())) + " bytes";
    if (message.size() < 3) return text;
    if (message[1] == 0x7e || message[1] == 0x7f) return text + ", universal message";
    if (message[1] == 0x7d) return text + ", non-commercial ID 7D";
    const auto hex = [](std::uint8_t b) { return juce::String::toHexString(static_cast<int>(b)).paddedLeft('0', 2).toUpperCase(); };
    if (message[1] != 0) return text + ", manufacturer " + hex(message[1]);
    if (message.size() < 5) return text;
    return text + ", manufacturer 00 " + hex(message[2]) + " " + hex(message[3]);
}

// Hands dumps from the MIDI input thread to the librarian window. Off until the window arms it.
class Capture {
public:
    void setArmed(bool on) noexcept { listening.store(on, std::memory_order_release); }
    bool armed() const noexcept { return listening.load(std::memory_order_acquire); }
    // MIDI input thread. A message that is damaged or does not fit is counted, not kept.
    void offer(const std::uint8_t* data, std::size_t size) {
        if (!armed()) return;
        const juce::ScopedLock lock(mutex);
        if (!valid(data, size) || waiting.size() >= maxMessages || waitingBytes + size > maxTotalBytes) {
            ++refused;
            return;
        }
        waiting.emplace_back(data, data + size);
        waitingBytes += size;
    }
    std::vector<Message> take() {
        const juce::ScopedLock lock(mutex);
        waitingBytes = 0;
        return std::exchange(waiting, {});
    }
    int refusedCount() const {
        const juce::ScopedLock lock(mutex);
        return refused;
    }
private:
    std::atomic<bool> listening{false};
    juce::CriticalSection mutex;
    std::vector<Message> waiting;
    std::size_t waitingBytes{};
    int refused{};
};

} // namespace alien::sysex
