// C5: a DDP 2.00 image folder for CD mastering (DDPID, DDPMS, PQDESCR, IMAGE.DAT, CHECKSUM.MD5), byte for byte.
#include "DdpExport.h"
#include <cstdlib>
#include <iostream>

static void check(bool ok, const char* message) { if (!ok) { std::cerr << message << '\n'; std::exit(1); } }

namespace ddp = alien::ddp;

static juce::String pad(const juce::String& text, int width) { return text.paddedRight(' ', width); }

static juce::String bytes(const juce::File& file) {
    juce::MemoryBlock data;
    check(file.loadFileAsData(data), "the file can be read");
    return juce::String::fromUTF8(static_cast<const char*>(data.getData()), static_cast<int>(data.getSize()));
}

static void codeTests() {
    check(ddp::normaliseIsrc("gb-xxx-26-00001") == "GBXXX2600001", "an ISRC loses its hyphens and is upper case");
    check(ddp::normaliseIsrc("US A1B 26 00001") == "USA1B2600001", "the registrant part may hold digits");
    check(ddp::normaliseIsrc("") == "", "an empty ISRC stays empty");
    check(!ddp::normaliseIsrc("GBXXX260001").has_value() && !ddp::normaliseIsrc("1BXXX2600001").has_value()
          && !ddp::normaliseIsrc("GBXXX26000A1").has_value(), "a wrong ISRC is refused");
    check(ddp::normaliseUpc("4006381333931") == "4006381333931", "an EAN-13 with its check digit is kept");
    check(ddp::normaliseUpc("036000291452") == "0036000291452", "a 12-digit UPC gets a leading zero");
    check(ddp::normaliseUpc(" 4 006381 333931 ") == "4006381333931", "spaces are ignored");
    check(ddp::normaliseUpc("") == "", "no UPC stays empty");
    check(!ddp::normaliseUpc("4006381333932").has_value() && !ddp::normaliseUpc("12345").has_value()
          && !ddp::normaliseUpc("400638133393X").has_value(), "a wrong check digit, length or character is refused");
    juce::String why;
    const auto list = ddp::parseIsrcList("GBXXX2600001, , gb-xxx-26-00003", why);
    check(list && list->size() == 3 && (*list)[0] == "GBXXX2600001" && (*list)[1].isEmpty() && (*list)[2] == "GBXXX2600003",
          "the ISRC list keeps empty places, so a track can have none");
    check(ddp::parseIsrcList("   ", why) && ddp::parseIsrcList("   ", why)->empty(), "a blank list is empty");
    check(!ddp::parseIsrcList("GBXXX2600001, nonsense", why) && why.contains("2"), "a wrong ISRC names its track");
}

static void trackTickTests() {
    alien::timeline::Timeline song;
    song.markers = {{1, 0, "Intro", 0}, {2, 960 * 8, "Second", 0}, {3, 960 * 16, "Third", 0}, {4, 960 * 99, "Past the end", 0}};
    const auto whole = ddp::trackTicks(song, 0, 960 * 32);
    check(whole == std::vector<std::int64_t>{0, 960 * 8, 960 * 16}, "each marker inside the range starts a track; one at the start names track 1");
    check(ddp::trackTicks(song, 960 * 8, 960 * 16) == std::vector<std::int64_t>{960 * 8}, "markers at the range's ends add no track");
}

