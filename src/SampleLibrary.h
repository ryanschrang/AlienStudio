#pragma once
#include "AudioImportFormats.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <optional>
#include <vector>

// User-local sample library: pinned folders ("places"), collections, tags and a
// small spectral fingerprint. This is not part of the project file. The audio
// thread never calls it.

namespace alien::samplelib {

inline constexpr int fingerprintBands = 8;
inline constexpr int maxPlaces = 32;
inline constexpr int maxCollections = 64;
inline constexpr int maxRecords = 5000;
inline constexpr int maxInspectedEntries = 50000;
inline constexpr const char* formatId = "AlienStudioSampleLibrary";
inline constexpr int formatVersion = 1;

struct Place {
    juce::String path;
    juce::String name;
};

struct Collection {
    juce::String id;
    juce::String name;
    int colour = 0; // 0..7, drawn with the studio palette
};

struct Record {
    juce::String path;
    juce::int64 modifiedMs = 0;
    juce::int64 size = 0;
    bool audio = false;
    double bpm = 0;
    bool bpmManual = false;
    int keyRoot = -1;
    bool minor = false;
    bool hasKey = false;
    bool keyManual = false;
    juce::String instrument;
    bool loop = false;
    bool oneShot = false;
    bool favorite = false;
    juce::StringArray tags;
    juce::StringArray collectionIds;
    std::array<float, fingerprintBands> print{};
    bool hasPrint = false;
};

struct Filter {
    bool favoritesOnly = false;
    juce::String collectionId;
    int keyRoot = -1;
    double bpmMin = 0;
    double bpmMax = 0;
};

struct BpmFilter {
    bool valid = true;
    double min = 0;
    double max = 0;
};

struct ParsedName {
    double bpm = 0;
    int keyRoot = -1;
    bool minor = false;
    bool hasKey = false;
    juce::String instrument;
    bool loop = false;
    bool oneShot = false;
};

struct SimilarHit {
    juce::String path;
    float score = 0;
};

inline juce::File defaultLibraryFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Alien Studio").getChildFile("SampleLibrary.json");
}

inline constexpr const char* noteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

inline int pitchClassForLetter(juce::juce_wchar letter) {
    switch (juce::CharacterFunctions::toLowerCase(letter)) {
        case 'c': return 0; case 'd': return 2; case 'e': return 4; case 'f': return 5;
        case 'g': return 7; case 'a': return 9; case 'b': return 11; default: return -1;
    }
}

inline bool isNameBoundary(juce::juce_wchar c) { return !juce::CharacterFunctions::isLetterOrDigit(c); }

inline bool containsWord(const juce::String& hay, const juce::String& word) {
    int start = 0;
    for (;;) {
        const auto found = hay.indexOf(start, word);
        if (found < 0) return false;
        const bool left = found == 0 || isNameBoundary(hay[found - 1]);
        const int end = found + word.length();
        const bool right = end >= hay.length() || isNameBoundary(hay[end]);
        if (left && right) return true;
        // "drumloop" / "subkick": a longer word glued on the end still counts. Short words stay bounded
        // so "chat" is not a hat.
        if (end == hay.length() && found > 0 && word.length() >= 4) return true;
        start = found + 1;
    }
}

inline int bpmFromName(const juce::String& hay) {
    int pos = 0;
    while ((pos = hay.indexOf(pos, "bpm")) >= 0) {
        auto readNumber = [&](int begin, int end) {
            if (end - begin < 2 || end - begin > 3) return 0;
            const auto n = hay.substring(begin, end).getIntValue();
            return n >= 40 && n <= 300 ? n : 0;
        };
        int j = pos - 1;
        while (j >= 0 && !juce::CharacterFunctions::isDigit(hay[j])) {
            if (juce::CharacterFunctions::isLetter(hay[j])) { j = -2; break; }
            --j;
        }
        if (j >= 0) {
            const int end = j + 1;
            while (j >= 0 && juce::CharacterFunctions::isDigit(hay[j])) --j;
            if (const int n = readNumber(j + 1, end)) return n;
        }
        int k = pos + 3;
        while (k < hay.length() && !juce::CharacterFunctions::isDigit(hay[k])) {
            if (juce::CharacterFunctions::isLetter(hay[k])) { k = hay.length(); break; }
            ++k;
        }
        if (k < hay.length()) {
            const int start = k;
            while (k < hay.length() && juce::CharacterFunctions::isDigit(hay[k])) ++k;
            if (const int n = readNumber(start, k)) return n;
        }
        pos += 3;
    }
    return 0;
}

