#pragma once
// Macro variations (RACK-01, T2-02): a rack keeps its eight macro values under a name and recalls them as one Undo
// step; Randomize moves the mapped macros from a seed; saved in format 48.
static void macroVariationChecks() {
    using alien::RackStage;
    namespace me = alien::macro_edit;
    auto engine = std::make_unique<ToneEngine>(); alien::ProjectController c(*engine); cmd::CommandEngine commands(c);
    c.pushDocumentToEngine();
    const auto run = [&](const cmd::Command& edit, const char* what) { require(commands.execute(edit).changed, what); };
    run(cmd::InsertDevice{RackStage::track, 0, 0, deviceEffect("Filter")}, "fixture: an effect");
    const auto& rack = c.document().tracks[0].plugins;
    const auto filter = rack.effects[0].instanceId;
    run(cmd::MapRackMacro{RackStage::track, 0, 0, filter, "cutoff", 0, 1}, "fixture: macro 1 moves the cutoff");
    run(cmd::MapRackMacro{RackStage::track, 0, 2, filter, "resonance", 0, 1}, "fixture: macro 3 moves the resonance");
    run(cmd::SetRackMacro{RackStage::track, 0, 0, 0.25}, "fixture: macro 1 at 25%");
    run(cmd::SetRackMacro{RackStage::track, 0, 2, 0.75}, "fixture: macro 3 at 75%");
    run(cmd::SetRackMacro{RackStage::track, 0, 5, 0.5}, "fixture: an unmapped macro at 50%");
    c.markAsNewBaseline();
    const auto before = c.document();

    // Keep: the eight values under a name, previewed and undone.
    const cmd::StoreMacroVariation keep{RackStage::track, 0, "  Verse  "};
    const auto preview = commands.preview(cmd::Command{keep});
    require(preview.ok && preview.changed && alien::sameContent(before, c.document()), "Preview changes nothing");
    const auto stored = commands.execute(keep);
    require(stored.ok && alien::sameContent(preview.after, c.document()) && c.undoLabel() == "Store macro variation", "a variation is kept as one Undo step");
    require(rack.macroVariations.size() == 1 && rack.macroVariations[0].name == "Verse" && rack.macroVariations[0].values[0] == 0.25f
            && rack.macroVariations[0].values[2] == 0.75f && rack.macroVariations[0].values[5] == 0.5f, "it holds every macro's value, its name trimmed");
    require(cmd::describe(c.document(), cmd::Command{keep}).contains("variation \"Verse\""), "it describes itself");

    // Recall: the stored values come back as one Undo step of macro moves.
    run(cmd::SetRackMacro{RackStage::track, 0, 0, 0.9}, "move macro 1");
    run(cmd::SetRackMacro{RackStage::track, 0, 2, 0.1}, "move macro 3");
    const auto values = me::variationValues(rack, 0);
    require(values.has_value() && !me::variationValues(rack, 3).has_value(), "a variation's values, and none for one that is not there");
    std::vector<cmd::Command> recall;
    for (int m = 0; m < alien::rackMacroCount; ++m) recall.push_back(cmd::SetRackMacro{RackStage::track, 0, m, (*values)[static_cast<std::size_t>(m)]});
    require(commands.batch(recall, "Recall macro variation").changed && rack.macros[0].value == 0.25f && rack.macros[2].value == 0.75f,
            "recalling it sets the macros back");
    require(c.undo() && rack.macros[0].value == 0.9f && rack.macros[2].value == 0.1f, "and one Undo returns to where they were");

    // Randomize: only mapped macros move, the same seed gives the same values, each a whole percent.
    {
        const auto a = me::randomValues(rack, 1234), b = me::randomValues(rack, 1234), other = me::randomValues(rack, 99);
        require(a == b && a != other, "the same seed gives the same values; another seed others");
        require(a[5] == 0.5f && a[1] == 0.0f && a[7] == 0.0f, "unmapped macros keep their values");
        for (const float v : a) require(v >= 0.0f && v <= 1.0f && std::abs(v * 100.0f - std::round(v * 100.0f)) < 1e-4f, "each value is a whole percent from 0 to 1");
    }

    // Refusals.
    const auto says = [&](const cmd::Command& bad, const char* why) {
        const auto refused = commands.execute(bad);
        require(!refused.ok && refused.error.contains(why), why);
    };
    says(cmd::StoreMacroVariation{RackStage::track, 0, "   "}, "needs a name");
    says(cmd::RemoveMacroVariation{RackStage::track, 0, 4}, "no variation 5");
    says(cmd::StoreMacroVariation{RackStage::bus, 99, "Nope"}, "There is no plugin rack");
    for (int i = 1; i < alien::maxMacroVariations; ++i) run(cmd::StoreMacroVariation{RackStage::track, 0, "V" + juce::String(i)}, "keep more variations");
    says(cmd::StoreMacroVariation{RackStage::track, 0, "Ninth"}, "at most 8 variations");
    const auto beforeUpdate = c.document();
    const cmd::StoreMacroVariation update{RackStage::track, 0, {}, 0};
    juce::String updateError;
    const auto parsedUpdate = cmd::parse("StoreMacroVariation", cmd::arguments(cmd::Command{update}), updateError);
    require(parsedUpdate && std::get<cmd::StoreMacroVariation>(*parsedUpdate).variation == 0,
        "the update slot round-trips through its script form");
    require(commands.batch({update}, "Update macro variation").changed
        && rack.macroVariations.size() == static_cast<std::size_t>(alien::maxMacroVariations)
        && rack.macroVariations[0].name == "Verse" && rack.macroVariations[0].values[0] == 0.9f
        && rack.macroVariations[1].name == "V1", "update overwrites the values in place even at capacity");
    require(c.undo() && alien::sameContent(beforeUpdate, c.document()), "one Undo restores the previous variation");
    says(cmd::StoreMacroVariation{RackStage::track, 0, {}, 8}, "no variation 9");

    // Rename changes only the selected name, including when all eight slots are occupied.
    const auto beforeRename = c.document();
    const auto savedValues = rack.macroVariations[0].values;
    const cmd::RenameMacroVariation rename{RackStage::track, 0, 0, "  Chorus  "};
    const auto renamePreview = commands.preview(cmd::Command{rename});
    require(renamePreview.ok && renamePreview.changed && alien::sameContent(beforeRename, c.document()), "rename Preview is side-effect free");
    run(rename, "rename at capacity");
    require(alien::sameContent(renamePreview.after, c.document()) && c.undoLabel() == "Rename macro variation"
        && rack.macroVariations[0].name == "Chorus" && rack.macroVariations[0].values == savedValues
        && rack.macroVariations[1].name == "V1" && rack.macros == beforeRename.tracks[0].plugins.macros,
        "rename trims the name and preserves saved values, current macros and other slots");
    const auto renamed = c.document();
    const auto unchangedRename = commands.execute(rename);
    require(unchangedRename.ok && !unchangedRename.changed, "renaming to the same trimmed name changes nothing");
    require(c.undo() && alien::sameContent(beforeRename, c.document()), "one Undo restores the old name");
    require(c.redo() && alien::sameContent(renamed, c.document()), "one Redo restores the renamed variation");
    const auto renameHistory = historyOf(c);
    says(cmd::RenameMacroVariation{RackStage::track, 0, 0, "   "}, "needs a name");
    says(cmd::RenameMacroVariation{RackStage::track, 0, 0, juce::String::repeatedString("x", alien::maxMacroNameChars + 1)}, "needs a name");
    says(cmd::RenameMacroVariation{RackStage::track, 0, -1, "Nope"}, "no variation");
    says(cmd::RenameMacroVariation{RackStage::track, 0, 8, "Nope"}, "no variation 9");
    says(cmd::RenameMacroVariation{RackStage::bus, 99, 0, "Nope"}, "There is no plugin rack");
    require(alien::sameContent(renamed, c.document()) && historyOf(c) == renameHistory, "refused renames preserve the document and history");
    juce::String renameError;
    const auto parsedRename = cmd::parse("RenameMacroVariation", cmd::arguments(cmd::Command{rename}), renameError);
    const auto* renameBack = parsedRename ? std::get_if<cmd::RenameMacroVariation>(&*parsedRename) : nullptr;
    require(renameBack && renameBack->stage == rename.stage && renameBack->rack == rename.rack
        && renameBack->variation == rename.variation && renameBack->name == rename.name, "rename round-trips through its script form");
    require(cmd::describe(beforeRename, cmd::Command{rename}).contains("\"Verse\" to \"Chorus\""), "rename describes the old and new names");
    auto missingName = cmd::arguments(cmd::Command{rename});
    missingName.getDynamicObject()->removeProperty("name");
    require(!cmd::parse("RenameMacroVariation", missingName, renameError), "rename scripts require a name");

    // Saved and read back (format 48); a format 47 file cannot hold them.
    {
        alien::PluginRackState read;
        require(alien::rackFromVar(alien::rackToVar(rack), read) && read.macroVariations == rack.macroVariations, "variations are saved with the rack");
        auto bad = alien::rackToVar(rack);
        bad.getDynamicObject()->getProperty("macroVariations").getArray()->getReference(0).getDynamicObject()->setProperty("values", juce::Array<juce::var>{0.5});
        alien::PluginRackState refused;
        require(!alien::rackFromVar(bad, refused), "a variation without eight values is refused on load");
        alien::PluginRackState plain;
        require(!alien::rackToVar(plain).getDynamicObject()->hasProperty("macroVariations"), "a rack without variations writes none");
        const auto json = alien::serializeSessionProject(alien::toProjectData(c.document()));
        alien::SessionProjectData loaded; juce::String error;
        require(alien::parseSessionProject(json, loaded, error) && loaded.plugins[0].macroVariations.size() == static_cast<std::size_t>(alien::maxMacroVariations),
                "a project keeps them");
        require(loaded.plugins[0].macroVariations[0].name == "Chorus" && loaded.plugins[0].macroVariations[0].values == savedValues,
                "the renamed variation and its original values survive a project round trip");
        auto old = juce::JSON::parse(json);
        old.getDynamicObject()->setProperty("version", 47);
        require(!alien::parseSessionProject(juce::JSON::toString(old), loaded, error) && error.contains("format 48"), "a format 47 file cannot hold them");
    }

    // Forget, and the script form.
    run(cmd::RemoveMacroVariation{RackStage::track, 0, 0}, "forget the first");
    require(rack.macroVariations.size() == static_cast<std::size_t>(alien::maxMacroVariations - 1) && rack.macroVariations[0].name == "V1"
            && c.undoLabel() == "Remove macro variation", "forgetting removes it, as one Undo step");
    juce::String error;
    const auto parsed = cmd::parse("StoreMacroVariation", cmd::arguments(cmd::Command{keep}), error);
    const auto* back = parsed ? std::get_if<cmd::StoreMacroVariation>(&*parsed) : nullptr;
    require(back && back->stage == RackStage::track && back->rack == 0 && back->name == "  Verse  ", "StoreMacroVariation round-trips through its script form");
    const auto removeParsed = cmd::parse("RemoveMacroVariation", cmd::arguments(cmd::Command{cmd::RemoveMacroVariation{RackStage::master, 0, 2}}), error);
    require(removeParsed && std::get_if<cmd::RemoveMacroVariation>(&*removeParsed)->variation == 2, "and RemoveMacroVariation");
    std::cout << "PASS: macro variations" << std::endl;
}
