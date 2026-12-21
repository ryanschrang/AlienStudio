#pragma once
#include <juce_core/juce_core.h>
#include <cmath>

// REQ-24: how the files a project makes are named, and the folder its recordings go in. Each name is a pattern with
// wildcards: {project} {date} {time} {bpm} everywhere, and {track}, {kind} (loop or overdub), {source} (the clip a render
// was made from), {number} and {name} (a stem) where they mean something. The defaults are the names used before.
namespace alien {
struct FileNaming {
    static constexpr int maxLength = 128;
    juce::String take{"{track} take"}, loop{"{track} {kind}"}, render{"{source}"}, exportName{"{project}"},
        stem{"{number} - {name}"}, stemsFolder{"Alien Studio stems"}, takesFolder{"{project} takes"};
    bool operator==(const FileNaming& o) const {
        return take == o.take && loop == o.loop && render == o.render && exportName == o.exportName && stem == o.stem
            && stemsFolder == o.stemsFolder && takesFolder == o.takesFolder;
    }
    bool isDefault() const { return *this == FileNaming{}; }
    bool valid() const {
        for (const auto* p : {&take, &loop, &render, &exportName, &stem, &stemsFolder, &takesFolder})
            if (p->length() > maxLength) return false;
        return true;
    }
};

namespace file_naming {
struct Values {
    juce::String project, track, kind, source, name;
    int number{};
    double bpm{};
    juce::Time now{juce::Time::getCurrentTime()};
};

inline juce::String expand(const juce::String& pattern, const Values& v) {
    juce::String out;
    for (int i = 0; i < pattern.length();) {
        const int end = pattern[i] == '{' ? pattern.indexOfChar(i + 1, '}') : -1;
        if (end < 0) { out += juce::String::charToString(pattern[i++]); continue; }
        const auto key = pattern.substring(i + 1, end).toLowerCase();
        if (key == "project") out += v.project;
        else if (key == "track") out += v.track;
        else if (key == "kind") out += v.kind;
        else if (key == "source") out += v.source;
        else if (key == "name") out += v.name;
        else if (key == "number") out += juce::String(v.number).paddedLeft('0', 2);
        else if (key == "bpm") out += juce::String(juce::roundToInt(v.bpm));
        else if (key == "date") out += v.now.formatted("%Y-%m-%d");
        else if (key == "time") out += v.now.formatted("%H-%M-%S");
        else out += pattern.substring(i, end + 1);
        i = end + 1;
    }
    return out;
}

// One legal file name, never a path: separators are dropped, and so are leading and trailing dots and spaces.
inline juce::String legal(const juce::String& text) {
    return juce::File::createLegalFileName(text).trim().trimCharactersAtStart(". ").trimCharactersAtEnd(". ").substring(0, 180);
}

inline juce::String fileName(const juce::String& pattern, const char* fallback, const Values& v) {
    const auto made = legal(expand(pattern, v));
    return made.isNotEmpty() ? made : legal(expand(fallback, v));
}

// A folder below `base`: "/" or "\\" in the pattern start a subfolder; "." and ".." parts are left out.
inline juce::File folderBelow(const juce::File& base, const juce::String& pattern, const char* fallback, const Values& v) {
    auto folder = base;
    for (const auto& part : juce::StringArray::fromTokens(pattern, "/\\", ""))
        if (const auto name = legal(expand(part, v)); name.isNotEmpty()) folder = folder.getChildFile(name);
    return folder != base ? folder : base.getChildFile(legal(expand(fallback, v)));
}
}
}