inline ParsedName parseSampleName(juce::String fileName) {
    fileName = juce::File::createFileWithoutCheckingPath(fileName).getFileNameWithoutExtension().toLowerCase();
    ParsedName parsed;
    parsed.bpm = bpmFromName(fileName);
    for (int i = 0; i < fileName.length(); ++i) {
        const int pc = pitchClassForLetter(fileName[i]);
        if (pc < 0 || (i > 0 && !isNameBoundary(fileName[i - 1]))) continue;
        int j = i + 1, accidental = 0;
        if (j < fileName.length() && (fileName[j] == '#' || fileName[j] == 'b')) { accidental = fileName[j] == '#' ? 1 : -1; ++j; }
        while (j < fileName.length() && juce::String("_-. ").containsChar(fileName[j])) ++j;
        bool minor = false, mode = false;
        const auto rest = fileName.substring(j);
        if (rest.startsWith("minor")) { minor = true; mode = true; j += 5; }
        else if (rest.startsWith("min")) { minor = true; mode = true; j += 3; }
        else if (rest.startsWith("major")) { mode = true; j += 5; }
        else if (rest.startsWith("maj")) { mode = true; j += 3; }
        else if (j < fileName.length() && fileName[j] == 'm' && (j + 1 >= fileName.length() || isNameBoundary(fileName[j + 1]))) { minor = true; mode = true; ++j; }
        if (j < fileName.length() && !isNameBoundary(fileName[j])) continue;
        if (!mode && accidental == 0) continue;
        parsed.keyRoot = (pc + accidental + 12) % 12;
        parsed.minor = minor;
        parsed.hasKey = true;
        break;
    }
    const struct Word { const char* text; const char* instrument; } words[] = {
        {"hihat", "hat"}, {"hi-hat", "hat"}, {"openhat", "hat"}, {"shaker", "percussion"}, {"snare", "snare"},
        {"crash", "cymbal"}, {"ride", "cymbal"}, {"clap", "clap"}, {"kick", "kick"}, {"piano", "piano"},
        {"guitar", "guitar"}, {"pluck", "pluck"}, {"vocal", "vocal"}, {"chord", "chord"}, {"bass", "bass"},
        {"lead", "lead"}, {"pad", "pad"}, {"tom", "tom"}, {"rim", "rim"}, {"hat", "hat"}, {"perc", "percussion"},
        {"sub", "bass"}, {"vox", "vocal"}, {"fx", "fx"}};
    for (const auto& word : words)
        if (containsWord(fileName, word.text) || fileName.contains(word.text) && juce::String(word.text).contains("-")) {
            parsed.instrument = word.instrument; break;
        }
    parsed.loop = containsWord(fileName, "loop") || fileName.endsWith("loop");
    const bool oneShotWord = fileName.contains("oneshot") || fileName.contains("one-shot") || fileName.contains("one_shot") || fileName.contains("one shot");
    const bool drum = parsed.instrument == "kick" || parsed.instrument == "snare" || parsed.instrument == "clap"
        || parsed.instrument == "hat" || parsed.instrument == "tom" || parsed.instrument == "rim"
        || parsed.instrument == "cymbal" || parsed.instrument == "percussion";
    parsed.oneShot = !parsed.loop && (oneShotWord || drum);
    return parsed;
}

inline BpmFilter parseBpmFilter(juce::String text) {
    text = text.trim().toLowerCase().replace("bpm", "").removeCharacters(" ").trim();
    if (text.isEmpty()) return {};
    auto number = [](const juce::String& part, double& out) {
        if (part.isEmpty() || !part.containsOnly("0123456789.")) return false;
        out = part.getDoubleValue();
        return out >= 1.0 && out <= 400.0;
    };
    BpmFilter result;
    auto sided = [&](const juce::String& body, bool upper) {
        double n = 0;
        if (!number(body, n)) { result.valid = false; return result; }
        if (upper) result.max = n; else result.min = n;
        return result;
    };
    if (text.startsWith(">=")) return sided(text.substring(2), false);
    if (text.startsWith("<=")) return sided(text.substring(2), true);
    if (text.startsWith(">")) return sided(text.substring(1), false);
    if (text.startsWith("<")) return sided(text.substring(1), true);
    if (text.containsChar('-') && !text.startsWithChar('-')) {
        const auto split = text.indexOfChar('-');
        double low = 0, high = 0;
        if (!number(text.substring(0, split), low) || !number(text.substring(split + 1), high) || low > high) result.valid = false;
        else { result.min = low; result.max = high; }
        return result;
    }
    double n = 0;
    if (!number(text, n) || n < 40.0 || n > 300.0) result.valid = false;
    else { result.min = n - 0.5; result.max = n + 0.5; }
    return result;
}

