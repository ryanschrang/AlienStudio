#pragma once
// SetRackChannelSoundFontPreset (T2-02 part 2b): which preset of a SoundFont a channel plays, as one Undo step, saved in
// format 135. RackEngineTests plays a clip's preset; ChannelRackViewTests has no menu check (it needs a real file).
#include "Sf2TestFont.h"
#include "SoundFontImport.h"
static void rackSoundFontCommandChecks() {
    auto engine = std::make_unique<ToneEngine>();
    alien::ProjectController c(*engine);
    cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto& rack = c.document().channelRack;
    require(commands.execute(cmd::AddRackChannel{"kick"}).changed, "a sample channel");
    const int channel = rack.channelCount - 1;
    const auto bytes = sf2_test::makeFont();
    const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("AlienStudioPresetPick.sf2");
    require(file.replaceWithData(bytes.data(), bytes.size()), "the SoundFont is written");
    const auto decoded = alien::decodeRackAudioClip(file);
    require(decoded.clip != nullptr, "the SoundFont decodes");
    require(commands.execute(cmd::LoadRackSample{channel, file.getFullPathName(), "font", decoded.clip}).changed, "a channel plays the SoundFont");
    c.markAsNewBaseline();
    const auto before = c.document();
    const auto preset = [&] { return rack.info[static_cast<std::size_t>(channel)].soundFontPreset; };
    require(preset() == 0, "it starts on the first preset");

    const cmd::SetRackChannelSoundFontPreset edit{channel, 3};
    const auto preview = commands.preview(cmd::Command{edit});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    const auto result = commands.execute(edit);
    require(result.ok && result.changed && preset() == 3 && c.undoLabel() == "Choose SoundFont preset", "it chooses the preset as one Undo step");
    require(!commands.execute(edit).changed, "the same preset again changes nothing");
    require(c.undo() && preset() == 0, "Undo goes back");

    const auto says = [&](const cmd::SetRackChannelSoundFontPreset& bad, const char* why) {
        const auto r = commands.execute(bad);
        require(!r.ok && r.error.contains(why), why);
    };
    says({channel, -1}, "0 to");
    says({channel, alien::rack::maxSoundFontPreset + 1}, "0 to");
    says({99, 1}, "no rack channel");
    require(commands.execute(cmd::AddRackChannel{"snare"}).changed, "a built-in sound channel");
    says({rack.channelCount - 1, 1}, "SoundFont");

    // Saved (format 135), read back, a bad value refused; a new sample goes back to the first preset.
    require(commands.execute(edit).changed, "chosen again");
    {
        const auto saved = alien::rack::rackToVar(rack);
        alien::rack::Project read; juce::String error;
        require(alien::rack::rackFromVar(saved, read, error) && read.info[static_cast<std::size_t>(channel)].soundFontPreset == 3, "the preset is saved");
        auto json = juce::JSON::toString(saved);
        require(json.indexOf("soundFontPreset") == json.lastIndexOf("soundFontPreset") && json.contains("soundFontPreset"), "only that channel writes it");
        auto bad = juce::JSON::parse(json);
        for (auto& entry : *bad.getProperty("channels", {}).getArray())
            if (auto* o = entry.getDynamicObject(); o != nullptr && o->hasProperty("soundFontPreset")) o->setProperty("soundFontPreset", -2);
        alien::rack::Project rejected;
        require(!alien::rack::rackFromVar(bad, rejected, error) && error.contains("SoundFont"), "a negative preset is refused on load");
    }
    {
        auto copy = rack;
        require(copy.setSample(channel, "builtin:kick") && copy.info[static_cast<std::size_t>(channel)].soundFontPreset == 0, "a new sound starts on the first preset");
    }

    juce::String error;
    const cmd::Command asCommand = edit;
    const auto parsed = cmd::parse(cmd::name(asCommand), juce::JSON::parse(juce::JSON::toString(cmd::arguments(asCommand))), error);
    require(parsed && std::get<cmd::SetRackChannelSoundFontPreset>(*parsed).preset == 3 && std::get<cmd::SetRackChannelSoundFontPreset>(*parsed).channel == channel,
            "it round-trips through its script form");
    require(cmd::describe(c.document(), asCommand).contains("preset 4"), "it describes itself");
    file.deleteFile();
    std::cout << "PASS: Channel Rack SoundFont preset" << std::endl;
}