static void planTests() {
    const std::int64_t sector = 588;
    ddp::Disc disc;
    disc.trackStarts = {0};
    juce::String why;
    auto one = ddp::plan(disc, 300 * sector, why);
    check(one && one->tracks.size() == 1 && one->tracks[0].index00 == 0 && one->tracks[0].index01 == 150 && one->leadOut == 450,
          "one track: a 2-second pregap, then the audio");
    check(!ddp::plan(disc, 299 * sector, why) && why.contains("4 seconds"), "a track under 4 seconds is refused");
    disc.trackStarts = {0, 400 * sector + 587};
    disc.pauseSeconds = 2;
    const auto two = ddp::plan(disc, 800 * sector + 1, why);
    check(two && two->tracks[1].index00 == 550 && two->tracks[1].index01 == 700 && two->tracks[1].audioFrom == 400
          && two->tracks[0].audioFrom == 0 && two->leadOut == 1101,
          "a track starts on the CD frame at or before its marker, a pause goes before it, and the last frame is filled");
    disc.pauseSeconds = 0;
    const auto gapless = ddp::plan(disc, 800 * sector, why);
    check(gapless && gapless->tracks[1].index00 == -1 && gapless->tracks[1].index01 == 550 && gapless->leadOut == 950,
          "no pause: only index 01");
    disc.trackStarts = {0, 100 * sector};
    check(!ddp::plan(disc, 800 * sector, why) && why.contains("Track 1"), "the short track is named");
    disc.trackStarts = {0};
    check(!ddp::plan(disc, 360000 * sector, why) && why.contains("80 minutes"), "a disc longer than 80 minutes is refused");
    check(ddp::plan(disc, (360000 - 150) * sector, why).has_value(), "80 minutes exactly fits");
    disc.trackStarts.clear();
    for (int i = 0; i < 100; ++i) disc.trackStarts.push_back(i * 300 * sector);
    check(!ddp::plan(disc, 100 * 300 * sector, why) && why.contains("99"), "a CD holds 99 tracks");
    disc.trackStarts = {0};
    disc.isrcs = {"GBXXX2600001", "GBXXX2600002"};
    check(!ddp::plan(disc, 300 * sector, why) && why.contains("ISRC"), "more ISRCs than tracks is refused");
    disc.isrcs.clear();
    disc.upc = "123";
    check(!ddp::plan(disc, 300 * sector, why) && why.contains("UPC"), "a wrong UPC is refused");
    disc.upc.clear();
    disc.masterId = juce::String::repeatedString("a", 49);
    check(!ddp::plan(disc, 300 * sector, why) && why.contains("48"), "a master ID over 48 characters is refused");
    disc.masterId = juce::String::fromUTF8("Caf\xc3\xa9");
    check(!ddp::plan(disc, 300 * sector, why) && why.contains("plain"), "a master ID must be ASCII");
}

// Sample n of the source: left counts up, right counts down, so any shift or swap shows.
static juce::File writeSource(const juce::File& folder, std::int64_t frames, int rate = 44100, int bits = 16) {
    const auto file = folder.getNonexistentChildFile("source", ".wav");
    std::unique_ptr<juce::OutputStream> out = file.createOutputStream();
    auto writer = juce::WavAudioFormat().createWriterFor(out, juce::AudioFormatWriterOptions{}.withSampleRate(rate)
                                                                  .withNumChannels(2).withBitsPerSample(bits));
    check(writer != nullptr, "a source WAV can be written");
    std::vector<int> left(static_cast<std::size_t>(frames)), right(static_cast<std::size_t>(frames));
    for (std::int64_t n = 0; n < frames; ++n) {
        left[static_cast<std::size_t>(n)] = static_cast<int>(static_cast<std::uint32_t>(n % 30000 + 1) << 16);
        right[static_cast<std::size_t>(n)] = static_cast<int>(static_cast<std::uint32_t>(-(n % 30000 + 1)) << 16);
    }
    const int* channels[] = {left.data(), right.data(), nullptr};
    check(writer->write(channels, static_cast<int>(frames)), "the source is written");
    writer.reset();
    return file;
}

static juce::String mapPacket(const char* type, juce::int64 length, const char* sub, const char* mode, const char* ssm,
                              const char* scr, const char* pregap, const char* name) {
    return juce::String("VVVM") + type + pad("", 8) + juce::String(length).paddedLeft(' ', 8) + pad("", 8) + pad(sub, 8)
        + pad(mode, 2) + pad(ssm, 1) + pad(scr, 1) + pad("", 4) + pad(pregap, 4) + pad("", 4) + pad("", 1)
        + pad("", 2) + pad("", 2) + pad("", 12) + "017" + pad(name, 17) + pad("", 37);
}

static juce::String pq(const char* track, const char* index, const char* time, const char* isrc, const char* upc) {
    return juce::String("VVVS") + track + index + "  " + time + "01" + "  " + pad(isrc, 12) + pad(upc, 13) + pad("", 19);
}