inline bool passesRecord(const Record& record, const Filter& filter) {
    if (filter.favoritesOnly && !record.favorite) return false;
    if (filter.collectionId.isNotEmpty() && !record.collectionIds.contains(filter.collectionId)) return false;
    if (filter.keyRoot >= 0 && !(record.hasKey && record.keyRoot == filter.keyRoot)) return false;
    if (filter.bpmMin > 0 && !(record.bpm > 0 && record.bpm + 1.0e-6 >= filter.bpmMin)) return false;
    if (filter.bpmMax > 0 && !(record.bpm > 0 && record.bpm - 1.0e-6 <= filter.bpmMax)) return false;
    return true;
}

inline std::optional<std::array<float, fingerprintBands>> fingerprintSamples(const float* samples, int count, double sampleRate) {
    if (samples == nullptr || count <= 8 || sampleRate < 1000.0) return std::nullopt;
    const int used = std::min(count, static_cast<int>(sampleRate * 0.25));
    double peak = 0;
    for (int i = 0; i < used; ++i) peak = std::max(peak, std::abs(static_cast<double>(samples[i])));
    if (peak < 1.0e-7) return std::array<float, fingerprintBands>{};
    struct Band {
        double b0, b1, b2, a1, a2, x1{}, x2{}, y1{}, y2{};
        double process(double x) {
            const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y; return y;
        }
    };
    constexpr double centers[fingerprintBands] = {70, 140, 280, 560, 1100, 2200, 4400, 8000};
    std::array<Band, fingerprintBands> bands{};
    for (int b = 0; b < fingerprintBands; ++b) {
        const double freq = std::min(centers[b], sampleRate * 0.45);
        const double w0 = juce::MathConstants<double>::twoPi * freq / sampleRate;
        const double alpha = std::sin(w0) / (2 * 1.4);
        const double a0 = 1 + alpha;
        bands[static_cast<std::size_t>(b)].b0 = alpha / a0;
        bands[static_cast<std::size_t>(b)].b1 = 0;
        bands[static_cast<std::size_t>(b)].b2 = -alpha / a0;
        bands[static_cast<std::size_t>(b)].a1 = -2 * std::cos(w0) / a0;
        bands[static_cast<std::size_t>(b)].a2 = (1 - alpha) / a0;
    }
    std::array<double, fingerprintBands> energy{};
    for (int i = 0; i < used; ++i) {
        const double x = samples[i] / peak;
        for (int b = 0; b < fingerprintBands; ++b)
            energy[static_cast<std::size_t>(b)] += std::pow(bands[static_cast<std::size_t>(b)].process(x), 2);
    }
    std::array<float, fingerprintBands> print{};
    double sum = 0;
    for (int b = 0; b < fingerprintBands; ++b) {
        print[static_cast<std::size_t>(b)] = static_cast<float>(std::log10(1.0 + energy[static_cast<std::size_t>(b)] / used));
        sum += static_cast<double>(print[static_cast<std::size_t>(b)]) * print[static_cast<std::size_t>(b)];
    }
    const double norm = std::sqrt(sum);
    if (norm > 1.0e-12)
        for (auto& value : print) value = static_cast<float>(value / norm);
    return print;
}

inline float fingerprintSimilarity(const std::array<float, fingerprintBands>& a, const std::array<float, fingerprintBands>& b) {
    double dot = 0, na = 0, nb = 0;
    for (int i = 0; i < fingerprintBands; ++i) {
        dot += static_cast<double>(a[static_cast<std::size_t>(i)]) * b[static_cast<std::size_t>(i)];
        na += static_cast<double>(a[static_cast<std::size_t>(i)]) * a[static_cast<std::size_t>(i)];
        nb += static_cast<double>(b[static_cast<std::size_t>(i)]) * b[static_cast<std::size_t>(i)];
    }
    if (na < 1.0e-12 || nb < 1.0e-12) return 0;
    return static_cast<float>(dot / std::sqrt(na * nb));
}

