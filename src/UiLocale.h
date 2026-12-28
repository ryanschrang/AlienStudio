#pragma once
#include <juce_core/juce_core.h>
#include <array>

// User-facing UI strings for a small, growing catalogue. Message thread only.
// English is the source; other languages fall back to English for missing keys.
// Language is stored with Appearance prefs (machine-local), not in the project.
// File is UiLocale.h (not Locale.h) so Windows include paths cannot shadow CRT <locale.h>.
namespace alien::locale {

enum class Language {
    english,
    spanish
};

struct LanguageOption {
    Language id;
    const char* key;
    const char* nativeLabel; // shown in the language list itself
};

inline constexpr std::array<LanguageOption, 2> languages{{
    {Language::english, "en", "English"},
    {Language::spanish, "es", "Español"}
}};

inline juce::String languageId(Language language) {
    for (const auto& option : languages)
        if (option.id == language) return option.key;
    return "en";
}

inline Language languageFromId(const juce::String& id) {
    for (const auto& option : languages)
        if (id == option.key) return option.id;
    return Language::english;
}

inline juce::String languageLabel(Language language) {
    for (const auto& option : languages)
        if (option.id == language) return juce::String::fromUTF8(option.nativeLabel);
    return "English";
}

enum class Id {
    // Menu bar
    menuFile,
    menuEdit,
    menuView,
    menuTransport,
    menuOptions,
    menuHelp,
    menuTools,

    // File menu
    newProject,
    newFromTemplate,
    emptySession,
    saveAsTemplate,
    saveAsDefaultTemplate,
    clearDefaultTemplate,
    openProject,
    openRecent,
    clearRecentProjects,
    openPluginsOff,
    importTracks,
    importForeignProject,
    exportForeignProject,
    loadOffPlugins,
    save,
    saveAs,
    savePortable,
    publishSharedSnapshot,
    openSharedSnapshot,
    keepVersionHistory,
    openPreviousVersion,
    backupFolder,
    chooseBackupFolder,
    backUpNow,
    openBackupFolder,
    stopBackups,
    exportSong,
    exportLoop,
    exportMidi,
    separateAudioStems,
    addStemsFromFolder,
    exitApp,

    // Edit
    undo,
    redo,
    undoNamed,
    redoNamed,

    // View
    viewSteps,
    viewPianoRoll,
    viewSession,
    viewMixer,
    viewDrums,
    viewSong,
    viewAudioLab,
    viewPlugins,
    viewChannelRack,
    factoryPresetBrowser,
    localSampleBrowser,
    pluginBrowser,
    devicesMidiInput,
    showOnScreenKeyboard,
    detachCurrentView,
    showDetachedView,
    dockCurrentView,
    dockAllViews,
    saveWindowLayout,
    resetWindowLayout,

    // Transport
    startPlayback,
    stopPlayback,
    record,
    stopRecording,
    metronome,
    songMode,
    recordingOptions,

    // Options / Help / Tools
    audioSettings,
    midiInputControllerSettings,
    oscRemoteSettings,
    pluginInstrumentsFx,
    recoverRecordedTakes,
    themeShortcutsScaling,
    commandPalette,
    userManual,
    whatsNew,
    aboutAlienStudio,
    scriptConsole,
    djModule,

    // OSC settings panel (PARITY-19)
    oscSettingsTitle,
    oscEnableListen,
    oscListenPort,
    oscEnableFeedback,
    oscFeedbackHost,
    oscFeedbackPort,
    oscApply,
    oscEnableClockFollow,
    oscClockHint,
    oscAddressMap,
    oscAddressMapHint,
    oscBadMapping,
    oscSecurityHint,
    oscBadListenPort,
    oscBadFeedbackPort,
    oscBadHost,
    oscSamePortWarning,
    oscSaveFailed,
    oscSaved,

    // Toolbar chrome
    toolbarAudioSettings,
    toolbarMidi,
    tooltipAudioSettings,
    tooltipMidiSettings,
    tooltipShowPiano,
    tooltipHidePiano,
    tooltipDetachView,
    tooltipFocusDetachedView,
    openAudioSettingsName,
    openMidiSettingsName,
    showHidePianoName,
    detachWorkspaceName,

    // Appearance panel
    appearanceTitle,
    appearanceLanguage,
    appearanceTheme,
    appearanceCustomSkin,
    appearanceOpenSkin,
    appearanceSaveSkin,
    appearanceDisplayScaling,
    appearanceShortcutsHeading,
    appearanceSetShortcut,
    appearanceClear,
    appearanceWheel,
    appearanceEditorTabs,
    appearanceStationFaces,

    // Words on the synth editor's Field Station pages
    synthHowItRings,
    synthStrike,
    synthTones,
    synthAtMiddleC,
    synthLater,

    // Words on the wavetable page, Tractor Beam
    beamDrag,
    beamFrame,
    beamFrameOf,
    beamBetween,
    beamSame,
    beamNoSweep,
    beamSweepTo,
    beamSweepEnd,
    beamSweepTime,
    beamDrawing,
    beamDrawHint,
    beamBuiltIn,
    beamOwnOne,
    beamOwn,
    appearanceResetShortcuts,
    appearanceNoteColours,
    appearanceDefaultNoteColours,
    appearanceStatusSaved,
    appearanceStatusFallback,
    appearanceStatusThemeUpdated,
    appearanceStatusScaleSet,
    appearanceStatusShortcutsReset,
    appearanceStatusSelectShortcut,
    appearanceStatusCapture,
    appearanceStatusUnchanged,
    appearanceStatusNoShortcut,
    appearanceStatusNowBound,
    appearanceStatusLostKey,
    appearanceStatusReservedKey,
    appearanceStatusSharedSong,
    appearanceStatusSharedElsewhere,
    appearanceRowSharedSong,
    appearanceRowSharedElsewhere,
    appearanceStatusSkinApplied,
    appearanceStatusSkinBad,
    appearanceStatusSkinSaved,
    appearanceStatusSkinWriteFailed,
    appearanceOpenSkinDialog,
    appearanceSaveSkinDialog,
    appearanceNone,

    // The two pages of a synth sound's Field Station window
    synthPageSound,
    synthPageVoice,
    synthPageSoundTip,
    synthPageVoiceTip,

    // Crop Circle, the operator FM page
    fmHeard,
    fmBends,
    fmRange,
    fmLevelHeard,
    fmLevelBends,
    fmCount,
    fmKeyHeard,
    fmKeyBends,
    fmKeyRings,

    // Words on a stock effect's Field Station window, and on Saucer Bay, the Filter's radar scope
    stationStockEffect,
    bayContact,
    bayOutput,
    bayFilter,
    bayReading,
    bayCutoff,
    bayResonance,
    bayMix,
    bayLevel,
    bayMode,
    baySlope,
    bayLowPass,
    bayHighPass,
    bayBandPass,
    bayNotch,
    bayPeak,
    bayRings,
    bayHeldAt,
    bayHint,
    bayScope,
    // Words on Saucer Bay's sky of orbits, the Chorus's face
    orbitOrbit,
    orbitFleet,
    orbitPair,
    orbitRate,
    orbitDepth,
    orbitSwing,
    orbitTwoCraft,
    orbitLeft,
    orbitRight,
    orbitClosest,
    orbitFarthest,
    orbitPitch,
    orbitCents,
    orbitDry,
    orbitVoices,
    orbitTrip,
    orbitHint,
    limiterDoor,
    limiterHeld,
    limiterGain,
    limiterCeiling,
    limiterRelease,
    limiterTruePeak,
    limiterTruePeakHint,
    limiterSampleNote,
    limiterTrueNote,
    limiterFoot,
    utilityUmbilicals,
    utilityMeters,
    utilityCraft,
    utilityLevelOut,
    utilityGain,
    utilityBalance,
    utilityWidth,
    utilityMono,
    utilityStereo,
    utilityFlipLeft,
    utilityFlipRight,
    utilityFoot,

    // Keymap action labels (window-level)
    actionNewProject,
    actionOpenProject,
    actionSave,
    actionSaveAs,
    actionUndo,
    actionRedo,
    actionAudioSettings,
    actionCommandPalette,
    actionOpenMenus,

