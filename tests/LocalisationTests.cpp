#include "AppearancePanel.h"
#include "AppearancePrefs.h"
#include "ApplicationToolbar.h"
#include "Keymap.h"
#include "PianoRollEditor.h"
#include "UiLocale.h"
#include "presets/PresetNames.h"
#include <cstdlib>
#include <iostream>
#include <algorithm>
#include <iterator>
#include <vector>

static void require(bool value, const char* message) {
    if (!value) { std::cerr << "FAILED: " << message << '\n'; std::exit(1); }
}

// The Piano Roll's wording as the text-matching table that UISCALE-04 removed listed it: the English it
// matched and the Spanish it gave. Each is now an id in the one catalogue and must read exactly as it did.
using Id = alien::locale::Id;
struct FormerPhrase { Id id; const char* en; const char* es; };
static const FormerPhrase formerPhrases[] = {
        {Id::rollSnap, "Snap", "Ajuste"}, {Id::rollOff, "Off", "Desactivado"}, {Id::rollVelocity, "Velocity", "Velocidad"},
        {Id::rollChance, "Chance", "Probabilidad"}, {Id::rollClear, "Clear", "Borrar"}, {Id::rollLoadExample, "Load example", "Cargar ejemplo"},
        {Id::rollHighToLow, "High to low", "De agudo a grave"}, {Id::rollChord, "Chord", "Acorde"},
        {Id::rollUseSongChord, "Use Song chord", "Usar acorde de la canción"}, {Id::rollPreview, "Preview", "Escuchar"},
        {Id::rollRoot, "Root", "Tónica"}, {Id::rollScale, "Scale", "Escala"}, {Id::rollHighlightScale, "Highlight scale", "Resaltar escala"},
        {Id::rollSnapNotePitches, "Snap note pitches", "Ajustar alturas"}, {Id::rollSnapToSongChords, "Snap to Song chords", "Ajustar a los acordes"},
        {Id::rollFollowProjectScale, "Follow project scale", "Seguir la escala del proyecto"},
        {Id::rollUseAsProjectScale, "Use as project scale", "Usar como escala del proyecto"}, {Id::rollApply, "Apply", "Aplicar"},
        {Id::rollCancel, "Cancel", "Cancelar"}, {Id::rollDone, "Done", "Listo"}, {Id::rollSongChords, "Song chords", "Acordes de la canción"},
        {Id::rollScaleSteps, "Scale steps", "Grados de la escala"}, {Id::rollProjectScale, "Project scale", "Escala del proyecto"},
        {Id::rollAll, "All", "Todas"}, {Id::rollUsed, "Used", "Usadas"}, {Id::rollRandomSeed, "Random seed", "Semilla aleatoria"},
        {Id::rollInversion, "Inversion", "Inversión"}, {Id::rollTonicOctave, "Tonic octave", "Octava de la tónica"},
        {Id::rollPitchMidi, "Pitch (MIDI)", "Altura (MIDI)"}, {Id::rollStrum, "Strum", "Rasgueo"}, {Id::rollChop, "Chop", "Trocear"},
        {Id::rollRandomize, "Randomize", "Aleatorizar"}, {Id::rollQuantize, "Quantize", "Cuantizar"},
        {Id::rollChordStamp, "Chord stamp", "Sello de acordes"}, {Id::rollInvertUp, "Invert up", "Invertir hacia arriba"},
        {Id::rollInvertDown, "Invert down", "Invertir hacia abajo"}, {Id::rollReverse, "Reverse", "Invertir en el tiempo"},
        {Id::rollArpeggiate, "Arpeggiate", "Arpegiar"}, {Id::rollChordProgression, "Chord progression", "Progresión de acordes"},
        {Id::rollEuclideanRhythm, "Euclidean rhythm", "Ritmo euclídeo"}, {Id::rollSeedMelody, "Seed melody", "Melodía con semilla"},
        {Id::rollLegato, "Legato", "Ligado"}, {Id::rollFlam, "Flam", "Redoble corto"}, {Id::rollRecombine, "Recombine", "Recombinar"},
        {Id::rollShapeMelody, "Shape melody", "Dar forma a la melodía"}, {Id::rollConnect, "Connect", "Conectar"},
        {Id::rollTimeWarp, "Time warp", "Deformar el tiempo"}, {Id::rollVelocityRamp, "Velocity ramp", "Rampa de velocidad"},
        {Id::rollPitchMirror, "Pitch mirror", "Espejo de alturas"}, {Id::rollDouble, "Double", "Duplicar voces"},
        {Id::rollStretch, "Stretch", "Estirar"}, {Id::rollMajor, "Major", "Mayor"}, {Id::rollMinor, "Minor", "Menor"},
        {Id::rollDiminished, "Diminished", "Disminuido"}, {Id::rollAugmented, "Augmented", "Aumentado"},
        {Id::rollSuspended2, "Suspended 2", "Suspendido 2"}, {Id::rollSuspended4, "Suspended 4", "Suspendido 4"},
        {Id::rollDominant7, "Dominant 7", "Dominante 7"}, {Id::rollMajor7, "Major 7", "Mayor 7"}, {Id::rollMinor7, "Minor 7", "Menor 7"},
        {Id::rollNaturalMinor, "Natural minor", "Menor natural"}, {Id::rollHarmonicMinor, "Harmonic minor", "Menor armónica"},
        {Id::rollMelodicMinor, "Melodic minor", "Menor melódica"}, {Id::rollDorian, "Dorian", "Dórico"},
        {Id::rollMixolydian, "Mixolydian", "Mixolidio"}, {Id::rollMajorPentatonic, "Major pentatonic", "Pentatónica mayor"},
        {Id::rollMinorPentatonic, "Minor pentatonic", "Pentatónica menor"}, {Id::rollChromatic, "Chromatic", "Cromática"},
        {Id::rollShufflePitches, "Shuffle pitches", "Barajar alturas"}, {Id::rollRotatePitches, "Rotate pitches", "Rotar alturas"},
        {Id::rollShuffleVelocities, "Shuffle velocities", "Barajar velocidades"}, {Id::rollRise, "Rise", "Subida"}, {Id::rollFall, "Fall", "Bajada"},
        {Id::rollArch, "Arch", "Arco"}, {Id::rollValley, "Valley", "Valle"}, {Id::rollWave, "Wave", "Onda"},
        {Id::rollAnyPitch, "Any pitch", "Cualquier altura"}, {Id::rollSongChordTones, "Song chord tones", "Notas del acorde"},
        {Id::rollMidiPitch, "MIDI pitch", "Altura MIDI"}, {Id::rollSnapToProjectScale, "Snap to project scale", "Ajustar a la escala"},
        {Id::rollScaleDegree, "Scale degree", "Grado de la escala"}, {Id::rollStepRecording, "Step recording", "Grabación por pasos"},
        {Id::rollSelectAll, "Select all", "Seleccionar todo"}, {Id::rollCopy, "Copy", "Copiar"}, {Id::rollPaste, "Paste", "Pegar"},
        {Id::rollDuplicate, "Duplicate", "Duplicar"}, {Id::rollTransposeUpASemitone, "Transpose up a semitone", "Subir un semitono"},
        {Id::rollTransposeDownASemitone, "Transpose down a semitone", "Bajar un semitono"},
        {Id::rollTransposeUpAnOctave, "Transpose up an octave", "Subir una octava"},
        {Id::rollTransposeDownAnOctave, "Transpose down an octave", "Bajar una octava"},
        {Id::rollTransposeUpAScaleStep, "Transpose up a scale step", "Subir un grado"},
        {Id::rollTransposeDownAScaleStep, "Transpose down a scale step", "Bajar un grado"},
        {Id::rollSplitSelectedNotesAtCursor, "Split selected notes at cursor", "Dividir las notas en el cursor"},
        {Id::rollToggleSlideNotes, "Toggle slide notes", "Alternar notas deslizantes"}, {Id::rollTrackDefault, "Track default", "El de la pista"},
        {Id::rollMidiChannel, "MIDI Channel", "Canal MIDI"}, {Id::rollNoteColourAndMidiChannel, "Note colour and MIDI channel", "Color y canal MIDI"},
        {Id::rollResetVelocityDeviation, "Reset velocity deviation", "Restablecer desviación de velocidad"},
        {Id::rollExtractGrooveFromClip, "Extract groove from clip", "Extraer groove del clip"},
        {Id::rollExtractGrooveFromAudioToGroovePool, "Extract groove from audio to Groove Pool", "Extraer groove del audio a la reserva"},
        {Id::rollEditLiveGroove, "Edit live groove...", "Editar groove en directo..."},
        {Id::rollBakeTheLiveGrooveIntoTheNotes, "Bake the live groove into the notes", "Fijar el groove en las notas"},
        {Id::rollRemoveTheLiveGroove, "Remove the live groove", "Quitar el groove en directo"},
        {Id::rollClearGroovePool, "Clear groove pool", "Vaciar la reserva de grooves"}, {Id::rollGroovePool, "Groove Pool", "Reserva de grooves"},
        {Id::rollClearMpeExpression, "Clear MPE expression", "Borrar expresión MPE"}, {Id::rollMpeExpression, "MPE expression", "Expresión MPE"},
        {Id::rollLaneBelowTheNotes, "Lane below the notes", "Carril bajo las notas"}, {Id::rollAddLane, "Add lane", "Añadir carril"},
        {Id::rollDrawControllers, "Draw controllers", "Dibujar controladores"}, {Id::rollFreehand, "Freehand", "A mano alzada"},
        {Id::rollStepsOnTheGrid, "Steps on the grid", "Pasos en la rejilla"},
        {Id::rollLineClickToClick, "Line, click to click", "Línea, de clic a clic"},
        {Id::rollRemoveThisLane, "Remove this lane", "Quitar este carril"},
        {Id::rollCaptureMidi, "Capture MIDI (what you just played)", "Capturar MIDI (lo que acaba de tocar)"},
        {Id::rollImportMidiClip, "Import MIDI clip...", "Importar clip MIDI..."},
        {Id::rollImportFromStarterPack, "Import from Starter Pack", "Importar del paquete inicial"},
        {Id::rollImportMusicxmlClip, "Import MusicXML clip...", "Importar clip MusicXML..."},
        {Id::rollExportMidiClip, "Export MIDI clip...", "Exportar clip MIDI..."},
        {Id::rollExportMusicxmlClip, "Export MusicXML clip...", "Exportar clip MusicXML..."},
        {Id::rollCNotesOnly, "C notes only", "Solo las notas Do"}, {Id::rollAllNotes, "All notes", "Todas las notas"},
        {Id::rollKeyboardLabels, "Keyboard labels", "Nombres del teclado"}, {Id::rollUsedNotes, "Used notes", "Notas usadas"},
        {Id::rollScaleNotes, "Scale notes", "Notas de la escala"}, {Id::rollShowRows, "Show rows", "Mostrar filas"},
        {Id::rollOtherClipsInThisScene, "Other clips in this scene", "Otros clips de esta escena"},
        {Id::rollThisTracksClipsInOtherScenes, "This track's clips in other scenes", "Clips de esta pista en otras escenas"},
        {Id::rollEditThemWithThisClip, "Edit them with this clip", "Editarlos con este clip"}, {Id::rollGhostNotes, "Ghost notes", "Notas fantasma"},
        {Id::rollCc1Modulation, "CC 1 Modulation", "CC 1 Modulación"}, {Id::rollCc7Volume, "CC 7 Volume", "CC 7 Volumen"},
        {Id::rollCc11Expression, "CC 11 Expression", "CC 11 Expresión"}, {Id::rollCc64Sustain, "CC 64 Sustain", "CC 64 Pedal de sustain"},
        {Id::rollPitchBend, "Pitch Bend", "Rueda de tono"}, {Id::rollChannelPressure, "Channel Pressure", "Presión de canal"},
        {Id::rollKeyPressure, "Key pressure", "Presión por tecla"}, {Id::rollProgramChange, "Program Change", "Cambio de programa"},
        {Id::rollMpePressure, "MPE pressure", "Presión MPE"}, {Id::rollMpePitchBend, "MPE pitch bend", "Tono MPE"},
        {Id::rollMpeSlide, "MPE slide", "Deslizamiento MPE"},
};

static juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }
static juce::Component* named(juce::Component& parent, const char* name) {
    for (auto* child : parent.getChildren())
        if (child->getName() == name) return child;
    return nullptr;
}
static bool hasLabel(juce::Component& parent, const juce::String& text) {
    for (auto* child : parent.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->getText() == text) return true;
    return false;
}
static juce::String buttonText(juce::Component& parent, const char* name) {
    auto* button = dynamic_cast<juce::Button*>(named(parent, name));
    return button != nullptr ? button->getButtonText() : juce::String("(no such button)");
}
static juce::String choiceText(juce::ComboBox& box, int id) { return box.getItemText(box.indexOfItemId(id)); }
static bool lists(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
        if (it.getItem().text == text) return true;
    return false;
}
static juce::String itemText(const juce::PopupMenu& menu, int id) {
    for (juce::PopupMenu::MenuItemIterator it(menu, true); it.next();)
        if (it.getItem().itemID == id) return it.getItem().text;
    return {};
}

// What a Piano Roll shows in one language: labels, buttons, drop-downs (with what is chosen), the open tool panel and
// the Edit menu. The expected texts are the ones the old table produced.
static void pianoRollShows(alien::PianoRollEditor& roll, bool spanish) {
    const auto say = [spanish](const char* en, const char* es) { return utf8(spanish ? es : en); };
    auto* tools = dynamic_cast<juce::ComboBox*>(named(roll, "Piano roll processing tool"));
    auto* scale = dynamic_cast<juce::ComboBox*>(named(roll, "Scale type"));
    auto* snap = dynamic_cast<juce::ComboBox*>(named(roll, "Piano roll grid snap"));
    require(tools != nullptr && scale != nullptr && snap != nullptr, "piano roll drop-downs are found by name");

    require(hasLabel(roll, say("Snap", "Ajuste")) && hasLabel(roll, say("Velocity", "Velocidad"))
                && hasLabel(roll, say("Chance", "Probabilidad")), "piano roll toolbar labels");
    require(buttonText(roll, "Clear piano roll notes") == say("Clear", "Borrar"), "piano roll Clear button");
    require(buttonText(roll, "Load example piano roll melody") == say("Load example", "Cargar ejemplo"), "piano roll example button");
    require(buttonText(roll, "Piano roll rows shown") == say("All", "Todas"), "piano roll rows button");
    require(buttonText(roll, "Piano roll edit actions") == say("Edit", "Editar")
                && buttonText(roll, "Open piano roll processing settings") == say("Edit...", "Editar...")
                && buttonText(roll, "Undo piano roll edit") == say("Undo", "Deshacer")
                && buttonText(roll, "Redo piano roll edit") == say("Redo", "Rehacer"),
            "piano roll Edit, tool, Undo and Redo buttons");

    require(choiceText(*tools, 1) == say("Strum", "Rasgueo") && choiceText(*tools, 9) == say("Reverse", "Invertir en el tiempo")
                && choiceText(*tools, 23) == say("Stretch", "Estirar"), "piano roll tool names");
    require(choiceText(*tools, 24) == "Bass line", "a tool with no translation stays as it is");
    require(tools->getSelectedId() == 5 && tools->getText() == say("Chord stamp", "Sello de acordes"),
            "the chosen tool stays chosen and reads in the current language");
    require(choiceText(*scale, 8) == say("Minor pentatonic", "Pentatónica menor") && choiceText(*scale, 9) == "Blues"
                && choiceText(*scale, 10) == say("Chromatic", "Cromática"), "piano roll scale names");
    require(scale->getSelectedId() == 3 && scale->getText() == say("Harmonic minor", "Menor armónica"),
            "the chosen scale stays chosen and reads in the current language");
    require(choiceText(*snap, 9) == say("Off", "Desactivado") && choiceText(*snap, 1) == "1/16" && snap->getSelectedId() == 1,
            "piano roll snap choices");

    // The Chord stamp panel is open: its labels and buttons change with the tool, and follow the language too.
    require(hasLabel(roll, say("Chord", "Acorde")) && hasLabel(roll, say("Inversion", "Inversión")), "tool panel labels");
    // A parameter label with an id follows the language (the toolbar's own Velocity label is hidden for this check);
    // one without an id reads as written.
    {
        int velocityLabels = 0;
        for (auto* child : roll.getChildren())
            if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->isVisible() && label->getText() == say("Velocity", "Velocidad"))
                ++velocityLabels;
        require(velocityLabels == 2, "the Chord stamp panel's Velocity parameter label, beside the toolbar's");
        require(hasLabel(roll, "Length (ticks)"), "a parameter label with no translation stays as it is");
    }
    require(buttonText(roll, "Apply piano roll processing") == say("Apply", "Aplicar")
                && buttonText(roll, "Cancel piano roll processing") == say("Cancel", "Cancelar")
                && buttonText(roll, "Preview chord stamp") == say("Preview", "Escuchar")
                && buttonText(roll, "Use Song chord for stamp") == say("Use Song chord", "Usar acorde de la canción"),
            "tool panel buttons");

    const auto menu = roll.buildEditMenu();
    require(lists(menu, say("Copy", "Copiar")) && lists(menu, say("Step recording", "Grabación por pasos"))
                && lists(menu, say("Groove Pool", "Reserva de grooves")) && lists(menu, say("Ghost notes", "Notas fantasma"))
                && lists(menu, say("Off", "Desactivado")) && lists(menu, say("Used notes", "Notas usadas")),
            "Edit menu items and submenus");
    require(lists(menu, say("Pitch Bend", "Rueda de tono")) && lists(menu, say("MPE slide", "Deslizamiento MPE"))
                && lists(menu, say("Freehand", "A mano alzada")) && lists(menu, say("Key pressure", "Presión por tecla")),
            "lane names in the Edit menu");
    require(lists(menu, say("MIDI Channel", "Canal MIDI") + " 16"), "a menu item built from a translated wording and a number");
    require(itemText(menu, 10) == say("Transpose up a scale step (C Harmonic minor)", "Subir un grado (C Menor armónica)"),
            "a menu item built from a translated wording and the chosen scale");
    require(lists(menu, say("Articulation", "Articulación")) && lists(menu, say("None", "Ninguna"))
                && lists(menu, say("Edit list...", "Editar lista...")), "the Articulation submenu");
    require(lists(menu, say("Staccato (key 24)", "Staccato (tecla 24)")), "an articulation keeps the name the user gave it");
    require(lists(menu, say("Swell (pressure rises)", "Crescendo (sube la presión)"))
                && lists(menu, say("Darken (slide falls)", "Oscurecer (baja el deslizamiento)")), "the ready-made MPE shapes");
    require(lists(menu, "Load groove from file..."), "menu items with no translation stay as they are");
    require(alien::PianoRollEditor::noteLaneName(alien::PianoRollEditor::NoteLane::velocity) == say("Velocity", "Velocidad"),
            "the velocity lane name");
}