inline bool pathInside(const juce::String& parent, const juce::String& child) {
    if (parent.isEmpty() || child.length() <= parent.length() || !child.startsWith(parent)) return false;
    const auto separator = child[parent.length()];
    return separator == '/' || separator == '\\';
}

inline std::optional<std::array<float, fingerprintBands>> fingerprintFile(const juce::File& file, const std::atomic<bool>& cancel) {
    if (cancel.load() || !file.existsAsFile()) return std::nullopt;
    juce::AudioFormatManager formats;
    audio_import::registerFormats(formats);
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->sampleRate < 1000.0 || reader->lengthInSamples <= 0) return std::nullopt;
    const int frames = static_cast<int>(std::min<juce::int64>(reader->lengthInSamples, static_cast<juce::int64>(reader->sampleRate * 0.25)));
    if (frames <= 8 || cancel.load()) return std::nullopt;
    juce::AudioBuffer<float> buffer(std::max(1, static_cast<int>(reader->numChannels)), frames);
    if (!reader->read(&buffer, 0, frames, 0, true, true)) return std::nullopt;
    std::vector<float> mono(static_cast<std::size_t>(frames));
    for (int i = 0; i < frames; ++i) {
        double sum = 0;
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel) sum += buffer.getSample(channel, i);
        mono[static_cast<std::size_t>(i)] = static_cast<float>(sum / buffer.getNumChannels());
    }
    return fingerprintSamples(mono.data(), frames, reader->sampleRate);
}

class Library {
public:
    bool load(const juce::File& file) {
        clear();
        if (!file.existsAsFile()) return true;
        if (file.getSize() <= 0 || file.getSize() > 8 * 1024 * 1024) { quarantine(file); return false; }
        if (!parse(file.loadFileAsString())) { clear(); quarantine(file); return false; }
        return true;
    }
    bool save(const juce::File& file) const {
        if (!file.getParentDirectory().createDirectory().wasOk()) return false;
        juce::TemporaryFile temporary(file);
        return temporary.getFile().replaceWithText(serialize()) && temporary.overwriteTargetFileWithTemporary();
    }
    void clear() { places.clear(); collections.clear(); records.clear(); nextCollection = 1; truncated = false; }

    int placeCount() const noexcept { return static_cast<int>(places.size()); }
    const Place& placeAt(int index) const { return places[static_cast<std::size_t>(index)]; }
    bool addPlace(const juce::File& folder, juce::String& error) {
        error.clear();
        if (!folder.isDirectory()) { error = "Choose a folder to watch."; return false; }
        if (static_cast<int>(places.size()) >= maxPlaces) { error = "The library already has 32 places."; return false; }
        const auto path = folder.getFullPathName();
        for (const auto& place : places) {
            if (place.path == path) { error = "That folder is already a place."; return false; }
            if (pathInside(place.path, path)) { error = "That folder is already inside " + place.name + "."; return false; }
            if (pathInside(path, place.path)) { error = place.name + " is inside that folder. Remove it before watching the parent."; return false; }
        }
        juce::String name = folder.getFileName().isNotEmpty() ? folder.getFileName() : path;
        if (std::any_of(places.begin(), places.end(), [&](const Place& place) { return place.name.equalsIgnoreCase(name); })) {
            for (int n = 2; n < 1000; ++n) {
                const auto candidate = name + " " + juce::String(n);
                if (std::none_of(places.begin(), places.end(), [&](const Place& place) { return place.name.equalsIgnoreCase(candidate); })) { name = candidate; break; }
            }
        }
        places.push_back({path, name});
        return true;
    }
    void removePlace(int index) {
        if (index < 0 || index >= placeCount()) return;
        const auto path = places[static_cast<std::size_t>(index)].path;
        places.erase(places.begin() + index);
        records.erase(std::remove_if(records.begin(), records.end(), [&](const Record& record) { return record.path == path || pathInside(path, record.path); }), records.end());
    }