static void imageTests(const juce::File& root) {
    const std::int64_t sector = 588, audio = 700 * sector - 100;   // the last frame is filled with silence
    const auto source = writeSource(root, audio);
    ddp::Disc disc;
    disc.trackStarts = {0, 350 * sector};
    disc.pauseSeconds = 1;
    disc.upc = "4006381333931";
    disc.isrcs = {"GBXXX2600001"};
    disc.masterId = "ALIEN MASTER 1";
    const auto folder = root.getChildFile("image");
    const std::atomic<bool> cancelled{false};
    juce::String error;
    check(ddp::writeImage(source, disc, folder, cancelled, error), error.toRawUTF8());

    check(folder.getNumberOfChildFiles(juce::File::findFilesAndDirectories) == 5, "the folder holds the five files");
    const auto id = bytes(folder.getChildFile("DDPID"));
    check(id.length() == 128 && id == juce::String("DDP 2.00") + "4006381333931" + pad("", 8) + pad("", 8) + pad("", 1)
          + pad("ALIEN MASTER 1", 48) + pad("", 1) + "CD" + pad("", 39), "DDPID");

    // 150 pregap + 350 track 1 + 75 pause + 350 track 2 = 925 sectors.
    const auto descriptor = bytes(folder.getChildFile("PQDESCR"));
    const auto expected = pq("00", "00", "000000", "", "4006381333931")
        + pq("01", "00", "000000", "GBXXX2600001", "")
        + pq("01", "01", "000200", "", "")
        + pq("02", "00", "000650", "", "")     // sector 500
        + pq("02", "01", "000750", "", "")     // sector 575
        + pq("AA", "01", "001225", "", "")     // sector 925
        + pq("AA", "01", "001225", "", "");
    check(descriptor == expected && descriptor.length() == 7 * 64, "PQ descriptor");

    const auto map = bytes(folder.getChildFile("DDPMS"));
    check(map == mapPacket("D0", 925, "", "DA", "0", "0", " 150", "IMAGE.DAT")
               + mapPacket("S0", 7 * 64, "PQ DESCR", "", "", "", "", "PQDESCR") && map.length() == 256, "DDPMS");

    juce::MemoryBlock image;
    check(folder.getChildFile("IMAGE.DAT").loadFileAsData(image), "the image can be read");
    check(image.getSize() == 925u * 2352u, "the image holds whole CD frames");
    const auto sample = [&](std::int64_t frame, int channel) {
        const auto* data = static_cast<const std::uint8_t*>(image.getData()) + (frame * 2 + channel) * 2;
        return static_cast<int>(static_cast<std::int16_t>(data[0] | (data[1] << 8)));   // little-endian
    };
    const auto silent = [&](std::int64_t from, std::int64_t to) {
        for (std::int64_t n = from; n < to; ++n) if (sample(n, 0) != 0 || sample(n, 1) != 0) return false;
        return true;
    };
    const auto matches = [&](std::int64_t at, std::int64_t sourceFrom, std::int64_t count) {
        for (std::int64_t n = 0; n < count; ++n) {
            const int value = static_cast<int>((sourceFrom + n) % 30000 + 1);
            if (sample(at + n, 0) != value || sample(at + n, 1) != -value) return false;
        }
        return true;
    };
    check(silent(0, 150 * sector), "the pregap is silent");
    check(matches(150 * sector, 0, 350 * sector), "track 1 is the source's audio, bit for bit");
    check(silent(500 * sector, 575 * sector), "the pause is silent");
    check(matches(575 * sector, 350 * sector, audio - 350 * sector), "track 2 follows the pause");
    check(silent(925 * sector - 100, 925 * sector), "the last frame is filled with zeros");

    juce::String sums;
    for (const char* name : {"DDPID", "DDPMS", "PQDESCR", "IMAGE.DAT"})
        sums << juce::MD5(folder.getChildFile(name)).toHexString() << "  " << name << "\r\n";
    check(bytes(folder.getChildFile("CHECKSUM.MD5")) == sums, "the checksum file");

    // Nothing is replaced, and a failed or cancelled write leaves nothing behind.
    check(!ddp::writeImage(source, disc, folder, cancelled, error) && error.contains("exists"), "an existing folder is kept");
    const std::atomic<bool> stop{true};
    const auto other = root.getChildFile("cancelled");
    check(!ddp::writeImage(source, disc, other, stop, error) && !other.exists(), "cancel publishes nothing");
    check(!ddp::writeImage(writeSource(root, audio, 48000), disc, other, cancelled, error) && error.contains("44.1"),
          "audio that is not 44.1 kHz 16-bit stereo is refused");
    check(!ddp::writeImage(writeSource(root, audio, 44100, 24), disc, other, cancelled, error) && !other.exists(), "24-bit is refused");
    check(root.findChildFiles(juce::File::findDirectories, false, ".alien-ddp-*").isEmpty(), "no staging folder is left");

    disc.upc.clear(); disc.isrcs.clear(); disc.pauseSeconds = 0; disc.masterId.clear();
    const auto plain = root.getChildFile("plain");
    check(ddp::writeImage(source, disc, plain, cancelled, error), error.toRawUTF8());
    check(bytes(plain.getChildFile("DDPID")).substring(8, 21) == pad("", 13), "no UPC leaves spaces");
    check(bytes(plain.getChildFile("PQDESCR")).substring(0, 64) == pq("00", "00", "000000", "", "")
          && bytes(plain.getChildFile("PQDESCR")).length() == 6 * 64, "gapless: no index 00 after track 1");
}

int main() {
    codeTests();
    trackTickTests();
    planTests();
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory).getNonexistentChildFile("alien-ddp-test", "");
    check(root.createDirectory().wasOk(), "a test folder");
    imageTests(root);
    root.deleteRecursively();
    std::cout << "DDP export tests passed\n";
    return 0;
}
