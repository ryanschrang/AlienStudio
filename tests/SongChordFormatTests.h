#pragma once
static void chordFormatTests() {
    alien::SessionProjectData source, parsed; juce::String error;
    require(source.timeline.addChord(0, 3840, 6, alien::ChordType::minor7) != 0, "chord persistence fixture");
    require(source.timeline.addSection(0, 7680, "Verse") != 0, "sections coexist independently with chord ranges");
    const auto json = alien::serializeSessionProject(source);
    require(!json.isEmpty() && alien::parseSessionProject(json, parsed, error), "format 36 chord track serializes and parses");
    require(parsed.timeline.chords.size() == 1 && parsed.timeline.chords[0].root == 6 && parsed.timeline.chords[0].quality == alien::ChordType::minor7
        && parsed.timeline.chords[0].start == 0 && parsed.timeline.chords[0].end == 3840, "chord root, quality and exclusive range roundtrip");
    require(alien::serializeSessionProject(parsed) == json, "chord serialization is canonical with fresh runtime identities");
    {   // format 126: the six added qualities save and load
        alien::SessionProjectData six, back; juce::String err2;
        require(six.timeline.setLengthBars(32), "room for every added quality");
        for (int q = 9; q < alien::timeline::chordQualityCount; ++q)
            require(six.timeline.addChord(static_cast<std::int64_t>(q - 9) * 3840, static_cast<std::int64_t>(q - 8) * 3840, 2, static_cast<alien::ChordType>(q)) != 0, "added quality fixture");
        require(alien::parseSessionProject(alien::serializeSessionProject(six), back, err2) && back.timeline.chords.size() == static_cast<std::size_t>(alien::timeline::chordQualityCount - 9)
            && back.timeline.chords[5].quality == alien::ChordType::dominant7sus4
            && back.timeline.chords.back().quality == alien::ChordType::major7sharp11, "added chord qualities roundtrip");
    }
    {   // REQ-43 (format 164): inversion, voicing and slash bass save and load; a plain chord writes none of them
        require(!json.contains("\"voicing\"") && !json.contains("\"inversion\"") && !json.contains("\"bass\""), "default chord shape is not written");
        alien::SessionProjectData shaped, back; juce::String err2;
        const alien::ChordShape shape{2, alien::ChordVoicing::drop2, 7};
        require(shaped.timeline.addChord(0, 3840, 0, alien::ChordType::major9, shape) != 0, "shaped chord fixture");
        const auto text = alien::serializeSessionProject(shaped);
        require(alien::parseSessionProject(text, back, err2) && back.timeline.chords.size() == 1 && back.timeline.chords[0].shape == shape
            && alien::serializeSessionProject(back) == text, "chord shape roundtrips");
        for (const auto& [field, bad] : {std::pair{"inversion", 7}, std::pair{"voicing", 4}, std::pair{"bass", 12}}) {
            auto broken = juce::JSON::parse(text);
            broken.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("chords").getArray()
                ->getReference(0).getDynamicObject()->setProperty(field, bad);
            require(!alien::parseSessionProject(juce::JSON::toString(broken), back, err2), "a chord shape out of range refuses");
        }
        // A project written before chords had a shape loads them plain.
        auto old = juce::JSON::parse(json); old.getDynamicObject()->setProperty("version", 163);
        require(alien::parseSessionProject(juce::JSON::toString(old), back, err2) && back.timeline.chords[0].shape == alien::ChordShape{}, "format 163 loads plain chords");
    }
    {   // REQ-41 (format 165): a following track keeps the chords it was written against; others write nothing
        require(!json.contains("followChords"), "a track that follows nothing writes nothing");
        alien::SessionProjectData following, back; juce::String err2;
        require(!following.trackSettings.empty(), "follow fixture has a track");
        following.trackSettings[0].follow = std::make_shared<const std::vector<alien::timeline::SongChord>>(
            std::vector<alien::timeline::SongChord>{{1, 0, 3840, 9, alien::ChordType::minor, {}}});
        const auto text = alien::serializeSessionProject(following);
        require(text.contains("followChords") && alien::parseSessionProject(text, back, err2) && back.trackSettings[0].followsChords()
            && back.trackSettings[0].follow->size() == 1 && back.trackSettings[0].follow->front().root == 9
            && back.trackSettings[0].follow->front().quality == alien::ChordType::minor && alien::serializeSessionProject(back) == text, "the written chords roundtrip");
        auto old = juce::JSON::parse(text); old.getDynamicObject()->setProperty("version", 164);
        require(!alien::parseSessionProject(juce::JSON::toString(old), back, err2), "following needs format 165");
    }
    auto root = juce::JSON::parse(json); root.getDynamicObject()->setProperty("version", 35);
    root.getDynamicObject()->getProperty("timeline").getDynamicObject()->removeProperty("chords");
    require(alien::parseSessionProject(juce::JSON::toString(root), parsed, error) && parsed.timeline.chords.empty()
        && parsed.timeline.sections.size() == 1, "format 35 migrates to empty chord track while retaining sections");
    root.getDynamicObject()->setProperty("version", 36);
    require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "format 36 requires chord array");
    for (const auto& field : {"start", "end", "root", "quality"}) {
        root = juce::JSON::parse(json);
        auto* array = root.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("chords").getArray();
        array->getReference(0).getDynamicObject()->setProperty(field, 1.5);
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "chord fields use strict integer types");
    }
    for (const auto& field : {"root", "quality", "start", "end"}) {
        root = juce::JSON::parse(json);
        auto* array = root.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("chords").getArray();
        array->getReference(0).getDynamicObject()->setProperty(field, juce::String(field) == "root" ? 12 : juce::String(field) == "quality" ? alien::timeline::chordQualityCount : -1);
        require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "invalid chord root, quality or range refuses");
    }
    root = juce::JSON::parse(json); auto* array = root.getDynamicObject()->getProperty("timeline").getDynamicObject()->getProperty("chords").getArray();
    auto overlapping = juce::var(new juce::DynamicObject()); auto* item = overlapping.getDynamicObject();
    item->setProperty("start", 240); item->setProperty("end", 4000); item->setProperty("root", 0); item->setProperty("quality", 0); array->add(overlapping);
    require(!alien::parseSessionProject(juce::JSON::toString(root), parsed, error), "overlapping chord ranges cannot load");
}
