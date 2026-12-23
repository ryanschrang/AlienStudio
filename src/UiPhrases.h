#pragma once
// Panel text translated by its English wording, for panels too wordy for an Id each (the Piano Roll first). Text that
// is not listed stays as it is. retranslate() also takes a Spanish wording back, so a panel can be relabelled in
// place when the language changes. Message thread only.
#include "UiLocale.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace alien::locale {

struct Phrase { const char* en; const char* es; };

inline constexpr Phrase phrases[] = {
    // Toolbar and processing panel
    {"Snap", "Ajuste"}, {"Off", "Desactivado"}, {"Velocity", "Velocidad"}, {"Chance", "Probabilidad"},
    {"Clear", "Borrar"}, {"Load example", "Cargar ejemplo"}, {"High to low", "De agudo a grave"},
    {"Chord", "Acorde"}, {"Use Song chord", "Usar acorde de la canción"}, {"Preview", "Escuchar"},
    {"Root", "Tónica"}, {"Scale", "Escala"}, {"Highlight scale", "Resaltar escala"},
    {"Snap note pitches", "Ajustar alturas"}, {"Snap to Song chords", "Ajustar a los acordes"},
    {"Follow project scale", "Seguir la escala del proyecto"}, {"Use as project scale", "Usar como escala del proyecto"},
    {"Apply", "Aplicar"}, {"Cancel", "Cancelar"}, {"Done", "Listo"}, {"Song chords", "Acordes de la canción"},
    {"Scale steps", "Grados de la escala"}, {"Project scale", "Escala del proyecto"}, {"All", "Todas"},
    {"Used", "Usadas"}, {"Random seed", "Semilla aleatoria"}, {"Inversion", "Inversión"},
    {"Tonic octave", "Octava de la tónica"}, {"Pitch (MIDI)", "Altura (MIDI)"},
    // Tools
    {"Strum", "Rasgueo"}, {"Chop", "Trocear"}, {"Randomize", "Aleatorizar"}, {"Quantize", "Cuantizar"},
    {"Chord stamp", "Sello de acordes"}, {"Invert up", "Invertir hacia arriba"}, {"Invert down", "Invertir hacia abajo"},
    {"Reverse", "Invertir en el tiempo"}, {"Arpeggiate", "Arpegiar"}, {"Chord progression", "Progresión de acordes"},
    {"Euclidean rhythm", "Ritmo euclídeo"}, {"Seed melody", "Melodía con semilla"}, {"Legato", "Ligado"},
    {"Flam", "Redoble corto"}, {"Recombine", "Recombinar"}, {"Shape melody", "Dar forma a la melodía"},
    {"Connect", "Conectar"}, {"Time warp", "Deformar el tiempo"}, {"Velocity ramp", "Rampa de velocidad"},
    {"Pitch mirror", "Espejo de alturas"}, {"Double", "Duplicar voces"}, {"Stretch", "Estirar"},
    // Choices
    {"Major", "Mayor"}, {"Minor", "Menor"}, {"Diminished", "Disminuido"}, {"Augmented", "Aumentado"},
    {"Suspended 2", "Suspendido 2"}, {"Suspended 4", "Suspendido 4"}, {"Dominant 7", "Dominante 7"},
    {"Major 7", "Mayor 7"}, {"Minor 7", "Menor 7"}, {"Natural minor", "Menor natural"},
    {"Harmonic minor", "Menor armónica"}, {"Melodic minor", "Menor melódica"}, {"Dorian", "Dórico"},
    {"Mixolydian", "Mixolidio"}, {"Major pentatonic", "Pentatónica mayor"}, {"Minor pentatonic", "Pentatónica menor"},
    {"Chromatic", "Cromática"}, {"Shuffle pitches", "Barajar alturas"}, {"Rotate pitches", "Rotar alturas"},
    {"Shuffle velocities", "Barajar velocidades"}, {"Rise", "Subida"}, {"Fall", "Bajada"}, {"Arch", "Arco"},
    {"Valley", "Valle"}, {"Wave", "Onda"}, {"Any pitch", "Cualquier altura"},
    {"Song chord tones", "Notas del acorde"}, {"MIDI pitch", "Altura MIDI"},
    {"Snap to project scale", "Ajustar a la escala"}, {"Scale degree", "Grado de la escala"},
    // Edit menu
    {"Step recording", "Grabación por pasos"}, {"Select all", "Seleccionar todo"}, {"Copy", "Copiar"}, {"Paste", "Pegar"}, {"Duplicate", "Duplicar"},
    {"Transpose up a semitone", "Subir un semitono"}, {"Transpose down a semitone", "Bajar un semitono"},
    {"Transpose up an octave", "Subir una octava"}, {"Transpose down an octave", "Bajar una octava"},
    {"Transpose up a scale step", "Subir un grado"}, {"Transpose down a scale step", "Bajar un grado"},
    {"Split selected notes at cursor", "Dividir las notas en el cursor"}, {"Toggle slide notes", "Alternar notas deslizantes"},
    {"Track default", "El de la pista"}, {"MIDI Channel", "Canal MIDI"}, {"Note colour and MIDI channel", "Color y canal MIDI"},
    {"Reset velocity deviation", "Restablecer desviación de velocidad"}, {"Extract groove from clip", "Extraer groove del clip"},
    {"Extract groove from audio to Groove Pool", "Extraer groove del audio a la reserva"},
    {"Edit live groove...", "Editar groove en directo..."}, {"Bake the live groove into the notes", "Fijar el groove en las notas"},
    {"Remove the live groove", "Quitar el groove en directo"}, {"Clear groove pool", "Vaciar la reserva de grooves"},
    {"Groove Pool", "Reserva de grooves"}, {"Clear MPE expression", "Borrar expresión MPE"},
    {"MPE expression", "Expresión MPE"}, {"Lane below the notes", "Carril bajo las notas"}, {"Add lane", "Añadir carril"}, {"Draw controllers", "Dibujar controladores"}, {"Freehand", "A mano alzada"}, {"Steps on the grid", "Pasos en la rejilla"}, {"Line, click to click", "Línea, de clic a clic"}, {"Remove this lane", "Quitar este carril"},
    {"Capture MIDI (what you just played)", "Capturar MIDI (lo que acaba de tocar)"},
    {"Import MIDI clip...", "Importar clip MIDI..."}, {"Import from Starter Pack", "Importar del paquete inicial"},
    {"Import MusicXML clip...", "Importar clip MusicXML..."}, {"Export MIDI clip...", "Exportar clip MIDI..."},
    {"Export MusicXML clip...", "Exportar clip MusicXML..."}, {"C notes only", "Solo las notas Do"},
    {"All notes", "Todas las notas"}, {"Keyboard labels", "Nombres del teclado"}, {"Used notes", "Notas usadas"},
    {"Scale notes", "Notas de la escala"}, {"Show rows", "Mostrar filas"},
    {"Other clips in this scene", "Otros clips de esta escena"},
    {"This track's clips in other scenes", "Clips de esta pista en otras escenas"},
    {"Edit them with this clip", "Editarlos con este clip"}, {"Ghost notes", "Notas fantasma"},
    // Lanes
    {"CC 1 Modulation", "CC 1 Modulación"}, {"CC 7 Volume", "CC 7 Volumen"}, {"CC 11 Expression", "CC 11 Expresión"},
    {"CC 64 Sustain", "CC 64 Pedal de sustain"}, {"Pitch Bend", "Rueda de tono"},
    {"Channel Pressure", "Presión de canal"}, {"Key pressure", "Presión por tecla"}, {"Program Change", "Cambio de programa"},
    {"MPE pressure", "Presión MPE"}, {"MPE pitch bend", "Tono MPE"}, {"MPE slide", "Deslizamiento MPE"},
};

