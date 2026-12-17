#include "SysExLibrary.h"
#include <cstdlib>
#include <iostream>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

int main() {
    using namespace alien::sysex;
    const Message identity{0xf0, 0x7e, 0x7f, 0x06, 0x01, 0xf7};
    const Message dump{0xf0, 0x00, 0x20, 0x29, 0x02, 0x40, 0xf7};
    const std::vector<Message> both{identity, dump};
    const auto bytes = serialize(both);

    const auto read = parse(bytes.data(), bytes.size());
    require(read.error.isEmpty() && read.messages == both, "several messages in one file come back");

    const auto refuses = [](const std::vector<std::uint8_t>& data) {
        const auto result = parse(data.data(), data.size());
        return result.error.isNotEmpty() && result.messages.empty();
    };
    require(refuses({}), "an empty file");
    require(refuses({0x90, 60, 100}), "not SysEx");
    require(refuses({0xf0, 0x41, 0x10}), "a cut off message");
    require(refuses({0xf0, 0x41, 0x90, 0xf7}), "a status byte inside a message");
    require(refuses({0xf0, 0xf7}), "a message with nothing in it");
    auto trailing = bytes;
    trailing.push_back(0x00);
    require(refuses(trailing), "junk after the last message takes the whole file with it");
    std::vector<std::uint8_t> huge(maxMessageBytes + 1, 0x01);
    huge.front() = 0xf0;
    huge.back() = 0xf7;
    require(refuses(huge), "a message past the size limit");

    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienStudioSysEx", ".syx");
    require(save(file, both).isEmpty(), "save a dump");
    const auto loaded = load(file);
    require(loaded.error.isEmpty() && loaded.messages == both, "a saved dump loads unchanged");
    require(save(file, {}).isNotEmpty() && load(file).messages == both, "saving nothing keeps the file");
    file.deleteFile();
    require(load(file).error.isNotEmpty(), "a missing file is reported");

    require(describe(identity) == "6 bytes, universal message", "describe a universal message");
    require(describe(dump) == "7 bytes, manufacturer 00 20 29", "describe a three-byte maker");

    Capture capture;
    capture.offer(identity.data(), identity.size());
    require(capture.take().empty(), "nothing is kept until armed");
    capture.setArmed(true);
    capture.offer(identity.data(), identity.size());
    capture.offer(dump.data(), dump.size() - 1);
    capture.offer(dump.data(), dump.size());
    require(capture.take() == both && capture.refusedCount() == 1, "armed capture keeps whole messages in order");
    require(capture.take().empty(), "taking empties the queue");

    std::cout << "SysEx framing, files and capture passed\n";
    return 0;
}