    // Piano Roll: one id per wording (these were a table matched by English text until UISCALE-04)
    rollSnap, rollOff, rollVelocity, rollChance, rollClear, rollLoadExample, rollHighToLow, rollChord,
    rollUseSongChord, rollPreview, rollRoot, rollScale, rollHighlightScale, rollSnapNotePitches, rollSnapToSongChords,
    rollFollowProjectScale, rollUseAsProjectScale, rollApply, rollCancel, rollDone, rollSongChords, rollScaleSteps,
    rollProjectScale, rollAll, rollUsed, rollRandomSeed, rollInversion, rollTonicOctave, rollPitchMidi, rollStrum,
    rollChop, rollRandomize, rollQuantize, rollChordStamp, rollInvertUp, rollInvertDown, rollReverse, rollArpeggiate,
    rollChordProgression, rollEuclideanRhythm, rollSeedMelody, rollLegato, rollFlam, rollRecombine, rollShapeMelody,
    rollConnect, rollTimeWarp, rollVelocityRamp, rollPitchMirror, rollDouble, rollStretch, rollMajor, rollMinor,
    rollDiminished, rollAugmented, rollSuspended2, rollSuspended4, rollDominant7, rollMajor7, rollMinor7,
    rollNaturalMinor, rollHarmonicMinor, rollMelodicMinor, rollDorian, rollMixolydian, rollMajorPentatonic,
    rollMinorPentatonic, rollChromatic, rollShufflePitches, rollRotatePitches, rollShuffleVelocities, rollRise,
    rollFall, rollArch, rollValley, rollWave, rollAnyPitch, rollSongChordTones, rollMidiPitch, rollSnapToProjectScale,
    rollScaleDegree, rollStepRecording, rollSelectAll, rollCopy, rollPaste, rollDuplicate, rollTransposeUpASemitone,
    rollTransposeDownASemitone, rollTransposeUpAnOctave, rollTransposeDownAnOctave, rollTransposeUpAScaleStep,
    rollTransposeDownAScaleStep, rollSplitSelectedNotesAtCursor, rollToggleSlideNotes, rollTrackDefault,
    rollMidiChannel, rollNoteColourAndMidiChannel, rollResetVelocityDeviation, rollExtractGrooveFromClip,
    rollExtractGrooveFromAudioToGroovePool, rollEditLiveGroove, rollBakeTheLiveGrooveIntoTheNotes,
    rollRemoveTheLiveGroove, rollClearGroovePool, rollGroovePool, rollClearMpeExpression, rollMpeExpression,
    rollLaneBelowTheNotes, rollAddLane, rollDrawControllers, rollFreehand, rollStepsOnTheGrid, rollLineClickToClick,
    rollRemoveThisLane, rollCaptureMidi, rollImportMidiClip, rollImportFromStarterPack, rollImportMusicxmlClip,
    rollExportMidiClip, rollExportMusicxmlClip, rollCNotesOnly, rollAllNotes, rollKeyboardLabels, rollUsedNotes,
    rollScaleNotes, rollShowRows, rollOtherClipsInThisScene, rollThisTracksClipsInOtherScenes,
    rollEditThemWithThisClip, rollGhostNotes, rollCc1Modulation, rollCc7Volume, rollCc11Expression, rollCc64Sustain,
    rollPitchBend, rollChannelPressure, rollKeyPressure, rollProgramChange, rollMpePressure, rollMpePitchBend,
    rollMpeSlide,
    // UISCALE-11: the Piano Roll wordings that had no id
    rollEdit, rollEditTool, rollStepRec, rollArticulation, rollNone, rollEditList, rollKey,
    rollVelocityVariation, rollVelocityPercent,
    rollShapeSwell, rollShapeFade, rollShapeScoop, rollShapeFall, rollShapeBendUp, rollShapeBrighten, rollShapeDarken,

    // T1-11: the Mixer strips and panel
    mixNoVca, mixVcaTip, mixPresetTip, mixDrumKit, mixVolume, mixTrackVolumeTip,
    mixLoadTip, mixBalance, mixSplitLR, mixPanModeTip, mixBalanceTip, mixSplitLeftTip,
    mixSplitRightTip, mixWidth, mixWidthTip, mixPolarityTip, mixDelayTip, mixDelayUnitTip,
    mixMute, mixSolo, mixSends, mixOutput, mixOutputTip, mixCueTip,
    mixUnavailable, mixOutputUnavailable, mixCpuByPlugin, mixNoPlugin, mixCrossfadeTip, mixCrossfadeOff,
    mixSendTip, mixReturnDestination, mixReturnLetter, mixOff, mixPreFader, mixPostFader,
    mixSendPreTip, mixSendPostTip, mixSendLabel, mixPan, mixReturnBalanceTip, mixReturnMuteTip,
    mixReturnVolumeTip, mixReturnNameTip, mixBusOutputTip, mixBusNameTip, mixNameBalanceTip, mixNameMuteTip,
    mixNameSoloTip, mixNameVolumeTip, mixVcaMuteTip, mixVcaLevelTip, mixCueOutput, mixCueSelectorTip,
    mixDimTip, mixSoloMute, mixSoloDb, mixMonoKey, mixDimKey, mixMuteKey,
    mixMonoTip, mixDimKeyTip, mixMuteKeyTip, mixAltTip, mixAltSelectorTip, mixSpeakersB,
    mixTalkbackTip, mixTalkbackNoInput, mixTalkbackDimTip, mixTalkbackDimItem, mixMaster, mixMasterVolumeTip,
    mixMainOutput, mixOutOff, mixOutPair, mixCancelLearn, mixMidiLearn, mixClearMidi,
    mixCrossfader, mixCrossfaderTip, mixHelp, mixAddBus, mixAddBusTip, mixAddReturn,
    mixAddReturnTip, mixMapMidi, mixMapMidiTip, mixRouting, mixStrips, mixRoutingTip,
    mixShowSends, mixShowOutputs, mixSidechains, mixShowRouting, mixHelpSidechains, mixHelpSends,
    mixHelpOutputs, mixHelpStrips, mixRename, mixRemoveReturn, mixRenameReturn, mixRenameButton,
    mixCancel, mixDeleteBus, mixRenameBus,