// The listed wording in the current language; anything not listed comes back unchanged.
inline juce::String retranslate(const juce::String& text) {
    if (text.isEmpty()) return text;
    for (const auto& p : phrases) {
        const auto en = juce::String::fromUTF8(p.en), es = juce::String::fromUTF8(p.es);
        if (text == en || text == es) return language() == Language::spanish ? es : en;
    }
    return text;
}

// Relabels the buttons, labels and drop-down choices under `parent` in the current language.
inline void retranslateChildren(juce::Component& parent) {
    for (auto* child : parent.getChildren()) {
        if (auto* box = dynamic_cast<juce::ComboBox*>(child)) {
            for (int i = 0; i < box->getNumItems(); ++i)
                box->changeItemText(box->getItemId(i), retranslate(box->getItemText(i)));
            if (const int chosen = box->getSelectedId(); chosen != 0) {
                box->setSelectedId(0, juce::dontSendNotification);
                box->setSelectedId(chosen, juce::dontSendNotification);
            }
            continue;
        }
        if (auto* button = dynamic_cast<juce::Button*>(child)) button->setButtonText(retranslate(button->getButtonText()));
        else if (auto* label = dynamic_cast<juce::Label*>(child))
            label->setText(retranslate(label->getText()), juce::dontSendNotification);
        retranslateChildren(*child);
    }
}

// A popup menu's items and submenus, in the current language.
inline void retranslateMenu(juce::PopupMenu& menu) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();) {
        auto& item = it.getItem();
        item.text = retranslate(item.text);
        if (item.subMenu != nullptr) retranslateMenu(*item.subMenu);
    }
}

} // namespace alien::locale