// The toolbar row at one editor width: in order, apart, inside the editor and clear of the title. `whole` asks for
// every label and button to be as wide as its text; otherwise a label may be narrowed, but never past the point
// where its text would be cut.
static void toolbarFits(alien::PianoRollEditor& roll, int width, bool whole, const char* message) {
    roll.setSize(width, 520);
    const juce::Font titleFont(juce::FontOptions(15.0f, juce::Font::bold));
    const auto textWidth = [](const juce::Font& font, const juce::String& text) { return juce::GlyphArrangement::getStringWidth(font, text); };
    std::vector<juce::Component*> row;
    for (const char* name : {"Piano roll edit actions", "Piano roll grid snap", "Selected note velocity", "Selected note probability",
                             "Clear piano roll notes", "Load example piano roll melody", "Piano roll processing tool",
                             "Open piano roll processing settings", "Undo piano roll edit", "Redo piano roll edit"}) {
        auto* control = named(roll, name);
        require(control != nullptr && control->isVisible(), "a toolbar control is found by name");
        row.push_back(control);
        if (auto* button = dynamic_cast<juce::TextButton*>(control)) {
            const float needed = textWidth(roll.getLookAndFeel().getTextButtonFont(*button, button->getHeight()), button->getButtonText());
            require(static_cast<float>(button->getWidth()) >= (whole ? needed + 8.0f : needed * 0.6f), message);
        }
    }
    int labels = 0;
    for (auto* child : roll.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->isVisible() && label->getY() == 8) {
            ++labels;
            row.push_back(label);
            const float needed = textWidth(label->getFont(), label->getText());
            const float room = static_cast<float>(label->getWidth() - label->getBorderSize().getLeftAndRight());
            require(room >= needed * (whole ? 1.0f : label->getMinimumHorizontalScale()), message);
        }
    require(labels == 3, "the toolbar has its Snap, Velocity and Chance labels");
    std::sort(row.begin(), row.end(), [](const juce::Component* a, const juce::Component* b) { return a->getX() < b->getX(); });
    const float titleEnd = 12.0f + textWidth(titleFont, alien::locale::tr(Id::viewPianoRoll).toUpperCase());
    require(static_cast<float>(row.front()->getX()) >= titleEnd && row.front()->getName() == "Piano roll edit actions", message);
    for (std::size_t i = 0; i < row.size(); ++i) {
        require(row[i]->getWidth() > 0 && row[i]->getRight() <= width, message);
        if (i + 1 < row.size()) require(row[i]->getRight() <= row[i + 1]->getX(), message);
    }
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;

    require(alien::locale::languageId(alien::locale::Language::english) == "en", "english language id is en");
    require(alien::locale::languageId(alien::locale::Language::spanish) == "es", "spanish language id is es");
    require(alien::locale::languageFromId("es") == alien::locale::Language::spanish, "es maps to spanish");
    require(alien::locale::languageFromId("nope") == alien::locale::Language::english, "unknown language falls back to english");

    alien::locale::setLanguage(alien::locale::Language::english);
    require(alien::locale::tr(alien::locale::Id::menuFile) == "File", "english File menu");
    require(alien::locale::tr(alien::locale::Id::newProject) == "New project", "english New project");
    require(alien::keys::actionLabel(alien::keys::Action::save) == "Save", "english save action label");

    alien::locale::setLanguage(alien::locale::Language::spanish);
    require(alien::locale::tr(alien::locale::Id::menuFile) == juce::String::fromUTF8("Archivo"), "spanish File menu");
    require(alien::locale::tr(alien::locale::Id::menuEdit) == juce::String::fromUTF8("Edición"), "spanish Edit menu");
    require(alien::locale::tr(alien::locale::Id::newProject) == "Nuevo proyecto", "spanish New project");
    require(alien::locale::tr(alien::locale::Id::appearanceLanguage) == "Idioma", "spanish Language label");
    require(alien::keys::actionLabel(alien::keys::Action::save) == "Guardar", "spanish save action label");
    require(alien::keys::actionLabel(alien::keys::Action::undo) == "Deshacer", "spanish undo action label");

    {
        alien::ApplicationToolbar toolbar;
        require(toolbar.getMenuBarNames() == juce::StringArray{
                    juce::String::fromUTF8("Archivo"), juce::String::fromUTF8("Edición"), "Vista",
                    "Transporte", "Opciones", "Ayuda", "Herramientas"},
                "spanish menu bar names");
        const auto fileMenu = toolbar.getMenuForIndex(0, {});
        bool found = false;
        for (juce::PopupMenu::MenuItemIterator it(fileMenu, false); it.next();) {
            if (it.getItem().itemID == alien::ApplicationToolbar::newProject) {
                found = it.getItem().text == "Nuevo proyecto";
                break;
            }
        }
        require(found, "spanish File > New project label");
    }

    const auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("alien-locale-tests");
    dir.deleteRecursively();
    dir.createDirectory();
    alien::prefs::Appearance appearance;
    appearance.language = alien::locale::Language::spanish;
    appearance.theme = alien::prefs::ThemeId::light;
    appearance.scale = 1.25f;
    const auto path = dir.getChildFile("Appearance.json");
    require(alien::prefs::saveAppearance(appearance, path), "appearance with language writes");
    bool ok = false;
    const auto loaded = alien::prefs::loadAppearance(path, &ok);
    require(ok && loaded.language == alien::locale::Language::spanish && loaded.theme == alien::prefs::ThemeId::light
                && loaded.scale == 1.25f,
            "appearance round-trips language with theme and scale");

    path.replaceWithText("{\"format\":\"AlienStudioAppearance\",\"version\":1,\"theme\":\"graphite\",\"scale\":1}");
    const auto legacy = alien::prefs::loadAppearance(path, &ok);
    require(ok && legacy.language == alien::locale::Language::english, "missing language key defaults to english");

    path.replaceWithText("{\"format\":\"AlienStudioAppearance\",\"version\":1,\"theme\":\"graphite\",\"scale\":1,\"language\":\"xx\"}");
    const auto unknown = alien::prefs::loadAppearance(path, &ok);
    require(ok && unknown.language == alien::locale::Language::english, "unknown language key defaults to english");

    {
        alien::locale::setLanguage(alien::locale::Language::english);
        alien::prefs::Appearance englishAppearance;
        alien::AppearancePanel panel(englishAppearance, alien::keys::Keymap::stock());
        require(panel.languageBox().getNumItems() == 2, "AppearancePanel lists English and Español");
        require(panel.themeBox().getNumItems() == static_cast<int>(alien::prefs::builtinThemes.size()) + 1, "AppearancePanel still lists themes plus custom skin");
    }

    // Every catalogue id must resolve in both languages (Spanish may fall back to English).
    for (int i = 0; i < static_cast<int>(alien::locale::Id::count); ++i) {
        const auto id = static_cast<alien::locale::Id>(i);
        alien::locale::setLanguage(alien::locale::Language::english);
        require(alien::locale::tr(id).isNotEmpty(), "english catalogue has no empty string");
        alien::locale::setLanguage(alien::locale::Language::spanish);
        require(alien::locale::tr(id).isNotEmpty(), "spanish catalogue has no empty string");
    }

    // Every wording the removed text-matching table held has an id, the same English and the same Spanish.
    for (const auto& phrase : formerPhrases) {
        require(phrase.es[0] != '\0' && alien::locale::spanish(phrase.id) != nullptr, "a former table entry has Spanish text");
        alien::locale::setLanguage(alien::locale::Language::english);
        require(alien::locale::tr(phrase.id) == utf8(phrase.en), "a former table entry reads the same in English");
        alien::locale::setLanguage(alien::locale::Language::spanish);
        require(alien::locale::tr(phrase.id) == utf8(phrase.es), "a former table entry reads the same in Spanish");
    }
    require(std::size(formerPhrases) == 141, "all 141 former table entries are checked");
    // UISCALE-11: every Piano Roll id, old and new, and the three shared ids its toolbar shows, has Spanish text of its own.
    for (int i = static_cast<int>(Id::rollSnap); i < static_cast<int>(Id::count); ++i) {
        const char* es = alien::locale::spanish(static_cast<Id>(i));
        require(es != nullptr && es[0] != '\0', "every Piano Roll id has Spanish text");
    }
    // UISCALE-14: the shortcut list's refusal and its notes about a shared chord are ids with Spanish text.
    for (const Id id : {Id::appearanceStatusLostKey, Id::appearanceStatusReservedKey, Id::appearanceStatusSharedSong,
                        Id::appearanceStatusSharedElsewhere, Id::appearanceRowSharedSong, Id::appearanceRowSharedElsewhere}) {
        alien::locale::setLanguage(alien::locale::Language::english);
        const auto english = alien::locale::tr(id);
        alien::locale::setLanguage(alien::locale::Language::spanish);
        require(alien::locale::spanish(id) != nullptr && alien::locale::tr(id) != english, "a shortcut-list wording has Spanish text of its own");
    }
    {
        alien::locale::setLanguage(alien::locale::Language::spanish);
        auto map = alien::keys::Keymap::stock();
        const auto refused = map.tryRebind(0, juce::KeyPress(juce::KeyPress::escapeKey));
        require(!refused.ok && refused.message == alien::locale::tr(Id::appearanceStatusReservedKey)
                && map.tryRebind(-1, juce::KeyPress('Q')).message == alien::locale::tr(Id::appearanceStatusSelectShortcut),
                "the keymap's own refusals come from the catalogue, in the language that is set");
        alien::locale::setLanguage(alien::locale::Language::english);
        require(map.tryRebind(0, juce::KeyPress(juce::KeyPress::escapeKey)).message == "Escape and Return stay with dialogs.",
                "and read as before in English");
    }
    for (const Id id : {Id::undo, Id::redo, Id::viewPianoRoll})
        require(alien::locale::spanish(id) != nullptr, "the shared ids the Piano Roll toolbar shows have Spanish text");
    require(static_cast<int>(Id::mixNoVca) - static_cast<int>(Id::rollSnap) == 141 + 16, "the 141 former wordings and the 16 added for the leftovers");
    for (int i = static_cast<int>(Id::mixNoVca); i < static_cast<int>(Id::count); ++i)   // T1-11: every Mixer wording has both languages
        require(alien::locale::english(static_cast<Id>(i))[0] != 0 && alien::locale::spanish(static_cast<Id>(i)) != nullptr, "a Mixer wording is missing a language");
    alien::locale::setLanguage(alien::locale::Language::spanish);
    require(alien::locale::tr(Id::rollArticulation) == utf8("Articulación") && alien::locale::tr(Id::rollEdit) == "Editar"
                && alien::locale::tr(Id::rollVelocityPercent) == "Velocidad (%)", "the added wordings read in Spanish");
    // An id with no Spanish text reads in English; an id outside the catalogue reads as nothing in either language.
    require(alien::locale::spanish(alien::locale::Id::count) == nullptr && alien::locale::tr(alien::locale::Id::count).isEmpty(),
            "an id with no text falls back to English, which is empty past the end of the catalogue");
    alien::locale::setLanguage(alien::locale::Language::english);
    require(alien::locale::tr(alien::locale::Id::rollHighToLow) == "High to low", "back in English after Spanish");

    {   // A Piano Roll built in Spanish, switched to English and back, with a tool panel open and choices made.
        alien::locale::setLanguage(alien::locale::Language::spanish);
        alien::PianoRollEditor roll;
        roll.setSize(900, 520);
        roll.setArticulations({{"Staccato", 24}}, true);
        auto* tools = dynamic_cast<juce::ComboBox*>(named(roll, "Piano roll processing tool"));
        auto* scale = dynamic_cast<juce::ComboBox*>(named(roll, "Scale type"));
        auto* open = dynamic_cast<juce::TextButton*>(named(roll, "Open piano roll processing settings"));
        require(tools != nullptr && scale != nullptr && open != nullptr && open->onClick != nullptr, "piano roll controls are found by name");
        scale->setSelectedId(3, juce::sendNotificationSync);
        tools->setSelectedId(5, juce::dontSendNotification);
        open->onClick();
        pianoRollShows(roll, true);
        alien::locale::setLanguage(alien::locale::Language::english);
        roll.applyLanguage();
        pianoRollShows(roll, false);
        alien::locale::setLanguage(alien::locale::Language::spanish);
        roll.applyLanguage();
        pianoRollShows(roll, true);

        // The toolbar: whole at the default window's width, and still in order, apart and uncut at the smallest window's.
        toolbarFits(roll, 1280, true, "the Spanish toolbar fits the default window with every word whole");
        toolbarFits(roll, 960, false, "the Spanish toolbar stays in order and uncut in the smallest window");
        alien::locale::setLanguage(alien::locale::Language::english);
        roll.applyLanguage();
        toolbarFits(roll, 1280, true, "the English toolbar fits the default window with every word whole");
        toolbarFits(roll, 960, true, "the English toolbar fits the smallest window with every word whole");
        toolbarFits(roll, 768, false, "the English toolbar stays in order and uncut at 125% of the smallest window");
    }

    // INST-08 item H: the English shown for a factory sound is the name it is stored under.
    alien::locale::setLanguage(alien::locale::Language::english);
    for (int i = 0; i < alien::presetCount; ++i)
        require(alien::preset_names::synthName(i) == alien::presetNames[static_cast<std::size_t>(i)], "every synth sound keeps its English name");
    const auto& chains = alien::midifx_presets::factoryPresets();
    require(chains.size() == alien::preset_names::midiFx.size(), "every built-in MIDI chain has a wording");
    for (int i = 0; i < static_cast<int>(chains.size()); ++i)
        require(alien::preset_names::midiFxName(i) == chains[static_cast<std::size_t>(i)].name, "and keeps its English name");
    alien::locale::setLanguage(alien::locale::Language::spanish);
    require(alien::preset_names::synthName(9) == juce::String::fromUTF8("\xc3\x93rgano")
                && alien::preset_names::midiFxName(0) == juce::String::fromUTF8("Tr\xc3\xad" "ada mayor"),
            "and has a Spanish one");

    alien::locale::setLanguage(alien::locale::Language::english);
    dir.deleteRecursively();
    std::cout << "LocalisationTests passed\n";
    return 0;
}
