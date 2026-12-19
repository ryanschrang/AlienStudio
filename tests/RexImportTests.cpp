#include "AudioClipImport.h"
#include "DrumPadEdit.h"
#include "ProjectDocument.h"
#include "RexImport.h"
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

static void require(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}

static void writeU16BE(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
    out.push_back(static_cast<std::uint8_t>(value & 0xff));
}

static void writeU32BE(std::vector<std::uint8_t>& out, std::uint32_t value) {
    writeU16BE(out, static_cast<std::uint16_t>((value >> 16) & 0xffff));
    writeU16BE(out, static_cast<std::uint16_t>(value & 0xffff));
}

static void writeFourCC(std::vector<std::uint8_t>& out, const char* tag) {
    out.insert(out.end(), tag, tag + 4);
}

static void writeChunk(std::vector<std::uint8_t>& out, const char* id, const std::vector<std::uint8_t>& body) {
    writeFourCC(out, id);
    writeU32BE(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    if (body.size() & 1) out.push_back(0);
}

// 8000 Hz as AIFF 80-bit extended.
static void writeExtended8000(std::vector<std::uint8_t>& out) {
    const std::uint8_t bytes[10]{0x40, 0x0b, 0xfa, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    out.insert(out.end(), bytes, bytes + 10);
}

static juce::File writeBytes(const juce::File& file, const std::vector<std::uint8_t>& bytes) {
    require(file.getParentDirectory().createDirectory().wasOk() || file.getParentDirectory().isDirectory(),
            "create fixture directory");
    require(file.replaceWithData(bytes.data(), bytes.size()), "write fixture bytes");
    return file;
}

static std::vector<std::uint8_t> makeRex1WithMarkers() {
    // 16 mono frames at 8 kHz, markers at 0, 4, 8, 12.
    constexpr int frames = 16;
    std::vector<std::uint8_t> comm;
    writeU16BE(comm, 1);
    writeU32BE(comm, frames);
    writeU16BE(comm, 16);
    writeExtended8000(comm);

    std::vector<std::uint8_t> mark;
    writeU16BE(mark, 4);
    for (std::uint16_t id = 1; id <= 4; ++id) {
        writeU16BE(mark, id);
        writeU32BE(mark, static_cast<std::uint32_t>((id - 1) * 4));
        mark.push_back(1);
        mark.push_back(static_cast<std::uint8_t>('A' + id - 1));
        // length 1 + 1 char = 2 (even): no pad
    }

    std::vector<std::uint8_t> ssnd;
    writeU32BE(ssnd, 0);
    writeU32BE(ssnd, 0);
    for (int i = 0; i < frames; ++i) {
        const std::int16_t sample = static_cast<std::int16_t>((i & 1) ? 16000 : -16000);
        writeU16BE(ssnd, static_cast<std::uint16_t>(sample));
    }

    std::vector<std::uint8_t> formBody;
    writeFourCC(formBody, "AIFF");
    writeChunk(formBody, "COMM", comm);
    writeChunk(formBody, "MARK", mark);
    writeChunk(formBody, "SSND", ssnd);

    std::vector<std::uint8_t> file;
    writeFourCC(file, "FORM");
    writeU32BE(file, static_cast<std::uint32_t>(formBody.size()));
    file.insert(file.end(), formBody.begin(), formBody.end());
    return file;
}

static std::vector<std::uint8_t> makeUncompressedRx2() {
    constexpr int channels = 2;
    constexpr int frames = 32;
    constexpr int rate = 8000;

    std::vector<std::uint8_t> sinf;
    writeU16BE(sinf, static_cast<std::uint16_t>(channels));
    writeU32BE(sinf, static_cast<std::uint32_t>(rate));
    writeU32BE(sinf, static_cast<std::uint32_t>(frames));
    writeU16BE(sinf, 16);

    std::vector<std::uint8_t> slclBody;
    writeFourCC(slclBody, "SLCL");
    for (const std::uint32_t start : {0u, 8u, 16u, 24u}) {
        std::vector<std::uint8_t> slce;
        writeU32BE(slce, start);
        writeU32BE(slce, 0);
        writeU32BE(slce, 0);
        writeU32BE(slce, 0);
        writeChunk(slclBody, "SLCE", slce);
    }

    std::vector<std::uint8_t> sdat;
    for (int i = 0; i < frames; ++i) {
        writeU16BE(sdat, static_cast<std::uint16_t>(static_cast<std::int16_t>(1000 + i)));
        writeU16BE(sdat, static_cast<std::uint16_t>(static_cast<std::int16_t>(-1000 - i)));
    }

    std::vector<std::uint8_t> catBody;
    writeFourCC(catBody, "REX2");
    writeChunk(catBody, "SINF", sinf);
    writeChunk(catBody, "CAT ", slclBody);
    writeChunk(catBody, "SDAT", sdat);

    std::vector<std::uint8_t> file;
    writeFourCC(file, "CAT ");
    writeU32BE(file, static_cast<std::uint32_t>(catBody.size()));
    file.insert(file.end(), catBody.begin(), catBody.end());
    return file;
}

static std::vector<std::uint8_t> makeProprietaryRx2Stub() {
    // Valid CAT/REX2 with SINF claiming 32 frames stereo, but SDAT shorter than PCM (compressed stand-in).
    std::vector<std::uint8_t> sinf;
    writeU16BE(sinf, 2);
    writeU32BE(sinf, 8000);
    writeU32BE(sinf, 32);
    writeU16BE(sinf, 16);
    std::vector<std::uint8_t> sdat{0x01, 0x02, 0x03, 0x04}; // not 32*2*2 bytes

    std::vector<std::uint8_t> catBody;
    writeFourCC(catBody, "REX2");
    writeChunk(catBody, "SINF", sinf);
    writeChunk(catBody, "SDAT", sdat);

    std::vector<std::uint8_t> file;
    writeFourCC(file, "CAT ");
    writeU32BE(file, static_cast<std::uint32_t>(catBody.size()));
    file.insert(file.end(), catBody.begin(), catBody.end());
    return file;
}

int main() {
    const auto root = juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getNonexistentChildFile("AlienRexImportTests", "", false);
    require(root.createDirectory().wasOk(), "create REX fixture root");

    // Extensions and messages
    require(alien::rex::isRex1Extension(".rex") && alien::rex::isRex2Extension("RX2")
            && alien::rex::isRcyExtension(".rcy"), "REX extension helpers");
    require(alien::audio_import::isSupportedExtension(".rex")
            && alien::audio_import::isSupportedExtension("rx2"), "audio_import accepts REX extensions");
    require(!alien::audio_import::isSupportedExtension(".rcy"), ".rcy is not a supported audio extension");
    require(juce::String(alien::audio_import::formatList).contains("REX"), "format list names REX");
    require(alien::audio_import::decodeFailureMessage(juce::File("x.rx2")).contains("Shared Library")
            || alien::audio_import::decodeFailureMessage(juce::File("x.rx2")).contains("proprietary"),
            "RX2 failure message names the proprietary codec path");

    // REX1 fixture with MARK slices
    const auto rex1 = writeBytes(root.getChildFile("loop.rex"), makeRex1WithMarkers());
    const auto rex1Import = alien::rex::importFile(rex1);
    require(rex1Import.clip && rex1Import.error.isEmpty(), "REX1 imports");
    require(rex1Import.clip->channels == 1 && rex1Import.clip->frames == 16
            && rex1Import.clip->sampleRate == 8000.0, "REX1 metadata");
    require(rex1Import.sliceStarts.size() == 4
            && rex1Import.sliceStarts[0] == 0 && rex1Import.sliceStarts[1] == 4
            && rex1Import.sliceStarts[2] == 8 && rex1Import.sliceStarts[3] == 12,
            "REX1 MARK slice starts");
    require(std::abs(rex1Import.clip->left[1] - (16000.0f / 32768.0f)) < 1e-4f, "REX1 PCM polarity");

    const auto sessionRex1 = alien::decodeSessionAudioClip(rex1);
    require(sessionRex1.clip && sessionRex1.error.isEmpty()
            && sessionRex1.clip->importSliceBounds.size() == 4, "Session import keeps REX1 slice bounds");

    const auto bounds = alien::rex::padSliceBounds(sessionRex1.clip->importSliceBounds, sessionRex1.clip->frames);
    require(bounds.size() == 5 && bounds.front() == 0 && bounds.back() == 16, "pad slice bounds from REX1");

    // Slice-to-pads via existing DrumPadEdit
    auto doc = alien::ProjectDocument::createDefault(1, 1);
    require(doc.trackCount() > 0, "document has a track");
    alien::drum_pad::Edit load;
    load.kind = alien::drum_pad::Kind::load;
    load.track = 0;
    load.pad = 0;
    load.path = rex1.getFullPathName();
    load.clip = sessionRex1.clip;
    require(alien::drum_pad::apply(doc, load).isEmpty(), "load REX1 onto pad 0");
    alien::drum_pad::Edit slice;
    slice.kind = alien::drum_pad::Kind::slice;
    slice.track = 0;
    slice.pad = 0;
    slice.bounds = bounds;
    require(alien::drum_pad::apply(doc, slice).isEmpty(), "slice REX1 markers onto pads");
    require(doc.tracks[0].drumAssets[0] && doc.tracks[0].drumAssets[1]
            && doc.tracks[0].drumSlices[0].start == 0 && doc.tracks[0].drumSlices[0].end == 4
            && doc.tracks[0].drumSlices[1].start == 4 && doc.tracks[0].drumSlices[1].end == 8,
            "REX1 pads hold marker ranges");

    // Uncompressed RX2 fixture
    const auto rx2 = writeBytes(root.getChildFile("loop.rx2"), makeUncompressedRx2());
    const auto rx2Import = alien::importSessionAudioClip(rx2);
    require(rx2Import.clip && rx2Import.error.isEmpty(), "uncompressed RX2 imports through Session path");
    require(rx2Import.clip->channels == 2 && rx2Import.clip->frames == 32
            && rx2Import.clip->importSliceBounds.size() == 4, "RX2 stereo + SLCE markers");

    juce::AudioFormatManager formats;
    alien::audio_import::registerFormats(formats);
    require(formats.findFormatForFileExtension(".rex") != nullptr, "format manager offers .rex");
    require(formats.findFormatForFileExtension(".rx2") != nullptr, "format manager offers .rx2");
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(rx2));
    require(reader != nullptr && reader->numChannels == 2 && reader->lengthInSamples == 32,
            "AudioFormatReader decodes uncompressed RX2");

    // Proprietary / corrupt / .rcy refusals
    const auto prop = writeBytes(root.getChildFile("locked.rx2"), makeProprietaryRx2Stub());
    const auto propFail = alien::rex::importFile(prop);
    require(!propFail.clip && propFail.error.contains("Shared Library"),
            "proprietary RX2 refuses with license message");

    const auto corruptRex = writeBytes(root.getChildFile("bad.rex"), std::vector<std::uint8_t>{'x', 'y', 'z'});
    const auto corruptFail = alien::decodeSessionAudioClip(corruptRex);
    require(!corruptFail.clip && corruptFail.error.isNotEmpty(), "corrupt REX refuses");

    const auto corruptRx2 = writeBytes(root.getChildFile("bad.rx2"), std::vector<std::uint8_t>(16, 0));
    require(!alien::rex::importFile(corruptRx2).clip, "corrupt RX2 refuses");

    const auto rcy = writeBytes(root.getChildFile("project.rcy"), std::vector<std::uint8_t>{'R', 'C', 'Y', '1'});
    const auto rcyFail = alien::rex::importFile(rcy);
    require(!rcyFail.clip && rcyFail.error.contains("ReCycle project"), ".rcy refuses as project file");

    root.deleteRecursively();
    std::cout << "REX/REX2 import, slice-to-pads, proprietary refusal and corrupt fixtures passed\n";
}