    struct Listed {
        juce::String path;
        juce::int64 size = 0;
        juce::int64 modifiedMs = 0;
        bool audio = false;
    };
    // Directory listing only. Safe to run off the message thread; it does not touch the index.
    template <class Supported, class IsAudio>
    static std::vector<Listed> listFolder(const juce::File& root, const std::atomic<bool>& cancel, Supported supported, IsAudio isAudio, bool& exhaustive) {
        std::vector<Listed> found;
        exhaustive = true;
        if (!root.isDirectory()) return found;
        int inspected = 0;
        for (const auto& entry : juce::RangedDirectoryIterator(root, true, "*", juce::File::findFiles, juce::File::FollowSymlinks::no)) {
            if (cancel.load()) { exhaustive = false; found.clear(); return found; }
            if (++inspected > maxInspectedEntries || static_cast<int>(found.size()) >= maxRecords) { exhaustive = false; break; }
            const auto file = entry.getFile();
            if (!file.existsAsFile() || !supported(file)) continue;
            found.push_back({file.getFullPathName(), file.getSize(), file.getLastModificationTime().toMilliseconds(), static_cast<bool>(isAudio(file))});
        }
        if (cancel.load()) { exhaustive = false; found.clear(); }
        std::sort(found.begin(), found.end(), [](const Listed& a, const Listed& b) { return a.path.compareNatural(b.path) < 0; });
        return found;
    }
    // Applies a finished listing. Returns true when a record was added, removed or updated.
    bool mergePlace(const juce::String& placePath, const std::vector<Listed>& listed, bool exhaustive) {
        const auto before = signature();
        merge(placePath, listed, exhaustive);
        return signature() != before;
    }
    template <class Supported, class IsAudio>
    bool ingest(int placeIndex, const std::atomic<bool>& cancel, Supported supported, IsAudio isAudio) {
        if (placeIndex < 0 || placeIndex >= placeCount()) return false;
        bool exhaustive = true;
        const auto root = juce::File(places[static_cast<std::size_t>(placeIndex)].path);
        const auto found = listFolder(root, cancel, supported, isAudio, exhaustive);
        if (cancel.load()) return false;
        merge(root.getFullPathName(), found, exhaustive);
        return true;
    }

    int recordCount() const noexcept { return static_cast<int>(records.size()); }
    int audioCount() const noexcept { return static_cast<int>(std::count_if(records.begin(), records.end(), [](const Record& r) { return r.audio; })); }
    bool wasTruncated() const noexcept { return truncated; }
    std::vector<juce::String> paths() const { std::vector<juce::String> result; for (const auto& r : records) result.push_back(r.path); return result; }
    std::vector<juce::String> pathsInPlace(int index) const {
        std::vector<juce::String> result;
        if (index < 0 || index >= placeCount()) return result;
        const auto root = places[static_cast<std::size_t>(index)].path;
        for (const auto& record : records) if (pathInside(root, record.path)) result.push_back(record.path);
        return result;
    }
    const Record* find(const juce::File& file) const { return findPath(file.getFullPathName()); }
    const Record* findPath(const juce::String& path) const {
        for (const auto& record : records) if (record.path == path) return &record;
        return nullptr;
    }
    juce::String displayPath(const juce::File& file) const {
        const auto path = file.getFullPathName();
        const Place* best = nullptr;
        for (const auto& place : places)
            if (pathInside(place.path, path) && (best == nullptr || place.path.length() > best->path.length())) best = &place;
        if (best == nullptr) return file.getFileName();
        return best->name + "/" + file.getRelativePathFrom(juce::File(best->path));
    }
    juce::String searchBlob(const juce::File& file) const {
        const auto* record = find(file);
        juce::String text = displayPath(file);
        if (record == nullptr) return text.toLowerCase();
        text << " " << record->instrument << " " << record->tags.joinIntoString(" ");
        if (record->hasKey) text << " " << noteNames[record->keyRoot] << (record->minor ? "min" : "maj");
        if (record->bpm > 0) text << " " << juce::String(juce::roundToInt(record->bpm)) << "bpm";
        if (record->loop) text << " loop";
        if (record->oneShot) text << " one-shot";
        for (const auto& id : record->collectionIds)
            if (const auto* item = findCollection(id)) text << " " << item->name;
        return text.toLowerCase();
    }
    bool passes(const juce::File& file, const Filter& filter) const {
        const auto* record = find(file);
        return record != nullptr && passesRecord(*record, filter);
    }
    bool setFavorite(const juce::File& file, bool favorite) { if (auto* r = mutableRecord(file)) { r->favorite = favorite; return true; } return false; }
    juce::String tagsCsv(const juce::File& file) const { const auto* r = find(file); return r ? r->tags.joinIntoString(", ") : juce::String{}; }
    bool setTagsCsv(const juce::File& file, juce::String text) {
        auto* record = mutableRecord(file);
        if (record == nullptr) return false;
        record->tags.clear();
        for (auto tag : juce::StringArray::fromTokens(text, ",", "")) {
            tag = tag.trim().substring(0, 32);
            if (tag.isNotEmpty() && !record->tags.contains(tag) && record->tags.size() < 24) record->tags.add(tag);
        }
        return true;
    }
    bool setCollection(const juce::File& file, const juce::String& collectionId, bool member) {
        auto* record = mutableRecord(file);
        if (record == nullptr || findCollection(collectionId) == nullptr) return false;
        if (member) { if (!record->collectionIds.contains(collectionId)) record->collectionIds.add(collectionId); }
        else record->collectionIds.removeString(collectionId);
        return true;
    }
    bool noteTempo(const juce::File& file, double bpm) {
        auto* record = mutableRecord(file);
        if (record == nullptr || bpm < 40 || bpm > 300) return false;
        record->bpm = bpm; record->bpmManual = true; return true;
    }
    bool noteKey(const juce::File& file, int root, bool minor) {
        auto* record = mutableRecord(file);
        if (record == nullptr || root < 0 || root > 11) return false;
        record->keyRoot = root; record->minor = minor; record->hasKey = true; record->keyManual = true; return true;
    }
    bool storePrint(const juce::File& file, const std::array<float, fingerprintBands>& print) {
        auto* record = mutableRecord(file);
        if (record == nullptr || !record->audio) return false;
        record->print = print; record->hasPrint = true; return true;
    }
    bool ensurePrint(const juce::File& file, const std::atomic<bool>& cancel) {
        auto* record = mutableRecord(file);
        if (record == nullptr || !record->audio || record->hasPrint) return record != nullptr && record->hasPrint;
        const auto print = fingerprintFile(file, cancel);
        if (cancel.load() || !print) return false;
        record->print = *print; record->hasPrint = true; return true;
    }
    std::vector<SimilarHit> rankSimilar(const juce::String& path, int limit, float minimum) const {
        const auto* source = findPath(path);
        std::vector<SimilarHit> hits;
        if (source == nullptr || !source->hasPrint || limit <= 0) return hits;
        for (const auto& record : records) {
            if (!record.hasPrint || record.path == path) continue;
            const float score = fingerprintSimilarity(source->print, record.print);
            if (score >= minimum) hits.push_back({record.path, score});
        }
        std::sort(hits.begin(), hits.end(), [](const SimilarHit& a, const SimilarHit& b) {
            return a.score == b.score ? a.path < b.path : a.score > b.score;
        });
        if (static_cast<int>(hits.size()) > limit) hits.resize(static_cast<std::size_t>(limit));
        return hits;
    }