    count
};

inline Language& activeLanguage() {
    static Language language = Language::english;
    return language;
}

inline void setLanguage(Language language) { activeLanguage() = language; }
inline Language language() { return activeLanguage(); }

// Panel wording that is too plentiful for a switch case each (the Piano Roll first): one row per id, in id order.
// english() and spanish() read it, so tr() is the only way to a wording and nothing is found by its displayed text.
struct Wording { Id id; const char* en; const char* es; };

inline constexpr Wording wordings[] = {
    // Toolbar and processing panel
    {Id::rollSnap, "Snap", "Ajuste"},
    {Id::rollOff, "Off", "Desactivado"},
    {Id::rollVelocity, "Velocity", "Velocidad"},
    {Id::rollChance, "Chance", "Probabilidad"},
    {Id::rollClear, "Clear", "Borrar"},
    {Id::rollLoadExample, "Load example", "Cargar ejemplo"},
    {Id::rollHighToLow, "High to low", "De agudo a grave"},
    {Id::rollChord, "Chord", "Acorde"},
    {Id::rollUseSongChord, "Use Song chord", "Usar acorde de la canción"},
    {Id::rollPreview, "Preview", "Escuchar"},
    {Id::rollRoot, "Root", "Tónica"},
    {Id::rollScale, "Scale", "Escala"},
    {Id::rollHighlightScale, "Highlight scale", "Resaltar escala"},
    {Id::rollSnapNotePitches, "Snap note pitches", "Ajustar alturas"},
    {Id::rollSnapToSongChords, "Snap to Song chords", "Ajustar a los acordes"},
    {Id::rollFollowProjectScale, "Follow project scale", "Seguir la escala del proyecto"},
    {Id::rollUseAsProjectScale, "Use as project scale", "Usar como escala del proyecto"},
    {Id::rollApply, "Apply", "Aplicar"},
    {Id::rollCancel, "Cancel", "Cancelar"},
    {Id::rollDone, "Done", "Listo"},
    {Id::rollSongChords, "Song chords", "Acordes de la canción"},
    {Id::rollScaleSteps, "Scale steps", "Grados de la escala"},
    {Id::rollProjectScale, "Project scale", "Escala del proyecto"},
    {Id::rollAll, "All", "Todas"},
    {Id::rollUsed, "Used", "Usadas"},
    {Id::rollRandomSeed, "Random seed", "Semilla aleatoria"},
    {Id::rollInversion, "Inversion", "Inversión"},
    {Id::rollTonicOctave, "Tonic octave", "Octava de la tónica"},
    {Id::rollPitchMidi, "Pitch (MIDI)", "Altura (MIDI)"},
    // Tools
    {Id::rollStrum, "Strum", "Rasgueo"},
    {Id::rollChop, "Chop", "Trocear"},
    {Id::rollRandomize, "Randomize", "Aleatorizar"},
    {Id::rollQuantize, "Quantize", "Cuantizar"},
    {Id::rollChordStamp, "Chord stamp", "Sello de acordes"},
    {Id::rollInvertUp, "Invert up", "Invertir hacia arriba"},
    {Id::rollInvertDown, "Invert down", "Invertir hacia abajo"},
    {Id::rollReverse, "Reverse", "Invertir en el tiempo"},
    {Id::rollArpeggiate, "Arpeggiate", "Arpegiar"},
    {Id::rollChordProgression, "Chord progression", "Progresión de acordes"},
    {Id::rollEuclideanRhythm, "Euclidean rhythm", "Ritmo euclídeo"},
    {Id::rollSeedMelody, "Seed melody", "Melodía con semilla"},
    {Id::rollLegato, "Legato", "Ligado"},
    {Id::rollFlam, "Flam", "Redoble corto"},
    {Id::rollRecombine, "Recombine", "Recombinar"},
    {Id::rollShapeMelody, "Shape melody", "Dar forma a la melodía"},
    {Id::rollConnect, "Connect", "Conectar"},
    {Id::rollTimeWarp, "Time warp", "Deformar el tiempo"},
    {Id::rollVelocityRamp, "Velocity ramp", "Rampa de velocidad"},
    {Id::rollPitchMirror, "Pitch mirror", "Espejo de alturas"},
    {Id::rollDouble, "Double", "Duplicar voces"},
    {Id::rollStretch, "Stretch", "Estirar"},
    // Choices
    {Id::rollMajor, "Major", "Mayor"},
    {Id::rollMinor, "Minor", "Menor"},
    {Id::rollDiminished, "Diminished", "Disminuido"},
    {Id::rollAugmented, "Augmented", "Aumentado"},
    {Id::rollSuspended2, "Suspended 2", "Suspendido 2"},
    {Id::rollSuspended4, "Suspended 4", "Suspendido 4"},
    {Id::rollDominant7, "Dominant 7", "Dominante 7"},
    {Id::rollMajor7, "Major 7", "Mayor 7"},
    {Id::rollMinor7, "Minor 7", "Menor 7"},
    {Id::rollNaturalMinor, "Natural minor", "Menor natural"},
    {Id::rollHarmonicMinor, "Harmonic minor", "Menor armónica"},
    {Id::rollMelodicMinor, "Melodic minor", "Menor melódica"},
    {Id::rollDorian, "Dorian", "Dórico"},
    {Id::rollMixolydian, "Mixolydian", "Mixolidio"},
    {Id::rollMajorPentatonic, "Major pentatonic", "Pentatónica mayor"},
    {Id::rollMinorPentatonic, "Minor pentatonic", "Pentatónica menor"},
    {Id::rollChromatic, "Chromatic", "Cromática"},
    {Id::rollShufflePitches, "Shuffle pitches", "Barajar alturas"},
    {Id::rollRotatePitches, "Rotate pitches", "Rotar alturas"},
    {Id::rollShuffleVelocities, "Shuffle velocities", "Barajar velocidades"},
    {Id::rollRise, "Rise", "Subida"},
    {Id::rollFall, "Fall", "Bajada"},
    {Id::rollArch, "Arch", "Arco"},
    {Id::rollValley, "Valley", "Valle"},
    {Id::rollWave, "Wave", "Onda"},
    {Id::rollAnyPitch, "Any pitch", "Cualquier altura"},
    {Id::rollSongChordTones, "Song chord tones", "Notas del acorde"},
    {Id::rollMidiPitch, "MIDI pitch", "Altura MIDI"},
    {Id::rollSnapToProjectScale, "Snap to project scale", "Ajustar a la escala"},
    {Id::rollScaleDegree, "Scale degree", "Grado de la escala"},
    // Edit menu
    {Id::rollStepRecording, "Step recording", "Grabación por pasos"},
    {Id::rollSelectAll, "Select all", "Seleccionar todo"},
    {Id::rollCopy, "Copy", "Copiar"},
    {Id::rollPaste, "Paste", "Pegar"},
    {Id::rollDuplicate, "Duplicate", "Duplicar"},
    {Id::rollTransposeUpASemitone, "Transpose up a semitone", "Subir un semitono"},
    {Id::rollTransposeDownASemitone, "Transpose down a semitone", "Bajar un semitono"},
    {Id::rollTransposeUpAnOctave, "Transpose up an octave", "Subir una octava"},
    {Id::rollTransposeDownAnOctave, "Transpose down an octave", "Bajar una octava"},
    {Id::rollTransposeUpAScaleStep, "Transpose up a scale step", "Subir un grado"},
    {Id::rollTransposeDownAScaleStep, "Transpose down a scale step", "Bajar un grado"},
    {Id::rollSplitSelectedNotesAtCursor, "Split selected notes at cursor", "Dividir las notas en el cursor"},
    {Id::rollToggleSlideNotes, "Toggle slide notes", "Alternar notas deslizantes"},
    {Id::rollTrackDefault, "Track default", "El de la pista"},
    {Id::rollMidiChannel, "MIDI Channel", "Canal MIDI"},
    {Id::rollNoteColourAndMidiChannel, "Note colour and MIDI channel", "Color y canal MIDI"},
    {Id::rollResetVelocityDeviation, "Reset velocity deviation", "Restablecer desviación de velocidad"},
    {Id::rollExtractGrooveFromClip, "Extract groove from clip", "Extraer groove del clip"},
    {Id::rollExtractGrooveFromAudioToGroovePool, "Extract groove from audio to Groove Pool", "Extraer groove del audio a la reserva"},
    {Id::rollEditLiveGroove, "Edit live groove...", "Editar groove en directo..."},
    {Id::rollBakeTheLiveGrooveIntoTheNotes, "Bake the live groove into the notes", "Fijar el groove en las notas"},
    {Id::rollRemoveTheLiveGroove, "Remove the live groove", "Quitar el groove en directo"},
    {Id::rollClearGroovePool, "Clear groove pool", "Vaciar la reserva de grooves"},
    {Id::rollGroovePool, "Groove Pool", "Reserva de grooves"},
    {Id::rollClearMpeExpression, "Clear MPE expression", "Borrar expresión MPE"},
    {Id::rollMpeExpression, "MPE expression", "Expresión MPE"},
    {Id::rollLaneBelowTheNotes, "Lane below the notes", "Carril bajo las notas"},
    {Id::rollAddLane, "Add lane", "Añadir carril"},
    {Id::rollDrawControllers, "Draw controllers", "Dibujar controladores"},
    {Id::rollFreehand, "Freehand", "A mano alzada"},
    {Id::rollStepsOnTheGrid, "Steps on the grid", "Pasos en la rejilla"},
    {Id::rollLineClickToClick, "Line, click to click", "Línea, de clic a clic"},
    {Id::rollRemoveThisLane, "Remove this lane", "Quitar este carril"},
    {Id::rollCaptureMidi, "Capture MIDI (what you just played)", "Capturar MIDI (lo que acaba de tocar)"},
    {Id::rollImportMidiClip, "Import MIDI clip...", "Importar clip MIDI..."},
    {Id::rollImportFromStarterPack, "Import from Starter Pack", "Importar del paquete inicial"},
    {Id::rollImportMusicxmlClip, "Import MusicXML clip...", "Importar clip MusicXML..."},
    {Id::rollExportMidiClip, "Export MIDI clip...", "Exportar clip MIDI..."},
    {Id::rollExportMusicxmlClip, "Export MusicXML clip...", "Exportar clip MusicXML..."},
    {Id::rollCNotesOnly, "C notes only", "Solo las notas Do"},
    {Id::rollAllNotes, "All notes", "Todas las notas"},
    {Id::rollKeyboardLabels, "Keyboard labels", "Nombres del teclado"},
    {Id::rollUsedNotes, "Used notes", "Notas usadas"},
    {Id::rollScaleNotes, "Scale notes", "Notas de la escala"},
    {Id::rollShowRows, "Show rows", "Mostrar filas"},
    {Id::rollOtherClipsInThisScene, "Other clips in this scene", "Otros clips de esta escena"},
    {Id::rollThisTracksClipsInOtherScenes, "This track's clips in other scenes", "Clips de esta pista en otras escenas"},
    {Id::rollEditThemWithThisClip, "Edit them with this clip", "Editarlos con este clip"},
    {Id::rollGhostNotes, "Ghost notes", "Notas fantasma"},
    // Lanes
    {Id::rollCc1Modulation, "CC 1 Modulation", "CC 1 Modulación"},
    {Id::rollCc7Volume, "CC 7 Volume", "CC 7 Volumen"},
    {Id::rollCc11Expression, "CC 11 Expression", "CC 11 Expresión"},
    {Id::rollCc64Sustain, "CC 64 Sustain", "CC 64 Pedal de sustain"},
    {Id::rollPitchBend, "Pitch Bend", "Rueda de tono"},
    {Id::rollChannelPressure, "Channel Pressure", "Presión de canal"},
    {Id::rollKeyPressure, "Key pressure", "Presión por tecla"},
    {Id::rollProgramChange, "Program Change", "Cambio de programa"},
    {Id::rollMpePressure, "MPE pressure", "Presión MPE"},
    {Id::rollMpePitchBend, "MPE pitch bend", "Tono MPE"},
    {Id::rollMpeSlide, "MPE slide", "Deslizamiento MPE"},
    {Id::rollEdit, "Edit", "Editar"},
    {Id::rollEditTool, "Edit...", "Editar..."},
    {Id::rollStepRec, "STEP REC", "POR PASOS"},
    {Id::rollArticulation, "Articulation", "Articulación"},
    {Id::rollNone, "None", "Ninguna"},
    {Id::rollEditList, "Edit list...", "Editar lista..."},
    {Id::rollKey, "key", "tecla"},
    {Id::rollVelocityVariation, "Velocity +/- %", "Velocidad +/- %"},
    {Id::rollVelocityPercent, "Velocity (%)", "Velocidad (%)"},
    {Id::rollShapeSwell, "Swell (pressure rises)", "Crescendo (sube la presión)"},
    {Id::rollShapeFade, "Fade (pressure falls)", "Desvanecer (baja la presión)"},
    {Id::rollShapeScoop, "Scoop up into the note", "Subir hasta la nota"},
    {Id::rollShapeFall, "Fall off the end", "Caída al final"},
    {Id::rollShapeBendUp, "Bend up a whole step", "Subir un tono entero"},
    {Id::rollShapeBrighten, "Brighten (slide rises)", "Aclarar (sube el deslizamiento)"},
    {Id::rollShapeDarken, "Darken (slide falls)", "Oscurecer (baja el deslizamiento)"},
    // T1-11: the Mixer
    {Id::mixNoVca, "No VCA", "Sin VCA"},
    {Id::mixVcaTip, "A VCA fader scales (and can mute) the faders of every track and bus assigned to it, keeping their balance", "Un fader VCA escala (y puede silenciar) los faders de las pistas y buses asignados, sin perder su equilibrio"},
    {Id::mixPresetTip, "Changes new notes on this track; held notes finish with their original sound", "Cambia las notas nuevas de la pista; las que suenan terminan con su sonido original"},
    {Id::mixDrumKit, "Drum kit", "Batería"},
    {Id::mixVolume, "VOLUME", "VOLUMEN"},
    {Id::mixTrackVolumeTip, "Track volume. Double-click to reset to 0 dB.", "Volumen de la pista. Doble clic para volver a 0 dB."},
    {Id::mixLoadTip, "CPU: how much of each audio block this track's plugins use (smoothed). The time is the delay they add; every track is held back to match the slowest.", "CPU: cuánto de cada bloque de audio usan los plugins de la pista (suavizado). El tiempo es el retardo que añaden; las demás pistas esperan a la más lenta."},
    {Id::mixBalance, "Balance", "Balance"},
    {Id::mixSplitLR, "Split L/R", "Separar I/D"},
    {Id::mixPanModeTip, "Switch between stereo balance and independent left and right panning. Balance automation applies in both modes.", "Cambia entre balance estéreo y paneo independiente izquierdo y derecho. La automatización de balance sirve en ambos modos."},
    {Id::mixBalanceTip, "Stereo balance. Double-click to centre.", "Balance estéreo. Doble clic para centrar."},
    {Id::mixSplitLeftTip, "Pan the left input channel. Double-click to reset to hard left.", "Panea el canal de entrada izquierdo. Doble clic para volver al extremo izquierdo."},
    {Id::mixSplitRightTip, "Pan the right input channel. Double-click to reset to hard right.", "Panea el canal de entrada derecho. Doble clic para volver al extremo derecho."},
    {Id::mixWidth, "WIDTH", "ANCHURA"},
    {Id::mixWidthTip, "Stereo width. 0% sums to mono, 100% restores the original width. Double-click to reset.", "Anchura estéreo. 0% suma a mono, 100% deja la anchura original. Doble clic para restablecer."},
    {Id::mixPolarityTip, "Invert polarity on both channels.", "Invierte la polaridad de ambos canales."},
    {Id::mixDelayTip, "Track delay. Positive plays the track late; negative plays it early by holding every other track back. Double-click to reset.", "Retardo de pista. Positivo la atrasa; negativo la adelanta retrasando las demás. Doble clic para restablecer."},
    {Id::mixDelayUnitTip, "Show and type the delay in milliseconds or samples.", "Muestra y escribe el retardo en milisegundos o en muestras."},
    {Id::mixMute, "Mute", "Silenciar"},
    {Id::mixSolo, "Solo", "Solo"},
    {Id::mixSends, "SENDS", "ENVÍOS"},
    {Id::mixOutput, "OUTPUT", "SALIDA"},
    {Id::mixOutputTip, "Where this track goes after its fader: Master, a group bus, or an enabled hardware output pair", "Adónde va la pista tras su fader: Master, un bus de grupo o un par de salidas activado"},
    {Id::mixCueTip, "Listen before the fader, mute and solo. Choose a physical Cue pair on the Master strip.", "Escucha antes del fader, silencio y solo. Elige un par físico de Cue en el canal Master."},
    {Id::mixUnavailable, "Unavailable", "No disponible"},
    {Id::mixOutputUnavailable, "%1 (unavailable)", "%1 (no disponible)"},
    {Id::mixCpuByPlugin, "CPU by plugin", "CPU por plugin"},
    {Id::mixNoPlugin, "No plugin is running", "No hay plugins en marcha"},
    {Id::mixCrossfadeTip, "Assign this Session track to crossfader side A or B.", "Asigna esta pista de Session al lado A o B del crossfader."},
    {Id::mixCrossfadeOff, "XF: Off", "XF: No"},
    {Id::mixSendTip, "Send to %1: %2 (%3). Double-click to turn it off.", "Envío a %1: %2 (%3). Doble clic para apagarlo."},
    {Id::mixReturnDestination, "%1 (return %2)", "%1 (retorno %2)"},
    {Id::mixReturnLetter, "return %1", "retorno %1"},
    {Id::mixOff, "off", "apagado"},
    {Id::mixPreFader, "pre-fader", "pre-fader"},
    {Id::mixPostFader, "post-fader", "post-fader"},
    {Id::mixSendPreTip, "Send %1 is pre-fader: it ignores this track's fader and pan. Click for post-fader.", "El envío %1 es pre-fader: ignora el fader y el paneo de la pista. Clic para post-fader."},
    {Id::mixSendPostTip, "Send %1 is post-fader: it follows this track's fader and pan. Click for pre-fader.", "El envío %1 es post-fader: sigue el fader y el paneo de la pista. Clic para pre-fader."},
    {Id::mixSendLabel, "SEND %1", "ENVÍO %1"},
    {Id::mixPan, "PAN", "PAN"},
    {Id::mixReturnBalanceTip, "Return %1 stereo balance. Double-click to centre.", "Balance estéreo del retorno %1. Doble clic para centrar."},
    {Id::mixReturnMuteTip, "Mute return %1", "Silenciar el retorno %1"},
    {Id::mixReturnVolumeTip, "Return %1 volume, after its FX. Double-click to reset to 0 dB.", "Volumen del retorno %1, después de sus efectos. Doble clic para volver a 0 dB."},
    {Id::mixReturnNameTip, "%1 (send %2): click to rename or remove this return", "%1 (envío %2): clic para renombrar o quitar este retorno"},
    {Id::mixBusOutputTip, "Where this bus goes after its fader: Master, or another bus so submixes nest. A bus that would loop back is greyed out.", "Adónde va el bus tras su fader: Master u otro bus, para anidar submezclas. Un bus que haría un bucle aparece en gris."},
    {Id::mixBusNameTip, "%1: click to rename or delete this bus", "%1: clic para renombrar o eliminar este bus"},
    {Id::mixNameBalanceTip, "%1 stereo balance. Double-click to centre.", "Balance estéreo de %1. Doble clic para centrar."},
    {Id::mixNameMuteTip, "Mute %1", "Silenciar %1"},
    {Id::mixNameSoloTip, "Solo %1 (and the tracks that feed it)", "Solo de %1 (y de las pistas que lo alimentan)"},
    {Id::mixNameVolumeTip, "%1 volume, after its FX. Double-click to reset to 0 dB.", "Volumen de %1, después de sus efectos. Doble clic para volver a 0 dB."},
    {Id::mixVcaMuteTip, "Mute everything assigned to VCA %1", "Silenciar todo lo asignado al VCA %1"},
    {Id::mixVcaLevelTip, "VCA %1 level: scales the faders of its members without moving them. Double-click to reset to 0 dB.", "Nivel del VCA %1: escala los faders de sus miembros sin moverlos. Doble clic para volver a 0 dB."},
    {Id::mixCueOutput, "CUE OUTPUT", "SALIDA CUE"},
    {Id::mixCueSelectorTip, "Output for track Cue, metronome, and previews. Enable extra channels in Audio settings.", "Salida del Cue de pista, el metrónomo y las escuchas. Activa más canales en Ajustes de audio."},
    {Id::mixDimTip, "What solo does to the other tracks: silence them, or play them quieter. Exports are not affected.", "Qué hace el solo con las demás pistas: silenciarlas o bajarlas. No afecta a las exportaciones."},
    {Id::mixSoloMute, "Solo: mute", "Solo: silencia"},
    {Id::mixSoloDb, "Solo: %1 dB", "Solo: %1 dB"},
    {Id::mixMonoKey, "Mono", "Mono"},
    {Id::mixDimKey, "Dim", "Atenuar"},
    {Id::mixMuteKey, "Mute", "Silencio"},
    {Id::mixMonoTip, "Hear the main speakers in mono. Exports and meters are not affected.", "Escucha los altavoces principales en mono. No afecta a exportaciones ni medidores."},
    {Id::mixDimKeyTip, "Turn the main speakers down 20 dB. Exports and meters are not affected.", "Baja 20 dB los altavoces principales. No afecta a exportaciones ni medidores."},
    {Id::mixMuteKeyTip, "Silence the main speakers; Cue still plays. Exports and meters are not affected.", "Silencia los altavoces principales; Cue sigue sonando. No afecta a exportaciones ni medidores."},
    {Id::mixAltTip, "Hear the mix on the second pair of speakers instead of the main pair. Exports and meters are not affected.", "Escucha la mezcla por el segundo par de altavoces en vez del principal. No afecta a exportaciones ni medidores."},
    {Id::mixAltSelectorTip, "Which outputs the second pair of speakers is on. Saved on this machine. Enable extra channels in Audio settings.", "En qué salidas está el segundo par de altavoces. Se guarda en este equipo. Activa más canales en Ajustes de audio."},
    {Id::mixSpeakersB, "Speakers B", "Altavoces B"},
    {Id::mixTalkbackTip, "Hold to send the audio input to Cue (or Main) and dim the mix. Right-click to MIDI Learn.", "Mantén pulsado para enviar la entrada de audio a Cue (o Principal) y atenuar la mezcla. Clic derecho para aprender MIDI."},
    {Id::mixTalkbackNoInput, "Talkback needs an audio input device. Enable input in Audio settings.", "El talkback necesita un dispositivo de entrada. Actívalo en Ajustes de audio."},
    {Id::mixTalkbackDimTip, "How far the mix is turned down while talkback is held. Saved on this machine.", "Cuánto baja la mezcla mientras se usa el talkback. Se guarda en este equipo."},
    {Id::mixTalkbackDimItem, "TB dim: %1 dB", "Aten. TB: %1 dB"},
    {Id::mixMaster, "MASTER", "MASTER"},
    {Id::mixMasterVolumeTip, "Master volume for the whole mix, after master FX. Double-click to reset to 0 dB.", "Volumen Master de toda la mezcla, después de los efectos de Master. Doble clic para volver a 0 dB."},
    {Id::mixMainOutput, "Main", "Principal"},
    {Id::mixOutOff, "Off", "No"},
    {Id::mixOutPair, "Out %1-%2", "Sal. %1-%2"},
    {Id::mixCancelLearn, "Cancel MIDI Learn", "Cancelar aprendizaje MIDI"},
    {Id::mixMidiLearn, "MIDI Learn...", "Aprender MIDI..."},
    {Id::mixClearMidi, "Clear MIDI", "Borrar MIDI"},
    {Id::mixCrossfader, "Crossfader", "Crossfader"},
    {Id::mixCrossfaderTip, "Blend Session tracks assigned to A and B. Double-click to centre.", "Mezcla las pistas de Session asignadas a A y B. Doble clic para centrar."},
    {Id::mixHelp, "Output routes the track to Master, a group bus, or an enabled hardware pair. Sends feed the matching returns. Set bus and return FX in Plugins.", "Salida lleva la pista a Master, a un bus de grupo o a un par físico activado. Los envíos alimentan sus retornos. Los efectos de buses y retornos se ponen en Plugins."},
    {Id::mixAddBus, "Add bus", "Añadir bus"},
    {Id::mixAddBusTip, "Add a group bus: route tracks to it with their Output menu, then mix them together", "Añade un bus de grupo: envía pistas con su menú de salida y mézclalas juntas"},
    {Id::mixAddReturn, "Add return", "Añadir retorno"},
    {Id::mixAddReturnTip, "Add a return track: every track gets a send knob for it, and it has its own FX in Plugins", "Añade una pista de retorno: cada pista gana un envío y el retorno tiene sus efectos en Plugins"},
    {Id::mixMapMidi, "Map MIDI", "Asignar MIDI"},
    {Id::mixMapMidiTip, "Hover-to-map: point at a track's volume, pan, mute or solo, then move a knob, fader or pad on your controller to link them. Click again to stop.", "Asignar al señalar: apunta al volumen, paneo, silencio o solo de una pista y mueve un mando, fader o pad del controlador para enlazarlos. Clic de nuevo para salir."},
    {Id::mixRouting, "Routing", "Rutas"},
    {Id::mixStrips, "Strips", "Canales"},
    {Id::mixRoutingTip, "Switch between mixer strips and the track output routing graph", "Cambia entre los canales del mezclador y el gráfico de rutas"},
    {Id::mixShowSends, "Show sends", "Ver envíos"},
    {Id::mixShowOutputs, "Show outputs", "Ver salidas"},
    {Id::mixSidechains, "Sidechains", "Sidechains"},
    {Id::mixShowRouting, "Show routing", "Ver rutas"},
    {Id::mixHelpSidechains, "FX sidechains: click for pre-FX or post-fader track keys. Track FX accept pre-FX only. Return/master FX accept buses; master FX also accept returns.", "Sidechains de efectos: clic para la clave antes de efectos o post-fader. Los efectos de pista solo aceptan antes de efectos. Los de retorno y Master aceptan buses; los de Master, también retornos."},
    {Id::mixHelpSends, "Sends: click a track for level and pre/post-fader choices.", "Envíos: clic en una pista para su nivel y pre/post-fader."},
    {Id::mixHelpOutputs, "Outputs: click a track to route it. Show sends for return connections.", "Salidas: clic en una pista para enrutarla. Ver envíos para los retornos."},
    {Id::mixHelpStrips, "Mixer strips: instruments, levels, sends and outputs. Bus and return FX are set in Plugins.", "Canales: instrumentos, niveles, envíos y salidas. Los efectos de buses y retornos se ponen en Plugins."},
    {Id::mixRename, "Rename...", "Renombrar..."},
    {Id::mixRemoveReturn, "Remove return (its sends and FX go with it)", "Quitar el retorno (se van sus envíos y efectos)"},
    {Id::mixRenameReturn, "Rename return", "Renombrar retorno"},
    {Id::mixRenameButton, "Rename", "Renombrar"},
    {Id::mixCancel, "Cancel", "Cancelar"},
    {Id::mixDeleteBus, "Delete bus (its tracks go to the master)", "Eliminar el bus (sus pistas van a Master)"},
    {Id::mixRenameBus, "Rename bus", "Renombrar bus"},
};

inline constexpr int firstWording = static_cast<int>(Id::rollSnap);
inline constexpr int wordingCount = static_cast<int>(sizeof(wordings) / sizeof(wordings[0]));

constexpr bool wordingsFollowTheirIds() {
    for (int i = 0; i < wordingCount; ++i)
        if (static_cast<int>(wordings[i].id) != firstWording + i) return false;
    return firstWording + wordingCount == static_cast<int>(Id::count);
}
static_assert(wordingsFollowTheirIds(), "wordings[] must list every id from its first one to Id::count, in enum order");

constexpr const Wording* wording(Id id) {
    const int index = static_cast<int>(id) - firstWording;
    return index >= 0 && index < wordingCount ? &wordings[index] : nullptr;
}

inline const char* english(Id id) {
    switch (id) {
        case Id::menuFile: return "File";
        case Id::menuEdit: return "Edit";
        case Id::menuView: return "View";
        case Id::menuTransport: return "Transport";
        case Id::menuOptions: return "Options";
        case Id::menuHelp: return "Help";
        case Id::menuTools: return "Tools";
        case Id::newProject: return "New project";
        case Id::newFromTemplate: return "New from template";
        case Id::emptySession: return "Empty session";
        case Id::saveAsTemplate: return "Save as template...";
        case Id::saveAsDefaultTemplate: return "Save as default template";
        case Id::clearDefaultTemplate: return "Clear default template";
        case Id::openProject: return "Open project...";
        case Id::openRecent: return "Open recent";
        case Id::clearRecentProjects: return "Clear recent projects";
        case Id::openPluginsOff: return "Open project with plugins off...";
        case Id::importTracks: return "Import tracks from project...";
        case Id::importForeignProject: return "Import project from another DAW...";
        case Id::exportForeignProject: return "Export project for another DAW...";
        case Id::loadOffPlugins: return "Load switched-off plugins";
        case Id::save: return "Save";
        case Id::saveAs: return "Save as...";
        case Id::savePortable: return "Save portable copy...";
        case Id::publishSharedSnapshot: return "Publish shared snapshot...";
        case Id::openSharedSnapshot: return "Open shared snapshot...";
        case Id::keepVersionHistory: return "Keep version history";
        case Id::openPreviousVersion: return "Open previous version";
        case Id::backupFolder: return "Backup folder";
        case Id::chooseBackupFolder: return "Choose backup folder...";
        case Id::backUpNow: return "Back up now";
        case Id::openBackupFolder: return "Open backup folder";
        case Id::stopBackups: return "Stop backing up";
        case Id::exportSong: return "Export song...";
        case Id::exportLoop: return "Export loop...";
        case Id::exportMidi: return "Export MIDI...";
        case Id::separateAudioStems: return "Separate audio into stems...";
        case Id::addStemsFromFolder: return "Add stems from a folder...";
        case Id::exitApp: return "Exit Alien Studio";
        case Id::undo: return "Undo";
        case Id::redo: return "Redo";
        case Id::undoNamed: return "Undo ";
        case Id::redoNamed: return "Redo ";
        case Id::viewSteps: return "Steps";
        case Id::viewPianoRoll: return "Piano Roll";
        case Id::viewSession: return "Session";
        case Id::viewMixer: return "Mixer";
        case Id::viewDrums: return "Drums";
        case Id::viewSong: return "Song";
        case Id::viewAudioLab: return "Audio lab";
        case Id::viewPlugins: return "Plugins";
        case Id::viewChannelRack: return "Channel Rack";
        case Id::factoryPresetBrowser: return "Factory preset browser...";
        case Id::localSampleBrowser: return "Local sample browser...";
        case Id::pluginBrowser: return "Plugin browser...";
        case Id::devicesMidiInput: return "Devices / MIDI input";
        case Id::showOnScreenKeyboard: return "Show on-screen keyboard";
        case Id::detachCurrentView: return "Detach current view";
        case Id::showDetachedView: return "Show detached view";
        case Id::dockCurrentView: return "Dock current view";
        case Id::dockAllViews: return "Dock all views";
        case Id::saveWindowLayout: return "Save window layout";
        case Id::resetWindowLayout: return "Reset window layout";
        case Id::startPlayback: return "Start playback";
        case Id::stopPlayback: return "Stop playback";
        case Id::record: return "Record";
        case Id::stopRecording: return "Stop recording";
        case Id::metronome: return "Metronome";
        case Id::songMode: return "Song mode";
        case Id::recordingOptions: return "Recording options...";
        case Id::audioSettings: return "Audio settings...";
        case Id::midiInputControllerSettings: return "MIDI input / controller settings...";
        case Id::oscRemoteSettings: return "OSC remote control...";
        case Id::pluginInstrumentsFx: return "Plugin instruments & FX...";
        case Id::recoverRecordedTakes: return "Recover recorded takes...";
        case Id::themeShortcutsScaling: return "Theme, shortcuts and scaling...";
        case Id::commandPalette: return "Command palette...";
        case Id::userManual: return "User manual";
        case Id::whatsNew: return "What's New";
        case Id::aboutAlienStudio: return "About Alien Studio...";
        case Id::scriptConsole: return "Script Console...";
        case Id::djModule: return "DJ module...";
        case Id::oscSettingsTitle: return "OSC remote control";
        case Id::oscEnableListen: return "Listen for OSC (UDP, no password)";
        case Id::oscListenPort: return "Listen port";
        case Id::oscEnableFeedback: return "Send feedback (transport, tempo, mute, solo)";
        case Id::oscFeedbackHost: return "Feedback host";
        case Id::oscFeedbackPort: return "Feedback port";
        case Id::oscApply: return "Apply";
        case Id::oscEnableClockFollow: return "Follow OSC clock when Sync: OSC is selected";
        case Id::oscClockHint: return "Clock whitelist: /tempo, /beat, /transport/play|stop (and /alien/transport/…). Choose Sync: OSC in the top bar.";
        case Id::oscAddressMap: return "Custom addresses";
        case Id::oscAddressMapHint: return "One per line: your address, a space, then the built-in address it stands for, e.g. /fader1 /track/1/volume";
        case Id::oscBadMapping: return "Custom address line %1 is not valid: use a new plain address, then a built-in one.";
        case Id::oscSecurityHint: return "OSC has no authentication. Anyone on the network can send the whitelisted controls while listen is on. Prefer a trusted LAN or leave it off.";
        case Id::oscBadListenPort: return "Listen port must be 1024–65535.";
        case Id::oscBadFeedbackPort: return "Feedback port must be 1024–65535.";
        case Id::oscBadHost: return "Feedback host must be a non-empty hostname or address without spaces.";
        case Id::oscSamePortWarning: return "Listen and feedback cannot share the same localhost port (echo loop).";
        case Id::oscSaveFailed: return "Could not save OscRemote.xml.";
        case Id::oscSaved: return "Saved on this computer. Song files are unchanged.";
        case Id::toolbarAudioSettings: return "Audio settings";
        case Id::toolbarMidi: return "MIDI";
        case Id::tooltipAudioSettings: return "Audio input/output device, sample rate and buffer size (Ctrl+,)";
        case Id::tooltipMidiSettings: return "MIDI inputs and controller settings";
        case Id::tooltipShowPiano: return "Show the on-screen piano in any workspace";
        case Id::tooltipHidePiano: return "Hide the on-screen piano";
        case Id::tooltipDetachView: return "Detach current workspace into its own resizable window";
        case Id::tooltipFocusDetachedView: return "Bring this detached workspace to the front";
        case Id::openAudioSettingsName: return "Open audio settings";
        case Id::openMidiSettingsName: return "Open MIDI settings";
        case Id::showHidePianoName: return "Show or hide on-screen piano";
        case Id::detachWorkspaceName: return "Detach current workspace";
        case Id::appearanceTitle: return "Theme, shortcuts and scaling";
        case Id::appearanceLanguage: return "Language";
        case Id::appearanceTheme: return "Theme";
        case Id::appearanceCustomSkin: return "Custom skin";
        case Id::appearanceOpenSkin: return "Open skin...";
        case Id::appearanceSaveSkin: return "Save skin...";
        case Id::appearanceDisplayScaling: return "Display scaling";
        case Id::appearanceShortcutsHeading: return "Shortcuts";
        case Id::appearanceSetShortcut: return "Set shortcut";
        case Id::appearanceClear: return "Clear";
        case Id::appearanceWheel: return "Mouse wheel moves faders and knobs";
        case Id::appearanceEditorTabs: return "Open plugin editors in one tabbed window";
        case Id::appearanceStationFaces: return "Field Station look for stock effects and synth sounds that have one";
        case Id::synthHowItRings: return "How it rings";
        case Id::synthStrike: return "Strike";
        case Id::synthTones: return "tones";
        case Id::synthAtMiddleC: return "At middle C";
        case Id::synthLater: return "later";
        case Id::beamDrag: return "Drag the cow to scan";
        case Id::beamFrame: return "Frame";
        case Id::beamFrameOf: return "Frame {n} of {m}";
        case Id::beamBetween: return "Between {n} and {m}";
        case Id::beamSame: return "Position changes nothing";
        case Id::beamNoSweep: return "No sweep";
        case Id::beamSweepTo: return "Sweeps to {n}";
        case Id::beamSweepEnd: return "Sweep stops at {n}";
        case Id::beamSweepTime: return "95 % there after {n}";
        case Id::beamDrawing: return "Drawing {n}";
        case Id::beamDrawHint: return "Draw here to start your own table";
        case Id::beamBuiltIn: return "Built-in table";
        case Id::beamOwnOne: return "Your table: 1 frame";
        case Id::beamOwn: return "Your table: {n} frames";
        case Id::appearanceResetShortcuts: return "Reset shortcuts";
        case Id::appearanceNoteColours: return "Note colours";
        case Id::appearanceDefaultNoteColours: return "Default note colours";
        case Id::appearanceStatusSaved: return "Saved on this computer. Song files are unchanged. Editors keep their own keys.";
        case Id::appearanceStatusFallback: return "Custom skin could not be read. Showing Graphite.";
        case Id::appearanceStatusThemeUpdated: return "Theme updated.";
        case Id::appearanceStatusScaleSet: return "Display scaling set to ";
        case Id::appearanceStatusShortcutsReset: return "Shortcuts reset.";
        case Id::appearanceStatusSelectShortcut: return "Select a shortcut first.";
        case Id::appearanceStatusCapture: return "Press the new shortcut. Escape cancels.";
        case Id::appearanceStatusUnchanged: return "Shortcut unchanged.";
        case Id::appearanceStatusNoShortcut: return " has no shortcut.";
        case Id::appearanceStatusNowBound: return " is now ";
        case Id::appearanceStatusLostKey: return " no longer uses that key.";
        case Id::appearanceStatusReservedKey: return "Escape and Return stay with dialogs.";
        case Id::appearanceStatusSharedSong: return " On the Song timeline that key still runs ";
        case Id::appearanceStatusSharedElsewhere: return " Away from the Song timeline that key still runs ";
        case Id::appearanceRowSharedSong: return "on the Song timeline: ";
        case Id::appearanceRowSharedElsewhere: return "elsewhere: ";
        case Id::appearanceStatusSkinApplied: return "Custom skin applied.";
        case Id::appearanceStatusSkinBad: return "That skin could not be read. Showing Graphite.";
        case Id::appearanceStatusSkinSaved: return "Saved skin to ";
        case Id::appearanceStatusSkinWriteFailed: return "Could not write that skin file.";
        case Id::appearanceOpenSkinDialog: return "Open a theme skin";
        case Id::appearanceSaveSkinDialog: return "Save current theme as JSON skin";
        case Id::appearanceNone: return "None";
        case Id::synthPageSound: return "Sound";
        case Id::synthPageVoice: return "Voice";
        case Id::synthPageSoundTip: return "The controls that only this kind of sound has";
        case Id::synthPageVoiceTip: return "The controls that every sound has: envelopes, second layer, LFOs, modulation and effects";
        case Id::fmHeard: return "heard";
        case Id::fmBends: return "bends";
        case Id::fmRange: return "to";
        case Id::fmLevelHeard: return "Heard: Level is how loud it is";
        case Id::fmLevelBends: return "Bends %1: Level is how far";
        case Id::fmCount: return "%1 operators, %2 heard";
        case Id::fmKeyHeard: return "Heard: bigger is louder";
        case Id::fmKeyBends: return "Bends another operator: bigger bends it further";
        case Id::fmKeyRings: return "One ring for each doubling of the ratio above 0.25. Click a circle to choose it.";
        case Id::stationStockEffect: return "Stock effect";
        case Id::bayContact: return "Contact";
        case Id::bayOutput: return "Output";
        case Id::bayFilter: return "Filter";
        case Id::bayReading: return "Reading";
        case Id::bayCutoff: return "Cutoff";
        case Id::bayResonance: return "Resonance";
        case Id::bayMix: return "Mix";
        case Id::bayLevel: return "Level";
        case Id::bayMode: return "Mode";
        case Id::baySlope: return "Slope";
        case Id::bayLowPass: return "Low-pass";
        case Id::bayHighPass: return "High-pass";
        case Id::bayBandPass: return "Band-pass";
        case Id::bayNotch: return "Notch";
        case Id::bayPeak: return "Peak";
        case Id::bayRings: return "Rings on";
        case Id::bayHeldAt: return "Contact held at";
        case Id::bayHint: return "Drag the saucer: sideways for the cutoff, up and down for the resonance. Double-click to reset both.";
        case Id::bayScope: return "Filter scope";
        case Id::orbitOrbit: return "Orbit";
        case Id::orbitFleet: return "Fleet";
        case Id::orbitPair: return "Left and right";
        case Id::orbitRate: return "Rate";
        case Id::orbitDepth: return "Depth";
        case Id::orbitSwing: return "Swing";
        case Id::orbitTwoCraft: return "Two craft in orbit";
        case Id::orbitLeft: return "Left";
        case Id::orbitRight: return "Right";
        case Id::orbitClosest: return "Closest pass";
        case Id::orbitFarthest: return "Farthest pass";
        case Id::orbitPitch: return "Pitch bends up to";
        case Id::orbitCents: return "cents";
        case Id::orbitDry: return "Dry";
        case Id::orbitVoices: return "Voices";
        case Id::orbitTrip: return "One trip round takes";
        case Id::orbitHint: return "The further out a craft flies, the later its voice sounds.";
        case Id::limiterDoor: return "Hangar door";
        case Id::limiterHeld: return "Held back";
        case Id::limiterGain: return "Gain";
        case Id::limiterCeiling: return "Ceiling";
        case Id::limiterRelease: return "Release";
        case Id::limiterTruePeak: return "True peak";
        case Id::limiterTruePeakHint: return "Holds the ceiling between samples too. Use it for the last limiter before export.";
        case Id::limiterSampleNote: return "Sample peaks stay under the ceiling.";
        case Id::limiterTrueNote: return "The level between samples is held too.";
        case Id::limiterFoot: return "Nothing gets above";
        case Id::utilityUmbilicals: return "Umbilicals";
        case Id::utilityMeters: return "Left and right";
        case Id::utilityCraft: return "Craft on the line";
        case Id::utilityLevelOut: return "Level out";
        case Id::utilityGain: return "Gain";
        case Id::utilityBalance: return "Balance";
        case Id::utilityWidth: return "Width";
        case Id::utilityMono: return "Mono";
        case Id::utilityStereo: return "Stereo";
        case Id::utilityFlipLeft: return "Flip L";
        case Id::utilityFlipRight: return "Flip R";
        case Id::utilityFoot: return "Both lines connected";
        case Id::actionNewProject: return "New project";
        case Id::actionOpenProject: return "Open project";
        case Id::actionSave: return "Save";
        case Id::actionSaveAs: return "Save as";
        case Id::actionUndo: return "Undo";
        case Id::actionRedo: return "Redo";
        case Id::actionAudioSettings: return "Audio settings";
        case Id::actionCommandPalette: return "Command palette";
        case Id::actionOpenMenus: return "Open menus";
        case Id::count: break;
        default: break;   // the rest are rows of wordings[]
    }
    if (const auto* row = wording(id)) return row->en;
    return "";
}

inline const char* spanish(Id id) {
    switch (id) {
        case Id::menuFile: return "Archivo";
        case Id::menuEdit: return "Edición";
        case Id::menuView: return "Vista";
        case Id::menuTransport: return "Transporte";
        case Id::menuOptions: return "Opciones";
        case Id::menuHelp: return "Ayuda";
        case Id::menuTools: return "Herramientas";
        case Id::newProject: return "Nuevo proyecto";
        case Id::newFromTemplate: return "Nuevo desde plantilla";
        case Id::emptySession: return "Sesión vacía";
        case Id::saveAsTemplate: return "Guardar como plantilla...";
        case Id::saveAsDefaultTemplate: return "Guardar como plantilla predeterminada";
        case Id::clearDefaultTemplate: return "Quitar plantilla predeterminada";
        case Id::openProject: return "Abrir proyecto...";
        case Id::openRecent: return "Abrir recientes";
        case Id::clearRecentProjects: return "Borrar proyectos recientes";
        case Id::openPluginsOff: return "Abrir proyecto con plugins desactivados...";
        case Id::importTracks: return "Importar pistas de un proyecto...";
        case Id::importForeignProject: return "Importar un proyecto de otra DAW...";
        case Id::exportForeignProject: return "Exportar el proyecto para otra DAW...";
        case Id::loadOffPlugins: return "Cargar los plugins desactivados";
        case Id::save: return "Guardar";
        case Id::saveAs: return "Guardar como...";
        case Id::savePortable: return "Guardar copia portable...";
        case Id::publishSharedSnapshot: return "Publicar instantánea compartida...";
        case Id::openSharedSnapshot: return "Abrir instantánea compartida...";
        case Id::keepVersionHistory: return "Conservar historial de versiones";
        case Id::openPreviousVersion: return "Abrir versión anterior";
        case Id::backupFolder: return "Carpeta de copias de seguridad";
        case Id::chooseBackupFolder: return "Elegir carpeta de copias...";
        case Id::backUpNow: return "Hacer copia ahora";
        case Id::openBackupFolder: return "Abrir carpeta de copias";
        case Id::stopBackups: return "Dejar de hacer copias";
        case Id::exportSong: return "Exportar canción...";
        case Id::exportLoop: return "Exportar bucle...";
        case Id::exportMidi: return "Exportar MIDI...";
        case Id::separateAudioStems: return "Separar audio en pistas...";
        case Id::addStemsFromFolder: return "Añadir pistas desde una carpeta...";
        case Id::exitApp: return "Salir de Alien Studio";
        case Id::undo: return "Deshacer";
        case Id::redo: return "Rehacer";
        case Id::undoNamed: return "Deshacer ";
        case Id::redoNamed: return "Rehacer ";
        case Id::viewSteps: return "Pasos";
        case Id::viewPianoRoll: return "Piano roll";
        case Id::viewSession: return "Sesión";
        case Id::viewMixer: return "Mezclador";
        case Id::viewDrums: return "Batería";
        case Id::viewSong: return "Canción";
        case Id::viewAudioLab: return "Laboratorio de audio";
        case Id::viewPlugins: return "Plugins";
        case Id::viewChannelRack: return "Rack de canales";
        case Id::factoryPresetBrowser: return "Explorador de presets de fábrica...";
        case Id::localSampleBrowser: return "Explorador de samples local...";
        case Id::pluginBrowser: return "Explorador de plugins...";
        case Id::devicesMidiInput: return "Dispositivos / entrada MIDI";
        case Id::showOnScreenKeyboard: return "Mostrar teclado en pantalla";
        case Id::detachCurrentView: return "Desacoplar vista actual";
        case Id::showDetachedView: return "Mostrar vista desacoplada";
        case Id::dockCurrentView: return "Acoplar vista actual";
        case Id::dockAllViews: return "Acoplar todas las vistas";
        case Id::saveWindowLayout: return "Guardar disposición de ventanas";
        case Id::resetWindowLayout: return "Restablecer disposición de ventanas";
        case Id::startPlayback: return "Iniciar reproducción";
        case Id::stopPlayback: return "Detener reproducción";
        case Id::record: return "Grabar";
        case Id::stopRecording: return "Detener grabación";
        case Id::metronome: return "Metrónomo";
        case Id::songMode: return "Modo canción";
        case Id::recordingOptions: return "Opciones de grabación...";
        case Id::audioSettings: return "Ajustes de audio...";
        case Id::midiInputControllerSettings: return "Entrada MIDI / ajustes de controlador...";
        case Id::oscRemoteSettings: return "Control remoto OSC...";
        case Id::pluginInstrumentsFx: return "Instrumentos y efectos plugin...";
        case Id::recoverRecordedTakes: return "Recuperar tomas grabadas...";
        case Id::themeShortcutsScaling: return "Tema, atajos y escala...";
        case Id::commandPalette: return "Paleta de comandos...";
        case Id::userManual: return "Manual de usuario";
        case Id::whatsNew: return "Novedades";
        case Id::aboutAlienStudio: return "Acerca de Alien Studio...";
        case Id::scriptConsole: return "Consola de scripts...";
        case Id::djModule: return "Módulo DJ...";
        case Id::oscSettingsTitle: return "Control remoto OSC";
        case Id::oscEnableListen: return "Escuchar OSC (UDP, sin contraseña)";
        case Id::oscListenPort: return "Puerto de escucha";
        case Id::oscEnableFeedback: return "Enviar feedback (transporte, tempo, mute, solo)";
        case Id::oscFeedbackHost: return "Host de feedback";
        case Id::oscFeedbackPort: return "Puerto de feedback";
        case Id::oscApply: return "Aplicar";
        case Id::oscEnableClockFollow: return "Seguir reloj OSC cuando Sync: OSC está seleccionado";
        case Id::oscClockHint: return "Reloj: /tempo, /beat, /transport/play|stop (y /alien/transport/…). Elija Sync: OSC en la barra superior.";
        case Id::oscAddressMap: return "Direcciones propias";
        case Id::oscAddressMapHint: return "Una por línea: su dirección, un espacio y la dirección integrada que sustituye, p. ej. /fader1 /track/1/volume";
        case Id::oscBadMapping: return "La línea %1 de direcciones propias no es válida: use una dirección nueva y simple, y luego una integrada.";
        case Id::oscSecurityHint: return "OSC no tiene autenticación. Cualquiera en la red puede enviar los controles permitidos mientras la escucha esté activa. Prefiera una red de confianza o déjelo apagado.";
        case Id::oscBadListenPort: return "El puerto de escucha debe ser 1024–65535.";
        case Id::oscBadFeedbackPort: return "El puerto de feedback debe ser 1024–65535.";
        case Id::oscBadHost: return "El host de feedback debe ser un nombre o dirección no vacío sin espacios.";
        case Id::oscSamePortWarning: return "Escucha y feedback no pueden compartir el mismo puerto en localhost (bucle).";
        case Id::oscSaveFailed: return "No se pudo guardar OscRemote.xml.";
        case Id::oscSaved: return "Guardado en este equipo. Los archivos de canción no cambian.";
        case Id::toolbarAudioSettings: return "Ajustes de audio";
        case Id::toolbarMidi: return "MIDI";
        case Id::tooltipAudioSettings: return "Dispositivo de entrada/salida, frecuencia de muestreo y tamaño de búfer (Ctrl+,)";
        case Id::tooltipMidiSettings: return "Entradas MIDI y ajustes del controlador";
        case Id::tooltipShowPiano: return "Mostrar el piano en pantalla en cualquier espacio de trabajo";
        case Id::tooltipHidePiano: return "Ocultar el piano en pantalla";
        case Id::tooltipDetachView: return "Desacoplar el espacio de trabajo actual a su propia ventana";
        case Id::tooltipFocusDetachedView: return "Traer al frente este espacio de trabajo desacoplado";
        case Id::openAudioSettingsName: return "Abrir ajustes de audio";
        case Id::openMidiSettingsName: return "Abrir ajustes MIDI";
        case Id::showHidePianoName: return "Mostrar u ocultar piano en pantalla";
        case Id::detachWorkspaceName: return "Desacoplar espacio de trabajo actual";
        case Id::appearanceTitle: return "Tema, atajos y escala";
        case Id::appearanceLanguage: return "Idioma";
        case Id::appearanceTheme: return "Tema";
        case Id::appearanceCustomSkin: return "Piel personalizada";
        case Id::appearanceOpenSkin: return "Abrir piel...";
        case Id::appearanceSaveSkin: return "Guardar piel...";
        case Id::appearanceDisplayScaling: return "Escala de pantalla";
        case Id::appearanceShortcutsHeading: return "Atajos";
        case Id::appearanceSetShortcut: return "Asignar atajo";
        case Id::appearanceClear: return "Quitar";
        case Id::appearanceWheel: return "La rueda del ratón mueve faders y potenciómetros";
        case Id::appearanceEditorTabs: return "Abrir los editores de plugins en una sola ventana con pestañas";
        case Id::appearanceStationFaces: return "Aspecto Field Station en los efectos y sonidos propios que lo tengan";
        case Id::synthHowItRings: return "Tonos que suenan";   // no accent: the heading is set in capitals, which JUCE makes of plain letters only
        case Id::synthStrike: return "Golpe";
        case Id::synthTones: return "tonos";
        case Id::synthAtMiddleC: return "En el do central";
        case Id::synthLater: return "después";
        case Id::beamDrag: return "Arrastra la vaca";
        case Id::beamFrame: return "Cuadro";
        case Id::beamFrameOf: return "Cuadro {n} de {m}";
        case Id::beamBetween: return "Entre {n} y {m}";
        case Id::beamSame: return "Toda posición suena igual";
        case Id::beamNoSweep: return "Sin barrido";
        case Id::beamSweepTo: return "Barre hasta {n}";
        case Id::beamSweepEnd: return "Se detiene en {n}";
        case Id::beamSweepTime: return "Al 95 % en {n}";
        case Id::beamDrawing: return "Dibujas el {n}";
        case Id::beamDrawHint: return "Dibuja aquí para crear tu tabla";
        case Id::beamBuiltIn: return "Tabla incluida";
        case Id::beamOwnOne: return "Tu tabla: 1 cuadro";
        case Id::beamOwn: return "Tu tabla: {n} cuadros";
        case Id::appearanceResetShortcuts: return "Restablecer atajos";
        case Id::appearanceNoteColours: return "Colores de las notas";
        case Id::appearanceDefaultNoteColours: return "Colores predeterminados";
        case Id::appearanceStatusSaved: return "Guardado en este equipo. Los archivos de canción no cambian. Los editores conservan sus propias teclas.";
        case Id::appearanceStatusFallback: return "No se pudo leer la piel personalizada. Mostrando Graphite.";
        case Id::appearanceStatusThemeUpdated: return "Tema actualizado.";
        case Id::appearanceStatusScaleSet: return "Escala de pantalla establecida en ";
        case Id::appearanceStatusShortcutsReset: return "Atajos restablecidos.";
        case Id::appearanceStatusSelectShortcut: return "Selecciona un atajo primero.";
        case Id::appearanceStatusCapture: return "Pulsa el nuevo atajo. Escape cancela.";
        case Id::appearanceStatusUnchanged: return "Atajo sin cambios.";
        case Id::appearanceStatusNoShortcut: return " no tiene atajo.";
        case Id::appearanceStatusNowBound: return " es ahora ";
        case Id::appearanceStatusLostKey: return " ya no usa esa tecla.";
        case Id::appearanceStatusReservedKey: return "Escape e Intro se quedan con los diálogos.";
        case Id::appearanceStatusSharedSong: return " En la línea de tiempo de Canción esa tecla sigue ejecutando ";
        case Id::appearanceStatusSharedElsewhere: return " Fuera de la línea de tiempo de Canción esa tecla sigue ejecutando ";
        case Id::appearanceRowSharedSong: return "en la línea de tiempo de Canción: ";
        case Id::appearanceRowSharedElsewhere: return "en el resto: ";
        case Id::appearanceStatusSkinApplied: return "Piel personalizada aplicada.";
        case Id::appearanceStatusSkinBad: return "No se pudo leer esa piel. Mostrando Graphite.";
        case Id::appearanceStatusSkinSaved: return "Piel guardada en ";
        case Id::appearanceStatusSkinWriteFailed: return "No se pudo escribir ese archivo de piel.";
        case Id::appearanceOpenSkinDialog: return "Abrir una piel de tema";
        case Id::appearanceSaveSkinDialog: return "Guardar el tema actual como piel JSON";
        case Id::appearanceNone: return "Ninguno";
        case Id::synthPageSound: return "Sonido";
        case Id::synthPageVoice: return "Voz";
        case Id::synthPageSoundTip: return "Los controles que solo tiene este tipo de sonido";
        case Id::synthPageVoiceTip: return "Los controles que tienen todos los sonidos: envolventes, segunda capa, LFO, modulación y efectos";
        case Id::fmHeard: return "se oye";
        case Id::fmBends: return "modula";
        case Id::fmRange: return "a";
        case Id::fmLevelHeard: return "Se oye: Level es su volumen";
        case Id::fmLevelBends: return "Modula %1: Level es cuánto";
        case Id::fmCount: return "%1 operadores, %2 se oyen";
        case Id::fmKeyHeard: return "Se oye: más grande, más fuerte";
        case Id::fmKeyBends: return "Modula a otro operador: más grande, más modulación";
        case Id::fmKeyRings: return "Un anillo por cada duplicación del ratio desde 0,25. Pulsa un círculo para elegirlo.";
        case Id::stationStockEffect: return "Efecto propio";
        case Id::bayContact: return "Contacto";
        case Id::bayOutput: return "Salida";
        case Id::bayFilter: return "Filtro";
        case Id::bayReading: return "Lectura";
        case Id::bayCutoff: return "Corte";
        case Id::bayResonance: return "Resonancia";
        case Id::bayMix: return "Mezcla";
        case Id::bayLevel: return "Nivel";
        case Id::bayMode: return "Modo";
        case Id::baySlope: return "Pendiente";
        case Id::bayLowPass: return "Paso bajo";
        case Id::bayHighPass: return "Paso alto";
        case Id::bayBandPass: return "Paso banda";
        case Id::bayNotch: return "Elimina banda";
        case Id::bayPeak: return "Pico";
        case Id::bayRings: return "Resuena";
        case Id::bayHeldAt: return "Contacto fijado en";
        case Id::bayHint: return "Arrastra el platillo: a los lados para el corte, arriba y abajo para la resonancia. Doble clic para restablecer ambos.";
        case Id::bayScope: return "Radar del filtro";
        case Id::orbitOrbit: return "Órbita";
        case Id::orbitFleet: return "Flota";
        case Id::orbitPair: return "Ambos lados";
        case Id::orbitRate: return "Velocidad";
        case Id::orbitDepth: return "Amplitud";
        case Id::orbitSwing: return "Vaivén";
        case Id::orbitTwoCraft: return "Dos naves en órbita";
        case Id::orbitLeft: return "Izquierda";
        case Id::orbitRight: return "Derecha";
        case Id::orbitClosest: return "Paso más cercano";
        case Id::orbitFarthest: return "Paso más lejano";
        case Id::orbitPitch: return "El tono varía hasta";
        case Id::orbitCents: return "centésimas";
        case Id::orbitDry: return "Seco";
        case Id::orbitVoices: return "Voces";
        case Id::orbitTrip: return "Una vuelta dura";
        case Id::orbitHint: return "Cuanto más lejos vuela una nave, más tarde suena su voz.";
        case Id::limiterDoor: return "Puerta del hangar";
        case Id::limiterHeld: return "Frenado";
        case Id::limiterGain: return "Ganancia";
        case Id::limiterCeiling: return "Techo";
        case Id::limiterRelease: return "Relajación";
        case Id::limiterTruePeak: return "Pico real";
        case Id::limiterTruePeakHint: return "Frena también entre muestras. Úsalo en el último limitador antes de exportar.";
        case Id::limiterSampleNote: return "Los picos de muestra quedan bajo el techo.";
        case Id::limiterTrueNote: return "También frena el nivel entre muestras.";
        case Id::limiterFoot: return "Nada pasa de";
        case Id::utilityUmbilicals: return "Cables";
        case Id::utilityMeters: return "Izquierda y derecha";
        case Id::utilityCraft: return "Nave conectada";
        case Id::utilityLevelOut: return "Salida";
        case Id::utilityGain: return "Ganancia";
        case Id::utilityBalance: return "Balance";
        case Id::utilityWidth: return "Amplitud";
        case Id::utilityMono: return "Mono";
        case Id::utilityStereo: return "Estéreo";
        case Id::utilityFlipLeft: return "Inv. L";
        case Id::utilityFlipRight: return "Inv. R";
        case Id::utilityFoot: return "Las dos líneas conectadas";
        case Id::actionNewProject: return "Nuevo proyecto";
        case Id::actionOpenProject: return "Abrir proyecto";
        case Id::actionSave: return "Guardar";
        case Id::actionSaveAs: return "Guardar como";
        case Id::actionUndo: return "Deshacer";
        case Id::actionRedo: return "Rehacer";
        case Id::actionAudioSettings: return "Ajustes de audio";
        case Id::actionCommandPalette: return "Paleta de comandos";
        case Id::actionOpenMenus: return "Abrir menús";
        case Id::count: break;
        default: break;   // the rest are rows of wordings[]
    }
    if (const auto* row = wording(id)) return row->es;
    return nullptr;
}

inline juce::String tr(Id id) {
    const char* text = nullptr;
    switch (language()) {
        case Language::spanish: text = spanish(id); break;
        case Language::english: break;
    }
    if (text == nullptr || text[0] == '\0') text = english(id);
    return juce::String::fromUTF8(text);
}

} // namespace alien::locale
