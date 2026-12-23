#pragma once

// REQ-30: opens a .dawproject archive. The file is untrusted: sizes are capped, and nothing is written outside the
// media folder (entry paths are never used as file paths, only their file names).

#include "DawProjectImport.h"
#include "PluginStateConvert.h"
#include <map>
#include <memory>

namespace alien::dawproject {

inline constexpr juce::int64 maxXmlBytes = 64 * 1024 * 1024;
inline constexpr juce::int64 maxMediaBytes = 2LL * 1024 * 1024 * 1024;   // all extracted audio together

// Reads at most `limit` bytes of an entry; false when it holds more (whatever its header claims) or cannot be read.
inline bool readEntry(juce::ZipFile& zip, int index, juce::int64 limit, juce::OutputStream& out) {
    const std::unique_ptr<juce::InputStream> in(zip.createStreamForEntry(index));
    if (in == nullptr) return false;
    juce::HeapBlock<char> buffer(65536);
    juce::int64 total = 0;
    for (;;) {
        const int got = in->read(buffer, 65536);
        if (got <= 0) return got == 0;
        total += got;
        if (total > limit || !out.write(buffer, static_cast<std::size_t>(got))) return false;
    }
}

// Whether a path the file names outside its own archive may be looked at. Never a network path: touching
// \\server\share makes Windows offer the person's sign-in to that server.
inline bool usableOutsidePath(const juce::String& path) {
    if (path.replaceCharacter('\\', '/').startsWith("//")) return false;
    return juce::StringArray{"wav", "mp3", "flac", "aif", "aiff", "ogg", "m4a", "aac"}
        .contains(path.fromLastOccurrenceOf(".", false, false), true);
}

// XML from a stranger must not declare entities: they can expand without limit.
inline bool declaresDocumentType(const juce::String& text) { return text.contains("<!DOCTYPE") || text.contains("<!ENTITY"); }

// `media` is where the archive's audio is copied; it is created only when there is audio. `plugin` is the app's own.
inline bool open(const juce::File& file, const juce::File& media,
                 const std::function<bool(const PluginRef&, PluginState&)>& plugin,
                 foreign::Project& out, juce::String& error) {
    juce::ZipFile zip(file);
    const int xmlIndex = zip.getIndexOfFileName("project.xml");
    if (xmlIndex < 0) { error = "This is not a DAWproject file."; return false; }
    juce::MemoryOutputStream text;
    if (!readEntry(zip, xmlIndex, maxXmlBytes, text)) { error = "project.xml is too large or damaged."; return false; }
    const auto source = text.toString();
    if (declaresDocumentType(source)) { error = "project.xml declares a document type, which DAWproject does not."; return false; }
    const auto xml = juce::parseXML(source);
    if (xml == nullptr) { error = "project.xml is not valid XML."; return false; }

    std::map<juce::String, juce::String> extracted;
    juce::int64 written = 0;
    Context context;
    context.plugin = plugin;
    context.read = [&zip](const juce::String& path, juce::MemoryBlock& bytes) {
        const int index = zip.getIndexOfFileName(path);
        if (index < 0) return false;
        juce::MemoryOutputStream stream(bytes, false);
        return readEntry(zip, index, static_cast<juce::int64>(plugin_state::maxStateBytes) + 65536, stream);
    };
    context.media = [&](const juce::String& path) -> juce::String {
        if (const auto found = extracted.find(path); found != extracted.end()) return found->second;
        const int index = zip.getIndexOfFileName(path);
        if (index < 0) {   // a file the other program left outside the archive
            if (!usableOutsidePath(path)) return {};
            const auto outside = juce::File::isAbsolutePath(path) ? juce::File(path) : file.getSiblingFile(path);
            return outside.existsAsFile() ? outside.getFullPathName() : juce::String{};
        }
        const auto name = juce::File::createLegalFileName(path.fromLastOccurrenceOf("/", false, false)
                                                              .fromLastOccurrenceOf("\\", false, false));
        if (name.isEmpty() || name.containsOnly(".") || media.createDirectory().failed()) return {};
        const auto to = media.getChildFile(juce::String(static_cast<int>(extracted.size()) + 1) + "_" + name);
        if (to.getParentDirectory() != media) return {};
        juce::TemporaryFile temporary(to);
        {
            juce::FileOutputStream stream(temporary.getFile());
            if (!stream.openedOk() || !readEntry(zip, index, maxMediaBytes - written, stream)) return {};
            written += stream.getPosition();
        }
        if (!temporary.overwriteTargetFileWithTemporary()) return {};
        extracted[path] = to.getFullPathName();
        return to.getFullPathName();
    };
    return read(*xml, context, out, error);
}

} // namespace alien::dawproject