    int collectionCount() const noexcept { return static_cast<int>(collections.size()); }
    const Collection& collectionAt(int index) const { return collections[static_cast<std::size_t>(index)]; }
    const Collection* findCollection(const juce::String& id) const {
        for (const auto& item : collections) if (item.id == id) return &item;
        return nullptr;
    }
    int colourOf(const juce::String& id) const { const auto* item = findCollection(id); return item ? item->colour : -1; }
    const Collection* addCollection(juce::String name, juce::String& error) {
        error.clear();
        name = name.trim().substring(0, 40);
        if (name.isEmpty()) { error = "Name the collection."; return nullptr; }
        if (static_cast<int>(collections.size()) >= maxCollections) { error = "The library already has 64 collections."; return nullptr; }
        if (std::any_of(collections.begin(), collections.end(), [&](const Collection& item) { return item.name.equalsIgnoreCase(name); })) {
            error = "A collection already has that name."; return nullptr;
        }
        collections.push_back({"c" + juce::String(nextCollection++), name, collectionCount() % 8});
        return &collections.back();
    }

    // In-memory rows for filter tests. Not written unless save() is called.
    void addSynthetic(Record record) { if (recordCount() < maxRecords) records.push_back(std::move(record)); }

private:
    Record* mutableRecord(const juce::File& file) {
        const auto path = file.getFullPathName();
        for (auto& record : records) if (record.path == path) return &record;
        return nullptr;
    }
    static Record fromListing(const Listed& listed) {
        Record record;
        record.path = listed.path; record.size = listed.size; record.modifiedMs = listed.modifiedMs; record.audio = listed.audio;
        const auto parsed = parseSampleName(juce::File(listed.path).getFileName());
        record.bpm = parsed.bpm; record.keyRoot = parsed.keyRoot; record.minor = parsed.minor; record.hasKey = parsed.hasKey;
        record.instrument = parsed.instrument; record.loop = parsed.loop; record.oneShot = parsed.oneShot;
        return record;
    }
    void merge(const juce::String& placePath, const std::vector<Listed>& listed, bool exhaustive) {
        truncated = truncated || !exhaustive;
        juce::StringArray seen;
        for (const auto& item : listed) {
            seen.add(item.path);
            if (auto* existing = mutableRecord(juce::File(item.path))) {
                if (existing->size == item.size && existing->modifiedMs == item.modifiedMs) continue;
                const bool favorite = existing->favorite;
                const auto tags = existing->tags;
                const auto collectionIds = existing->collectionIds;
                const bool keepBpm = existing->bpmManual;
                const double bpm = existing->bpm;
                const bool keepKey = existing->keyManual;
                const int key = existing->keyRoot;
                const bool minor = existing->minor;
                *existing = fromListing(item);
                existing->favorite = favorite; existing->tags = tags; existing->collectionIds = collectionIds;
                if (keepBpm) { existing->bpm = bpm; existing->bpmManual = true; }
                if (keepKey) { existing->keyRoot = key; existing->minor = minor; existing->hasKey = true; existing->keyManual = true; }
            } else if (recordCount() < maxRecords) {
                records.push_back(fromListing(item));
            } else truncated = true;
        }
        if (!exhaustive) return;
        records.erase(std::remove_if(records.begin(), records.end(), [&](const Record& record) {
            return pathInside(placePath, record.path) && !seen.contains(record.path);
        }), records.end());
        std::sort(records.begin(), records.end(), [](const Record& a, const Record& b) { return a.path.compareNatural(b.path) < 0; });
    }
    static void quarantine(const juce::File& file) {
        const auto backup = file.getSiblingFile("SampleLibrary.unreadable.json");
        backup.deleteFile();
        file.moveFileTo(backup);
    }
    juce::String serialize() const {
        auto root = juce::var(new juce::DynamicObject());
        auto* object = root.getDynamicObject();
        object->setProperty("format", formatId);
        object->setProperty("version", formatVersion);
        object->setProperty("nextCollection", nextCollection);
        juce::Array<juce::var> placeVars, collectionVars, sampleVars;
        for (const auto& place : places) {
            auto value = juce::var(new juce::DynamicObject());
            value.getDynamicObject()->setProperty("path", place.path);
            value.getDynamicObject()->setProperty("name", place.name);
            placeVars.add(value);
        }
        for (const auto& collection : collections) {
            auto value = juce::var(new juce::DynamicObject());
            value.getDynamicObject()->setProperty("id", collection.id);
            value.getDynamicObject()->setProperty("name", collection.name);
            value.getDynamicObject()->setProperty("colour", collection.colour);
            collectionVars.add(value);
        }
        for (const auto& record : records) {
            auto value = juce::var(new juce::DynamicObject());
            auto* sample = value.getDynamicObject();
            sample->setProperty("path", record.path);
            sample->setProperty("modifiedMs", record.modifiedMs);
            sample->setProperty("size", record.size);
            sample->setProperty("audio", record.audio);
            if (record.bpm > 0) sample->setProperty("bpm", record.bpm);
            if (record.bpmManual) sample->setProperty("bpmManual", true);
            if (record.hasKey) { sample->setProperty("key", record.keyRoot); sample->setProperty("minor", record.minor); }
            if (record.keyManual) sample->setProperty("keyManual", true);
            if (record.instrument.isNotEmpty()) sample->setProperty("instrument", record.instrument);
            sample->setProperty("loop", record.loop);
            sample->setProperty("oneShot", record.oneShot);
            sample->setProperty("favorite", record.favorite);
            auto stringArray = [](const juce::StringArray& values) {
                juce::Array<juce::var> array;
                for (const auto& value : values) array.add(value);
                return array;
            };
            if (!record.tags.isEmpty()) sample->setProperty("tags", stringArray(record.tags));
            if (!record.collectionIds.isEmpty()) sample->setProperty("collections", stringArray(record.collectionIds));
            if (record.hasPrint) {
                juce::Array<juce::var> print;
                for (float band : record.print) print.add(band);
                sample->setProperty("print", print);
            }
            sampleVars.add(value);
        }
        object->setProperty("places", placeVars);
        object->setProperty("collections", collectionVars);
        object->setProperty("samples", sampleVars);
        return juce::JSON::toString(root);
    }
    static juce::int64 readInt64(const juce::var& value) {
        if (value.isInt64() || value.isInt()) return static_cast<juce::int64>(value);
        if (value.isDouble()) return static_cast<juce::int64>(static_cast<double>(value));
        return 0;
    }
    bool parse(const juce::String& json) {
        const auto root = juce::JSON::parse(json);
        const auto* object = root.getDynamicObject();
        if (object == nullptr || object->getProperty("format").toString() != formatId
            || static_cast<int>(object->getProperty("version")) != formatVersion) return false;
        const auto* placeArray = object->getProperty("places").getArray();
        const auto* collectionArray = object->getProperty("collections").getArray();
        const auto* sampleArray = object->getProperty("samples").getArray();
        if (placeArray == nullptr || collectionArray == nullptr || sampleArray == nullptr) return false;
        if (placeArray->size() > maxPlaces || collectionArray->size() > maxCollections || sampleArray->size() > maxRecords) return false;
        for (const auto& value : *placeArray) {
            const auto* item = value.getDynamicObject();
            if (item == nullptr || item->getProperty("path").toString().isEmpty()) return false;
            places.push_back({item->getProperty("path").toString(), item->getProperty("name").toString()});
            if (places.back().name.isEmpty()) places.back().name = juce::File(places.back().path).getFileName();
        }
        int highest = static_cast<int>(object->getProperty("nextCollection"));
        for (const auto& value : *collectionArray) {
            const auto* item = value.getDynamicObject();
            if (item == nullptr) return false;
            Collection collection;
            collection.id = item->getProperty("id").toString();
            collection.name = item->getProperty("name").toString();
            collection.colour = std::clamp(static_cast<int>(item->getProperty("colour")), 0, 7);
            if (collection.id.isEmpty() || collection.name.isEmpty()) return false;
            if (collection.id.startsWithChar('c')) highest = std::max(highest, collection.id.substring(1).getIntValue() + 1);
            collections.push_back(collection);
        }
        nextCollection = std::max(1, highest);
        for (const auto& value : *sampleArray) {
            const auto* item = value.getDynamicObject();
            if (item == nullptr) continue;
            Record record;
            record.path = item->getProperty("path").toString();
            if (record.path.isEmpty()) continue;
            record.modifiedMs = readInt64(item->getProperty("modifiedMs"));
            record.size = readInt64(item->getProperty("size"));
            record.audio = static_cast<bool>(item->getProperty("audio"));
            record.bpm = static_cast<double>(item->getProperty("bpm"));
            record.bpmManual = static_cast<bool>(item->getProperty("bpmManual"));
            if (item->hasProperty("key")) {
                record.keyRoot = static_cast<int>(item->getProperty("key"));
                record.minor = static_cast<bool>(item->getProperty("minor"));
                record.hasKey = record.keyRoot >= 0 && record.keyRoot <= 11;
                if (!record.hasKey) record.keyRoot = -1;
            }
            record.keyManual = static_cast<bool>(item->getProperty("keyManual"));
            record.instrument = item->getProperty("instrument").toString();
            record.loop = static_cast<bool>(item->getProperty("loop"));
            record.oneShot = static_cast<bool>(item->getProperty("oneShot"));
            record.favorite = static_cast<bool>(item->getProperty("favorite"));
            if (const auto* tags = item->getProperty("tags").getArray())
                for (const auto& tag : *tags) if (record.tags.size() < 24 && tag.toString().isNotEmpty()) record.tags.add(tag.toString().substring(0, 32));
            if (const auto* ids = item->getProperty("collections").getArray())
                for (const auto& id : *ids) if (findCollection(id.toString()) != nullptr) record.collectionIds.add(id.toString());
            if (const auto* print = item->getProperty("print").getArray(); print != nullptr && print->size() == fingerprintBands) {
                for (int i = 0; i < fingerprintBands; ++i) record.print[static_cast<std::size_t>(i)] = static_cast<float>(static_cast<double>((*print)[i]));
                record.hasPrint = true;
            }
            records.push_back(std::move(record));
        }
        return true;
    }

    juce::String signature() const {
        juce::String text;
        for (const auto& record : records)
            text << record.path << "|" << juce::String(record.size) << "|" << juce::String(record.modifiedMs) << "|" << juce::String(record.favorite ? 1 : 0) << ";";
        text << (truncated ? "t" : "f");
        return text;
    }
    std::vector<Place> places;
    std::vector<Collection> collections;
    std::vector<Record> records;
    int nextCollection = 1;
    bool truncated = false;
};

} // namespace alien::samplelib
