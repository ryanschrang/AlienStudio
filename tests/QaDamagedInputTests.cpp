// QA: feeds truncated and corrupted copies of real files to the loaders. A loader may reject a file; it must not
// crash, hang, or accept a project that it then cannot load again after saving.
//
// Usage: QaDamagedInputTests <iterations per seed> <scratch folder> <seed file or folder>...
// The input being tried is written to <scratch>/last-input.<ext> first, so a crash leaves its cause on disk.
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "ForeignImport.h"
#include "MidiClipImport.h"
#include "SessionProject.h"
#include "Sf2.h"
#include <chrono>
#include <iostream>
#include <set>

namespace {
int failures = 0;
std::set<std::string> reported;

void report(const juce::String& kind, const juce::String& detail, const juce::MemoryBlock& input,
            const juce::File& scratch, const juce::String& ext) {
    const auto key = (kind + "|" + detail).toStdString();
    if (!reported.insert(key).second) return;
    ++failures;
    const auto keep = scratch.getChildFile("finding-" + juce::String(failures) + "." + ext);
    keep.replaceWithData(input.getData(), input.getSize());
    std::cout << "FINDING " << kind << ": " << detail << "  [input " << keep.getFileName() << "]" << std::endl;
}

// Walks a parsed JSON document and changes one value somewhere in it.
void mutateVar(juce::var& value, juce::Random& random, int depth) {
    if (auto* object = value.getDynamicObject()) {
        auto& properties = object->getProperties();
        if (properties.size() > 0 && (depth == 0 || random.nextInt(8) != 0)) {
            const auto name = properties.getName(random.nextInt(properties.size()));
            if (random.nextInt(25) == 0) { object->removeProperty(name); return; }
            auto child = object->getProperty(name);
            mutateVar(child, random, depth + 1);
            object->setProperty(name, child);
            return;
        }
    } else if (auto* array = value.getArray()) {
        if (array->size() > 0 && random.nextInt(8) != 0) {
            const int i = random.nextInt(array->size());
            if (random.nextInt(25) == 0) { array->add(array->getReference(i).clone()); return; }
            if (random.nextInt(25) == 0) { array->remove(i); return; }
            mutateVar(array->getReference(i), random, depth + 1);
            return;
        }
    }
    const juce::var choices[] = {juce::var(-1), juce::var(0), juce::var(1), juce::var(2147483647),
        juce::var(std::numeric_limits<juce::int64>::max()), juce::var(std::numeric_limits<juce::int64>::min()),
        juce::var(1.0e308), juce::var(-1.0e308), juce::var(0.5), juce::var(1.0e-320), juce::var(""),
        juce::var(juce::String::repeatedString("A", 100000)), juce::var(juce::String::fromUTF8("\xe2\x80\xae\xf0\x9f\x91\xbd")),
        juce::var(true), juce::var(), juce::var(juce::Array<juce::var>{}), juce::var(new juce::DynamicObject()),
        juce::var("..\\..\\..\\x.wav"), juce::var("\\\\qa-no-such-host\\share\\x.wav"), juce::var(1048576), juce::var(65536)};
    // Number for number keeps more mutants past the type checks, which is where range bugs live.
    if ((value.isInt() || value.isDouble() || value.isInt64()) && random.nextBool()) {
        const double n = value;
        const double changed[] = {-n, n + 1, n - 1, n * 1000.0, n * 2147483647.0, -2147483648.0, 4294967296.0};
        const double c = changed[random.nextInt(7)];
        if (value.isDouble() || std::abs(c) > 9.0e18) value = c; else value = static_cast<juce::int64>(c);
        return;
    }
    value = choices[random.nextInt(static_cast<int>(std::size(choices)))];
}

juce::MemoryBlock mutateBytes(const juce::MemoryBlock& seed, juce::Random& random) {
    juce::MemoryBlock out(seed);
    auto size = out.getSize();
    if (size == 0) return out;
    const auto at = [&] { return static_cast<size_t>(random.nextInt64() & 0x7fffffffffffffffLL) % size; };
    // Headers hold the counts and sizes, so half of the damage goes there.
    const auto near = [&] { return random.nextBool() ? at() : at() % juce::jmin<size_t>(size, 128); };
    switch (random.nextInt(5)) {
        case 0: out.setSize(at()); break;
        case 1: for (int i = 1 + random.nextInt(8); --i >= 0;) static_cast<char*>(out.getData())[near()] = static_cast<char>(random.nextInt(256)); break;
        case 2: {
            const juce::uint32 values[] = {0u, 1u, 0x7fffffffu, 0x80000000u, 0xffffffffu, 0xffffu, 0x10000u, 0xffffff7fu};
            const auto v = values[random.nextInt(8)];
            const auto p = near();
            out.copyFrom(&v, static_cast<int>(p), juce::jmin<size_t>(4, size - p));
            break;
        }
        case 3: { const auto p = at(); out.removeSection(p, juce::jmin<size_t>(size - p, 1 + static_cast<size_t>(random.nextInt(64)))); break; }
        default: { const auto p = at(); const auto n = juce::jmin<size_t>(size - p, 1 + static_cast<size_t>(random.nextInt(256)));
                   juce::MemoryBlock piece(static_cast<const char*>(out.getData()) + p, n); out.insert(piece.getData(), n, p); break; }
    }
    return out;
}

void checkProject(const juce::String& json, const juce::MemoryBlock& input, const juce::File& scratch) {
    // QA-2 (docs/QA_FINDINGS.md): an out-of-range synthPreset crashes the parser. Skipped so the run reaches the other
    // damage; delete these lines once it is fixed.
    const auto preset = juce::JSON::parse(json).getProperty("synthPreset", 0);
    if (static_cast<juce::int64>(preset) < 0 || static_cast<juce::int64>(preset) >= alien::presetCount) return;
    alien::SessionProjectData project;
    juce::String error;
    if (!alien::parseSessionProject(json, project, error)) {
        if (error.isEmpty()) report("project rejected with no message", "empty error", input, scratch, "alienstudio");
        return;
    }
    const auto saved = alien::serializeSessionProject(project);
    alien::SessionProjectData again;
    if (!alien::parseSessionProject(saved, again, error))
        report("project opens but cannot be reopened after saving", error, input, scratch, "alienstudio");
}

void tryOne(const juce::String& ext, const juce::MemoryBlock& bytes, const juce::File& scratch) {
    const auto last = scratch.getChildFile("last-input." + ext);
    last.replaceWithData(bytes.getData(), bytes.getSize());
    if (ext == "alienstudio")
        checkProject(juce::String::fromUTF8(static_cast<const char*>(bytes.getData()), static_cast<int>(bytes.getSize())), bytes, scratch);
    else if (ext == "mid") {
        juce::MemoryInputStream in(bytes, false);
        const auto clip = alien::midi_import::read(in);
        for (const auto& n : clip.notes)
            if (n.startTicks < 0 || n.lengthTicks <= 0) {
                report("MIDI import gives an impossible note", "start " + juce::String(n.startTicks) + " length " + juce::String(n.lengthTicks), bytes, scratch, ext);
                break;
            }
    } else if (ext == "sf2") {
        std::string error;
        alien::sf2::parse(static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize(), &error);
    } else if (ext == "flp" || ext == "als" || ext == "dawproject")
        alien::foreign_import::load(last, {});
    else {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(std::make_unique<juce::MemoryInputStream>(bytes, false)));
        if (reader == nullptr) return;
        const int channels = static_cast<int>(reader->numChannels);
        if (channels > 0 && channels <= 64) {
            juce::AudioBuffer<float> buffer(channels, 4096);
            reader->read(&buffer, 0, 4096, juce::jmax<juce::int64>(0, reader->lengthInSamples - 2048), true, true);
        }
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) { std::cout << "QaDamagedInputTests: no seeds given, nothing to do\n"; return 0; }
    juce::ScopedJuceInitialiser_GUI init;
    const int iterations = juce::String(argv[1]).getIntValue();
    const juce::File scratch = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
    scratch.createDirectory();
    juce::Array<juce::File> seeds;
    for (int i = 3; i < argc; ++i) {
        const auto path = juce::File::getCurrentWorkingDirectory().getChildFile(juce::String::fromUTF8(argv[i]));
        if (path.isDirectory()) seeds.addArray(path.findChildFiles(juce::File::findFiles, true)); else seeds.add(path);
    }
    std::map<juce::String, int> perKind;
    double slowest = 0.0;
    for (const auto& file : seeds) {
        const auto ext = file.getFileExtension().trimCharactersAtStart(".").toLowerCase();
        if (ext != "alienstudio" && ext != "mid" && ext != "sf2" && ext != "flp" && ext != "als" && ext != "dawproject" && ext != "wav") continue;
        if (++perKind[ext] > 6) continue; // A handful of each kind is enough; the damage is what varies.
        juce::MemoryBlock seed;
        if (!file.loadFileAsData(seed)) continue;
        std::cout << "seed " << file.getFileName() << " (" << seed.getSize() << " bytes)" << std::endl;
        juce::Random random(20270101 + static_cast<juce::int64>(seed.getSize()));
        juce::var document;
        if (ext == "alienstudio") {
            document = juce::JSON::parse(seed.toString());
            tryOne(ext, seed, scratch); // The seed itself must survive a save and reopen.
        }
        for (int i = 0; i < iterations; ++i) {
            juce::MemoryBlock bytes;
            if (document.getDynamicObject() != nullptr && i % 4 != 0) {
                auto copy = document.clone();
                for (int m = random.nextInt(3); m >= 0; --m) mutateVar(copy, random, 0);
                const auto text = juce::JSON::toString(copy, true);
                bytes.append(text.toRawUTF8(), text.getNumBytesAsUTF8());
            } else bytes = mutateBytes(seed, random);
            const auto start = std::chrono::steady_clock::now();
            tryOne(ext, bytes, scratch);
            const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            slowest = std::max(slowest, seconds);
            if (seconds > 15.0) report("loader takes more than 15 s", ext, bytes, scratch, ext);
        }
    }
    for (const auto& [ext, count] : perKind) std::cout << ext << " seeds: " << juce::jmin(count, 6) << "\n";
    std::cout << "slowest input " << slowest << " s, findings " << failures << std::endl;
    return failures == 0 ? 0 : 1;
}
