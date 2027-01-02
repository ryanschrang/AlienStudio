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
    genreEdm, genrePop, genreRock, genrePunk,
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
    exportDdp,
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
    gatePerimeter,
    gateLock,
    gateInOut,
    gateThreshold,
    gateRange,
    gateAttack,
    gateHold,
    gateRelease,
    gateCamera,
    gateLockLights,
    gateOpenWords,
    gateShutWords,
    gateNow,
    gateOpen,
    gateShut,
    gateIn,
    gateOut,
    gateFoot,
    ringOrbs,
    ringSky,
    ringBeating,
    ringOrbTone,
    ringOrb,
    ringYourSound,
    ringHear,
    ringFrequency,
    ringFine,
    ringWidth,
    ringMix,
    ringFoot,
    timberTape,
    timberRecorder,
    timberCurve,
    timberHeat,
    timberDrive,
    timberTone,
    timberMix,
    timberOutput,
    timberCharacter,
    timberSoft,
    timberWarm,
    timberHard,
    timberRecording,
    timberLine,
    timberFoot,
    camTrigger,
    camFilm,
    camRepeats,
    camInterval,
    camVariation,
    camGate,
    camMix,
    camCaught,
    camCaughtAgain,
    camOfSixteen,
    camNone,
    camFoot,
    drawnEchoes,
    delaySend,
    delayReturn,
    delayTime,
    delayFeedback,
    delayTone,
    delayMix,
    delaySync,
    delayPingPong,
    delayStraight,
    delayCaption,
    delayEvery,
    chamberShape,
    chamberOut,
    chamberTone,
    chamberOutput,
    chamberMix,
    chamberBuiltIn,
    chamberOwn,
    chamberSpace,
    chamberTail,
    lockVoice,
    lockTarget,
    lockSpeed,
    lockMix,
    lockKey,
    lockScale,
    lockOwnKey,
    lockProject,
    lockHeard,
    lockLanding,
    lockQuiet,
    paAmp,
    paCabinet,
    paDrive,
    paCharacter,
    paTone,
    paCab,
    paMix,
    paOutput,
    paInto,
    paRig,
    meteorGrain,
    meteorCloud,
    meteorSize,
    meteorPitch,
    meteorDensity,
    meteorMix,
    meteorCaption,
    meteorEach,
    meteorShower,
    forgeHit,
    forgeLow,
    forgeRings,
    forgeDrive,
    forgeCrunch,
    forgeThreshold,
    forgeRatio,
    forgeAttack,
    forgeRelease,
    forgeTransients,
    forgeBoomHz,
    forgeBoom,
    forgeMix,
    forgeOutput,
    sweepListen,
    sweepOut,
    sweepAmount,
    sweepReduction,
    sweepMix,
    sweepLearn,
    sweepNoiseOnly,
    sweepForget,
    sweepNoise,
    sweepKnown,
    sweepNothing,
    sweepLearning,
    deckRecord,
    deckMute,
    deckUndo,
    deckClear,
    deckStop,
    deckSnapOff,
    deckSnapBar,
    deckLevel,
    deckFeedback,
    deckDry,
    deckEmpty,
    deckRecording,
    deckOverdub,
    deckPlaying,
    deckMuted,
    deckStopped,
    deckTooLong,
    deckFoot,
    ringsSweep,
    ringsBlend,
    ringsRate,
    ringsDepth,
    ringsFeedback,
    ringsMix,
    ringsCaption,
    wakeSweep,
    wakeBlend,
    wakeRate,
    wakeDepth,
    wakeFeedback,
    wakeMix,
    wakeCaption,
    tractorFilter,
    tractorBlend,
    tractorCutoff,
    tractorReso,
    tractorRate,
    tractorDepth,
    tractorMix,
    tractorOutput,
    tractorLowPass,
    tractorHighPass,
    tractorBandPass,
    tractorNotch,
    tractorSlope12,
    tractorSlope24,
    tractorSine,
    tractorTriangle,
    treePush,
    treeOut,
    treeDrive,
    treeCeiling,
    treeMix,
    treeOutput,
    moonsBands,
    moonsShape,
    moonsLow,
    moonsMid,
    moonsHigh,
    moonsRatio,
    moonsAttack,
    moonsRelease,
    moonsOutput,
    moonsMix,
    moonsHeld,
    moonsCaption,
    whisperCatch,
    whisperTame,
    whisperFrequency,
    whisperThreshold,
    whisperReduction,
    whisperMix,
    whisperHeld,
    impactShape,
    impactOut,
    impactAttack,
    impactSustain,
    impactMix,
    impactOutput,
    impactCaption,
    dopplerMove,
    dopplerBlend,
    dopplerShift,
    dopplerFine,
    dopplerSpread,
    dopplerMix,
    dopplerCaption,
    reactorCore,
    reactorOut,
    reactorDrive,
    reactorTone,
    reactorDynamics,
    reactorMix,
    reactorOutput,
    reactorCaption,
    arrayWidth,
    arrayOut,
    arrayMix,
    arrayOutput,
    arrayMono,
    arrayWider,
    arrayNarrower,
    arraySame,
    umbilLevels,
    umbilBlend,
    umbilSendGain,
    umbilReturnGain,
    umbilMix,
    umbilOffset,
    umbilPing,
    umbilSend,
    umbilReturn,
    umbilLatency,
    remoteBack,
    remoteTiming,
    remoteReturnGain,
    remoteOffset,
    remotePing,
    remoteMidiOut,
    remoteAudioBack,
    remoteReturn,
    remoteLatency,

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

    // T1-11: the plug-in panel
    plgMidiEffect, plgAddLayer, plgLayerKeys, plgPresets, plgRackPreset, plgVariations, plgChains,
    plgMasteringChain, plgAssistant, plgReset, plgReference, plgHearReference, plgCompare, plgScan,
    plgCancelScan, plgUseInstrument, plgAddFx, plgOpenEditor, plgBypass, plgRename, plgMoveUp, plgMoveDown,
    plgRemove, plgLibrary, plgMidiEffectTip, plgAddLayerTip, plgLayerKeysTip, plgPresetsTip,
    plgRackPresetTip, plgVariationsTip, plgChainsTip, plgMasteringChainTip, plgAssistantTip, plgResetTip,
    plgReferenceTip, plgHearReferenceTip, plgCompareTip, plgRenameTip, plgLiveInputTip, plgLibraryTip,
    plgWetTip, plgOutputsTip, plgSidechainTip, plgCharacterTip, plgStrengthTip, plgTargetTip, plgLoudnessTip,
    plgStereoTip, plgSidechain, plgImpulse, plgOutputs, plgDryWet, plgCustomLoudness, plgStrength,
    plgCompressor, plgIntro, plgLiveSynth, plgLiveTrack, plgLiveRack, plgMid, plgSide, plgLow, plgHigh,
    plgLowMid, plgHighMid, plgInput, plgOutput, plgPatcherOn, plgPatcherOff, plgPatcherShow, plgPatchTo,
    plgSeries, plgNChains, plgMidSide, plgSplit, plgPostFrom, plgAllPre, plgSelector, plgSelectorPos,
    plgChain, plgMoveFx, plgMoveSelected, plgLevel, plgLeft, plgHalfLeft, plgCentre, plgHalfRight, plgRight,
    plgPan, plgMute, plgUpperEdge, plgMuted, plgChainRow, plgLoudness, plgBalanceCentre, plgStereo,
    plgCancels, plgComparing, plgReferenceLoaded, plgHearingRef, plgHearingMix, plgLoadRefFirst, plgBack,
    plgBusFx, plgReturnFx, plgReturnFxLetter, plgMasterFx, plgSlotInstrument, plgSlotMidi, plgSlotLayer,
    plgSlotVelocity, plgSlotLevel, plgSlotLayerFx, plgPostFader, plgUnmapped, plgMovesOne, plgMovesMany,
    plgMacroTip, plgOff, plgKeyPre, plgKeyFrom, plgKeyPost, plgKeyFromPost, plgGroupBuses, plgReturns,
    plgNoneBlocked, plgAllow, plgAllowAll, plgScanStandard, plgScanFolder, plgScanFile, plgRetry, plgRescan,
    plgRecheck, plgBlockedMenu, plgPreflight, plgSandbox, plgSandboxInst, plgStartupScan, plgScanLog,
    plgProblemLog, plgLoadImpulse, plgChamber, plgBlockedPick, plgFxOnly, plgAddLayerFx, plgAddFxTip,
    plgCustom, plgCustomTitle, plgCustomText, plgIntegrated, plgApply, plgCancel, plgBadLoudness, plgBadKeys,
    plgBadVelocity, plgBadLevel, plgBadTranspose, plgLayerHelp, plgLowKey, plgHighKey, plgLowVel, plgHighVel,
    plgLevelPercent, plgTranspose, plgLayerTitle, plgEmpty, plgBypassed, plgKeyedBy, plgABus, plgAReturn,
    plgTrackN, plgAfterFader,
    devStockEffect, devStockInstrument, devResetTip,
    // Alien Ley Lines
    leyTip, leyRing, leyBrightness, leyLowNote, leySpan, leyTuning, leyTuningScale, leyTuningOctaves, leyTuningFifths,
    leyDrift, leyWidth, leyMix, leyHarp, leyHarpTip, leyTemple, leyTempleTip, leyFifth, leyFifthTip, leyFrost, leyFrostTip,
    // Alien Vortex
    vortexTip, vortexDirection, vortexSync, vortexSpeed, vortexShape, vortexFocus, vortexSpiral, vortexStereo,
    vortexMix, vortexUp, vortexDown, vortexPeaks, vortexNotches, vortexFree, vortexBar1, vortexBar2, vortexBar4,
    vortexBar8, vortexBar16, vortexBar32, vortexLift, vortexLiftTip, vortexFall, vortexFallTip, vortexOrbit,
    vortexOrbitTip, vortexSpin, vortexSpinTip,
    // Alien Premonition
    premonitionTip, premonitionLength, premonitionSwell, premonitionOctave, premonitionFeedback, premonitionTone,
    premonitionDuck, premonitionMix, premonitionEighth, premonitionQuarter, premonitionHalf, premonitionBar,
    premonitionBars, premonitionBreath, premonitionBreathTip, premonitionSnare, premonitionSnareTip,
    premonitionTides, premonitionTidesTip, premonitionStar, premonitionStarTip,
    // Alien Doppelganger
    doppelTip, doppelVoice1, doppelVoice2, doppelVoice3, doppelGlide, doppelDrift, doppelLag, doppelSpread,
    doppelTone, doppelMix, doppelOff, doppelDown8, doppelDown7, doppelDown6, doppelDown5, doppelDown4,
    doppelDown3, doppelDown2, doppelDown1, doppelUnison, doppelUp1, doppelUp2, doppelUp3, doppelUp4, doppelUp5,
    doppelUp6, doppelUp7, doppelUp8, doppelTwin, doppelTwinTip, doppelChoir, doppelChoirTip, doppelUnder,
    doppelUnderTip, doppelFlicker, doppelFlickerTip,
    // Alien Afterglow
    afterglowTip, afterglowHold, afterglowBlur, afterglowMelt, afterglowShimmer, afterglowShift, afterglowTilt,
    afterglowWidth, afterglowMix, afterglowDownOctave, afterglowNoShift, afterglowUpFifth, afterglowUpOctave,
    afterglowSunset, afterglowSunsetTip, afterglowVapour, afterglowVapourTip, afterglowCathedral,
    afterglowCathedralTip, afterglowHangar, afterglowHangarTip,
    // Alien Doppelganger's interval names
    doppelFirst, doppelSecond, doppelThird, doppelFourth, doppelFifth, doppelSixth, doppelSeventh, doppelOctave,
    doppelNinth, doppelTenth, doppelEleventh, doppelTwelfth, doppelThirteenth, doppelMinor, doppelMajor, doppelPerfect,
    doppelAugmented, doppelDiminished, doppelNamed, doppelEither, doppelAbove, doppelBelow, doppelRange,
    // REQ-40 chord pads (src/ChordPadsPanel.h)
    menuChordPads, chordPadsTitle, chordPadsKey, chordPadsProjectKey, chordPadsMajor, chordPadsMinor, chordPadsSevenths, chordPadsSmooth, chordPadsSmoothTip, chordPadsKeys, chordPadsKeysTip, chordPadsStrum, chordPadsHumanize, chordPadsHint,
    // REQ-44 chord banks (src/ChordPadsPanel.h)
    chordBankLabel, chordBankTip, chordBankKeyChords, chordBankUnsaved, chordBankSave, chordBankNotSaved, chordBankUnreadable,
    // REQ-42 backing track and hints (src/AssistantPanel.h)
    backingButton, backingTip, backingDone, ideaSafeTip, ideaColourTip, ideaBoldTip,
    // REQ-34 discovery (src/AssistantPanel.h)
    moodDark, moodUplifting, styleAny, styleLabel, circleButton, circleTip, dragMidi, dragMidiTip,
    chordReadoutLabel, chordReadoutTip,
    progressionMine, progressionMenu, progressionMenuTip, progressionSave, progressionFolderOpen, progressionSaved, progressionNotSaved, progressionUnreadable,
    // REQ-43 richer chord ideas (src/AssistantPanel.h)
    ideaPassing, ideaPassingTip, ideaLiftNone, ideaLiftHalf, ideaLiftWhole,
    rollHarmonize, rollHarmonized, rollHarmonizeNothing,
    // Alien Whistler
    whistlerTip, whistlerGlide, whistlerFall, whistlerVibratoRate, whistlerVibratoDepth, whistlerStatic, whistlerColour,
    whistlerAttack, whistlerRelease, whistlerSpace, whistlerUpper, whistlerUpperTip, whistlerSaucer, whistlerSaucerTip,
    whistlerClean, whistlerCleanTip, whistlerLost, whistlerLostTip,
    // Listening Post, Alien Whistler's Field Station face (src/ListeningPostSkin.h)
    postTuned, postFlight, postSignal, postPitchTrace, postEcho,
    // INST-08: factory presets for the stock effects (src/presets/)
    fxpTitle, fxpLoaded, fxpEqLowCutAir, fxpEqLowCutAirTip, fxpEqWarmLows,
    fxpEqWarmLowsTip, fxpEqLessMud, fxpEqLessMudTip, fxpEqPresence, fxpEqPresenceTip, fxpCompVocal,
    fxpCompVocalTip, fxpCompPunch, fxpCompPunchTip, fxpCompGlue, fxpCompGlueTip, fxpCompSmash,
    fxpCompSmashTip, fxpReverbRoom, fxpReverbRoomTip, fxpReverbPlate, fxpReverbPlateTip, fxpReverbHall,
    fxpReverbHallTip, fxpReverbDarkWash, fxpReverbDarkWashTip, fxpDelaySlapback, fxpDelaySlapbackTip, fxpDelayPingPong,
    fxpDelayPingPongTip, fxpDelayDotted, fxpDelayDottedTip, fxpDelayDarkQuarter, fxpDelayDarkQuarterTip, fxpLimiterSafety,
    fxpLimiterSafetyTip, fxpLimiterLoud, fxpLimiterLoudTip, fxpLimiterCatcher, fxpLimiterCatcherTip, fxpGateDrums,
    fxpGateDrumsTip, fxpGateVocal, fxpGateVocalTip, fxpGateChop, fxpGateChopTip, fxpTransientAttack,
    fxpTransientAttackTip, fxpTransientLessRoom, fxpTransientLessRoomTip, fxpTransientFat, fxpTransientFatTip, fxpDeEsserGentle,
    fxpDeEsserGentleTip, fxpDeEsserStrong, fxpDeEsserStrongTip, fxpMultibandMaster, fxpMultibandMasterTip, fxpMultibandLows,
    fxpMultibandLowsTip, fxpMultibandBright, fxpMultibandBrightTip, fxpDrumBusPunchy, fxpDrumBusPunchyTip, fxpDrumBusCrunchy,
    fxpDrumBusCrunchyTip, fxpDrumBusLowEnd, fxpDrumBusLowEndTip, fxpSoftClipShave, fxpSoftClipShaveTip, fxpSoftClipDrums,
    fxpSoftClipDrumsTip, fxpChorusWidener, fxpChorusWidenerTip, fxpChorusEighties, fxpChorusEightiesTip, fxpChorusSwirl,
    fxpChorusSwirlTip, fxpPhaserSlow, fxpPhaserSlowTip, fxpPhaserFunk, fxpPhaserFunkTip, fxpPhaserIntense,
    fxpPhaserIntenseTip, fxpFlangerGentle, fxpFlangerGentleTip, fxpFlangerJet, fxpFlangerJetTip, fxpAutoPanDrift,
    fxpAutoPanDriftTip, fxpAutoPanTremolo, fxpAutoPanTremoloTip, fxpAutoPanPing, fxpAutoPanPingTip, fxpAutoFilterSlow,
    fxpAutoFilterSlowTip, fxpAutoFilterWobble, fxpAutoFilterWobbleTip, fxpAutoFilterRhythm, fxpAutoFilterRhythmTip, fxpRingModRobot,
    fxpRingModRobotTip, fxpRingModBell, fxpRingModBellTip, fxpFreqShiftDetune, fxpFreqShiftDetuneTip, fxpFreqShiftAlien,
    fxpFreqShiftAlienTip, fxpFilterPhone, fxpFilterPhoneTip, fxpFilterNextRoom, fxpFilterNextRoomTip, fxpFilterRumble,
    fxpFilterRumbleTip, fxpSaturatorWarmth, fxpSaturatorWarmthTip, fxpSaturatorTape, fxpSaturatorTapeTip, fxpSaturatorHard,
    fxpSaturatorHardTip, fxpOverdriveEdge, fxpOverdriveEdgeTip, fxpOverdriveCrunch, fxpOverdriveCrunchTip, fxpOverdriveFull,
    fxpOverdriveFullTip, fxpCabinetClean, fxpCabinetCleanTip, fxpCabinetStack, fxpCabinetStackTip, fxpCabinetLead,
    fxpCabinetLeadTip, fxpCrusherTwelve, fxpCrusherTwelveTip, fxpCrusherEight, fxpCrusherEightTip, fxpCrusherLoFi,
    fxpCrusherLoFiTip, fxpVinylOld, fxpVinylOldTip, fxpVinylWarped, fxpVinylWarpedTip, fxpImagerMono,
    fxpImagerMonoTip, fxpImagerWider, fxpImagerWiderTip, fxpImagerExtra, fxpImagerExtraTip, fxpEchoTape,
    fxpEchoTapeTip, fxpEchoDub, fxpEchoDubTip, fxpEchoWobble, fxpEchoWobbleTip, fxpGrainShimmer,
    fxpGrainShimmerTip, fxpGrainCloud, fxpGrainCloudTip, fxpGrainOctave, fxpGrainOctaveTip, fxpBeatRepeatFill,
    fxpBeatRepeatFillTip, fxpBeatRepeatStutter, fxpBeatRepeatStutterTip, fxpBeatRepeatGlitch, fxpBeatRepeatGlitchTip,
    // The standard panel of the new stock devices (src/devices/DeviceEditor.h)
    // INST-08 item H: the synth sounds and built-in MIDI effect chains, in their list order.
    synNameLeadSaw, synNameBassSquare, synNamePluckSine, synNameSubBass, synNameAcidBass, synNameSoftPad,
    synNameStrings, synNameBrass, synNameSquareLead, synNameOrgan, synNameElectricKeys, synNameBell,
    synNameFMElectricPiano, synNameFMBell, synNameFMBass, synNameWTSweepPad, synNameWTDigitalLead,
    synNameWTGrowlBass, synNameMarimba, synNameVibraphone, synNameStruckGlass, synNameHandDrum,
    synNameDrumKick, synNameDrumSnare, synNameDrumClosedHat, synNameDrumOpenHat, synNameDrumClap,
    synNameDrumTom, synNameAdditiveOrgan, synNameAdditiveGlassPad, synNameAdditiveBrightKeys,
    synNameAdditiveHollowLead, synNameNylonGuitar, synNameHarp, synNamePluckedBass, synNameBowedCello,
    synNameMPEBreathPad, synNameMPEFMVoice, synNameMPEBowedSwell, synNameMPEPressLead, synNameMPEMorphPad,
    synNameMPESlideKeys, synNameMPEDualLead, synNameLayerWideSaw, synNameStringPiano, synNameStiffWire,
    synNameDrumRim, synNameDrumCowbell, synNameConcertPiano, synNameMPEBowedViolin, synNamePWMLead,
    synNamePWMBass, synNamePWMPad, synNameUnisonLead, synNameUnisonBass, synNameUnisonPad,
    synNameEDMSupersawLead, synNameEDMPluck, synNameFutureBassChords, synNameTranceGatePad, synNameReeseBass,
    synName808Bass, synNameDeepHouseBass, synNameDonkBass, synNamePopKeys, synNamePopSynthBrass,
    synNameBigRoomKick, synNameTrap808Kick, synNameEDMClap, synNameTrapHat, synNameFM6TinePiano,
    synNameFM6TowerBell, synNameFM6SlapBass, synNameFM6DrawbarOrgan, synNameFM4Brass, mfxNameMajorTriad,
    mfxNameMinor7thStabs, mfxNameOctaveDoubler, mfxNameUpArpeggio116, mfxNameChordArpeggio2Octaves,
    mfxNameKeepInCMinor, mfxNameStaccato, mfxNameLooseAndHuman,
    drumKitButton, drumKitButtonTip, drumKitAcoustic, drumKitEdm, drumKitTrap, drumKitPopHouse, drumKitPercussion,
    drumKitMissing, drumKitFailed, drumKitLoaded,
    clipEditorNotes, clipEditorNotesTip, clipEditorSteps, clipEditorStepsTip, stepsThisClip, stepsLoop, stepsLoopHint,
    stepsBar, stepsPreviousBar, stepsNextBar,
    simpleMode, simpleModeTip,
    // INST-08: the person's own effect presets
    fxpYours, fxpNameHint, fxpSave, fxpSaved, fxpReplaced, fxpDeleted, fxpDeleteTip, fxpDeleteFailed, fxpNoneYet,
    fxpBadName, fxpNothingToSave, fxpWriteFailed,
    // AI-01: the assistant's melody, bass, sound and song layout help (src/AssistantSketchHost.h)
    sketchOpen, sketchOpenTip, sketchTitle, sketchWhat, sketchMelody, sketchBass, sketchSound, sketchSong, sketchAsk, sketchHint,
    sketchSuggest, sketchAnother, sketchApply, sketchLoop, sketchRange, sketchTrack, sketchApplied,
    sketchCommand, sketchMix, sketchCommandHint, sketchAudition, sketchStop, sketchAuditioning, askAssistant,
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
    // T1-11: the plug-in panel
    {Id::plgMidiEffect, "Use as MIDI effect", "Usar como efecto MIDI"},
    {Id::plgAddLayer, "Add as layer", "Añadir como capa"},
    {Id::plgLayerKeys, "Layer keys...", "Teclas de la capa..."},
    {Id::plgPresets, "Presets...", "Presets..."},
    {Id::plgRackPreset, "Rack preset...", "Preset del rack..."},
    {Id::plgVariations, "Variations...", "Variaciones..."},
    {Id::plgChains, "Chains...", "Cadenas..."},
    {Id::plgMasteringChain, "Add mastering chain", "Añadir cadena de máster"},
    {Id::plgAssistant, "Analyse and master", "Analizar y masterizar"},
    {Id::plgReset, "Reset", "Reiniciar"},
    {Id::plgReference, "Reference...", "Referencia..."},
    {Id::plgHearReference, "Hear reference", "Oír referencia"},
    {Id::plgCompare, "Compare without FX", "Comparar sin FX"},
    {Id::plgScan, "Scan plugins...", "Buscar plugins..."},
    {Id::plgCancelScan, "Cancel scan", "Cancelar búsqueda"},
    {Id::plgUseInstrument, "Use instrument", "Usar instrumento"},
    {Id::plgAddFx, "Add FX", "Añadir FX"},
    {Id::plgOpenEditor, "Open editor", "Abrir editor"},
    {Id::plgBypass, "Bypass / enable", "Bypass / activar"},
    {Id::plgRename, "Rename...", "Renombrar..."},
    {Id::plgMoveUp, "Move FX up", "Subir FX"},
    {Id::plgMoveDown, "Move FX down", "Bajar FX"},
    {Id::plgRemove, "Remove", "Quitar"},
    {Id::plgLibrary, "Library", "Biblioteca"},
    {Id::plgMidiEffectTip, "Put the chosen plugin ahead of this track's plugin instrument. It must make MIDI; built-in sounds are not affected.", "Pone el plugin elegido delante del instrumento plugin de esta pista. Debe generar MIDI; los sonidos integrados no se ven afectados."},
    {Id::plgAddLayerTip, "Add the chosen instrument as a layer on this track: it plays the notes in its key range along with the track's instrument, before the FX. A track has up to three layers.", "Añade el instrumento elegido como capa de esta pista: toca las notas de su rango de teclas junto con el instrumento de la pista, antes de los FX. Una pista tiene hasta tres capas."},
    {Id::plgLayerKeysTip, "Choose which keys this layer plays and how loud it is. One Undo step.", "Elige qué teclas toca esta capa y con qué volumen. Un paso de Deshacer."},
    {Id::plgPresetsTip, "Load a preset into the selected effect or plugin: a stock effect's factory presets, or a VST3 plugin's programs and .vstpreset files.", "Carga un preset en el efecto o plugin seleccionado: los presets de fábrica de un efecto integrado, o los programas y archivos .vstpreset de un plugin VST3."},
    {Id::plgRackPresetTip, "Save this rack's effects and its eight macros as a preset file, or a track's whole rack with its instrument and layers; load either in place, as one Undo step.", "Guarda los efectos de este rack y sus ocho macros como preset, o el rack completo de una pista con su instrumento y capas; cárgalos en su sitio, como un paso de Deshacer."},
    {Id::plgVariationsTip, "Keep the eight macros' values as a named variation, recall one, or randomize the macros that move something. Each is one Undo step.", "Guarda los valores de las ocho macros como variación con nombre, recupera una o aleatoriza las macros que mueven algo. Cada acción es un paso de Deshacer."},
    {Id::plgChainsTip, "Split this rack's FX into up to four parallel chains (for example a dry path beside a saturated one). Set each chain's level, pan and mute, move the selected FX between chains, or crossfade the chains with a selector. Each change is one Undo step.", "Divide los FX del rack en hasta cuatro cadenas paralelas (por ejemplo, una seca junto a una saturada). Ajusta el nivel, panorama y silencio de cada cadena, mueve el FX seleccionado entre ellas o haz un fundido entre cadenas con un selector. Cada cambio es un paso de Deshacer."},
    {Id::plgMasteringChainTip, "Choose an editable EQ, compressor and limiter preset to append to Master FX. One Undo removes the chain.", "Elige un preset editable de EQ, compresor y limitador para añadirlo a los FX del máster. Un Deshacer quita la cadena."},
    {Id::plgAssistantTip, "Listen to the Song before Master FX, then add Alien EQ, Alien Compressor and Alien Limiter set from what it hears: small EQ moves toward the chosen target's broad balance and limiter gain toward its loudness. A starting point to adjust by ear. One Undo removes the chain.", "Escucha la canción antes de los FX del máster y añade Alien EQ, Alien Compressor y Alien Limiter ajustados a lo que oye: pequeños cambios de EQ hacia el balance del objetivo elegido y ganancia del limitador hacia su sonoridad. Un punto de partida para afinar de oído. Un Deshacer quita la cadena."},
    {Id::plgResetTip, "Start the integrated loudness again, for example before playing the whole song.", "Vuelve a empezar la sonoridad integrada, por ejemplo antes de reproducir toda la canción."},
    {Id::plgReferenceTip, "Load a finished song to compare your mix with, match its loudness to the target, or remove it. The project remembers which file you chose.", "Carga una canción terminada para comparar tu mezcla, iguala su sonoridad al objetivo o quítala. El proyecto recuerda qué archivo elegiste."},
    {Id::plgHearReferenceTip, "While the transport plays, hear the reference instead of your mix, at the same moment of the song. Click again to hear the mix.", "Mientras suena el transporte, oye la referencia en vez de tu mezcla, en el mismo momento de la canción. Haz clic otra vez para oír la mezcla."},
    {Id::plgCompareTip, "While the transport plays, hear the mix before Master FX, turned to the same loudness as after them, so you hear what the chain does to the sound rather than to the level. Click again to hear Master FX.", "Mientras suena el transporte, oye la mezcla antes de los FX del máster, con la misma sonoridad que después, para oír qué le hace la cadena al sonido y no al nivel. Haz clic otra vez para oír los FX del máster."},
    {Id::plgRenameTip, "Give this plugin a name of your own, shown in this rack and in messages about it. Leave it empty to use the plugin's own name.", "Ponle a este plugin un nombre propio, que se muestra en este rack y en los mensajes sobre él. Déjalo vacío para usar el nombre del plugin."},
    {Id::plgLiveInputTip, "Hardware MIDI, typing keyboard and on-screen piano. Recording uses its armed track.", "MIDI por hardware, teclado del ordenador y piano en pantalla. La grabación usa su pista armada."},
    {Id::plgLibraryTip, "One list of every plugin file with its state, the folders that are searched for plugins, and what to do about each one.", "Una sola lista de todos los archivos de plugin con su estado, las carpetas donde se buscan y qué hacer con cada uno."},
    {Id::plgWetTip, "Blend the dry input with the effect output. The host delays the dry signal to keep them aligned.", "Mezcla la entrada seca con la salida del efecto. El host retrasa la señal seca para mantenerlas alineadas."},
    {Id::plgOutputsTip, "Route a plugin auxiliary output to a dedicated Session mixer track.", "Envía una salida auxiliar del plugin a una pista propia del mezclador de Sesión."},
    {Id::plgSidechainTip, "Key this effect from another track: a compressor then ducks this sound whenever that track plays (for example a bass ducking to the kick).", "Controla este efecto desde otra pista: un compresor reduce este sonido cada vez que suena esa pista (por ejemplo, un bajo que cede ante el bombo)."},
    {Id::plgCharacterTip, "How the compressor Analyse and master adds behaves: gentle glue, barely there, or more punch.", "Cómo se comporta el compresor que añade Analizar y masterizar: pegamento suave, casi imperceptible o con más pegada."},
    {Id::plgStrengthTip, "How far Analyse and master moves toward the target. Light moves the EQ less and closes half of the loudness gap; Strong moves the EQ more.", "Cuánto acerca Analizar y masterizar al objetivo. Suave mueve menos la EQ y cierra la mitad de la diferencia de sonoridad; Fuerte mueve más la EQ."},
    {Id::plgTargetTip, "What Analyse and master leans toward: the loudness the limiter's gain aims for and the broad tonal balance the EQ moves toward. These are starting points, not measured genre curves.", "Hacia qué tiende Analizar y masterizar: la sonoridad que busca la ganancia del limitador y el balance tonal hacia el que se mueve la EQ. Son puntos de partida, no curvas medidas por género."},
    {Id::plgLoudnessTip, "The Master output's loudness (ITU-R BS.1770): momentary over 400 ms, short-term over 3 s, and integrated since the last reset. Streaming services aim for about -14 LUFS integrated.", "La sonoridad de la salida del máster (ITU-R BS.1770): momentánea en 400 ms, a corto plazo en 3 s e integrada desde el último reinicio. Las plataformas de streaming buscan unos -14 LUFS integrados."},
    {Id::plgStereoTip, "Correlation: +1 is mono, 0 unrelated, below 0 parts of the mix cancel when played in mono. Width: the side signal's share. Balance: how much louder the left is than the right.", "Correlación: +1 es mono, 0 sin relación, por debajo de 0 partes de la mezcla se cancelan en mono. Anchura: la parte de la señal lateral. Balance: cuánto más fuerte está la izquierda que la derecha."},
    {Id::plgSidechain, "Sidechain...", "Sidechain..."},
    {Id::plgImpulse, "Impulse response…", "Respuesta al impulso…"},
    {Id::plgOutputs, "Outputs...", "Salidas..."},
    {Id::plgDryWet, "Dry/Wet", "Seco/Húmedo"},
    {Id::plgCustomLoudness, "Custom loudness...", "Sonoridad personalizada..."},
    {Id::plgStrength, "Strength: %1", "Intensidad: %1"},
    {Id::plgCompressor, "Compressor: %1", "Compresor: %1"},
    {Id::plgIntro, "Pick a destination and add one of Alien Studio's stock effects (EQ, compressor, saturator, reverb, delay, limiter, filter), or scan a 64-bit .vst3 bundle for an instrument or FX. Choose a Live MIDI destination below to play an instrument with your MIDI controller or piano keyboard.", "Elige un destino y añade un efecto integrado de Alien Studio (EQ, compresor, saturador, reverb, delay, limitador, filtro), o busca un paquete .vst3 de 64 bits para un instrumento o FX. Elige abajo un destino MIDI en directo para tocar un instrumento con tu controlador o teclado MIDI."},
    {Id::plgLiveSynth, "Live MIDI: standalone synth", "MIDI en directo: sinte independiente"},
    {Id::plgLiveTrack, "Live MIDI: %1", "MIDI en directo: %1"},
    {Id::plgLiveRack, "Live MIDI: Channel Rack %1: %2", "MIDI en directo: Channel Rack %1: %2"},
    {Id::plgMid, "Mid", "Centro"},
    {Id::plgSide, "Side", "Lados"},
    {Id::plgLow, "Low", "Graves"},
    {Id::plgHigh, "High", "Agudos"},
    {Id::plgLowMid, "Low-mid", "Medios graves"},
    {Id::plgHighMid, "High-mid", "Medios agudos"},
    {Id::plgInput, "Input", "Entrada"},
    {Id::plgOutput, "Output", "Salida"},
    {Id::plgPatcherOn, "Patcher on", "Patcher activo"},
    {Id::plgPatcherOff, "Patcher off (turn on)", "Patcher apagado (activar)"},
    {Id::plgPatcherShow, "Show the Patcher view...", "Mostrar la vista Patcher..."},
    {Id::plgPatchTo, "%1 to", "%1 a"},
    {Id::plgSeries, "No parallel chains (series)", "Sin cadenas paralelas (en serie)"},
    {Id::plgNChains, "%1 parallel chains", "%1 cadenas paralelas"},
    {Id::plgMidSide, "Mid / Side chains (2)", "Cadenas Centro / Lados (2)"},
    {Id::plgSplit, "Frequency split, %1 bands", "División por frecuencia, %1 bandas"},
    {Id::plgPostFrom, "Run FX %1 and after post-fader", "FX %1 y siguientes después del fader"},
    {Id::plgAllPre, "Run every FX pre-fader", "Todos los FX antes del fader"},
    {Id::plgSelector, "Chain selector", "Selector de cadenas"},
    {Id::plgSelectorPos, "Selector position", "Posición del selector"},
    {Id::plgChain, "Chain %1", "Cadena %1"},
    {Id::plgMoveFx, "Move FX %1 to chain", "Mover FX %1 a la cadena"},
    {Id::plgMoveSelected, "Move the selected FX to chain", "Mover el FX seleccionado a la cadena"},
    {Id::plgLevel, "Level", "Nivel"},
    {Id::plgLeft, "Left", "Izquierda"},
    {Id::plgHalfLeft, "Half left", "Media izquierda"},
    {Id::plgCentre, "Centre", "Centro"},
    {Id::plgHalfRight, "Half right", "Media derecha"},
    {Id::plgRight, "Right", "Derecha"},
    {Id::plgPan, "Pan", "Panorama"},
    {Id::plgMute, "Mute", "Silenciar"},
    {Id::plgUpperEdge, "Upper edge", "Límite superior"},
    {Id::plgMuted, " (muted)", " (silenciada)"},
    {Id::plgChainRow, "Chain %1 - %2 FX", "Cadena %1 - %2 FX"},
    {Id::plgLoudness, "Loudness   M %1   S %2   I %3 LUFS", "Sonoridad   M %1   C %2   I %3 LUFS"},
    {Id::plgBalanceCentre, "centre", "centro"},
    {Id::plgStereo, "Stereo   correlation %1   width %2   balance %3", "Estéreo   correlación %1   anchura %2   balance %3"},
    {Id::plgCancels, "   (cancels in mono)", "   (se cancela en mono)"},
    {Id::plgComparing, "Comparing (%1 dB)", "Comparando (%1 dB)"},
    {Id::plgReferenceLoaded, "Reference (loaded)...", "Referencia (cargada)..."},
    {Id::plgHearingRef, "Hearing the reference: %1", "Oyendo la referencia: %1"},
    {Id::plgHearingMix, "Hearing the mix. Reference: %1", "Oyendo la mezcla. Referencia: %1"},
    {Id::plgLoadRefFirst, "Load a reference first, from Reference...", "Carga primero una referencia, desde Referencia..."},
    {Id::plgBack, "Back to plugins", "Volver a plugins"},
    {Id::plgBusFx, "%1 FX (bus)", "FX de %1 (bus)"},
    {Id::plgReturnFx, "%1 FX", "FX de %1"},
    {Id::plgReturnFxLetter, "%1 FX (return %2)", "FX de %1 (retorno %2)"},
    {Id::plgMasterFx, "Master FX", "FX del máster"},
    {Id::plgSlotInstrument, "Instrument: %1", "Instrumento: %1"},
    {Id::plgSlotMidi, "MIDI effect: %1", "Efecto MIDI: %1"},
    {Id::plgSlotLayer, "Layer %1 (keys %2 to %3", "Capa %1 (teclas %2 a %3"},
    {Id::plgSlotVelocity, ", velocity %1 to %2", ", velocidad %1 a %2"},
    {Id::plgSlotLevel, ", level %1%): ", ", nivel %1 %): "},
    {Id::plgSlotLayerFx, "    Layer %1 FX %2: %3", "    Capa %1 FX %2: %3"},
    {Id::plgPostFader, " (post-fader)", " (post-fader)"},
    {Id::plgUnmapped, "Not mapped yet: click its name to choose the parameters it moves.", "Sin asignar: haz clic en su nombre para elegir los parámetros que mueve."},
    {Id::plgMovesOne, "Moves 1 parameter. Click its name to change them.", "Mueve 1 parámetro. Haz clic en su nombre para cambiarlo."},
    {Id::plgMovesMany, "Moves %1 parameters. Click its name to change them.", "Mueve %1 parámetros. Haz clic en su nombre para cambiarlos."},
    {Id::plgMacroTip, "%1: rename it, or choose which plugin parameters it moves.", "%1: cámbiale el nombre o elige qué parámetros de plugin mueve."},
    {Id::plgOff, "Off", "No"},
    {Id::plgKeyPre, "Tracks, before their FX", "Pistas, antes de sus FX"},
    {Id::plgKeyFrom, "Key from %1", "Señal de %1"},
    {Id::plgKeyPost, "Tracks, after their faders", "Pistas, después de sus faders"},
    {Id::plgKeyFromPost, "Key from %1 (after its fader)", "Señal de %1 (tras su fader)"},
    {Id::plgGroupBuses, "Group buses", "Buses de grupo"},
    {Id::plgReturns, "Returns", "Retornos"},
    {Id::plgNoneBlocked, "No plugin is blocked", "No hay plugins bloqueados"},
    {Id::plgAllow, "Allow %1 to load again", "Permitir que %1 vuelva a cargarse"},
    {Id::plgAllowAll, "Allow all of them again", "Volver a permitirlos todos"},
    {Id::plgScanStandard, "Scan the standard plugin folders", "Buscar en las carpetas estándar de plugins"},
    {Id::plgScanFolder, "Scan a folder (including subfolders)...", "Buscar en una carpeta (y subcarpetas)..."},
    {Id::plgScanFile, "Add a single plugin file...", "Añadir un archivo de plugin..."},
    {Id::plgRetry, "Retry plugins that failed", "Reintentar los plugins que fallaron"},
    {Id::plgRescan, "Rescan everything", "Volver a buscar todo"},
    {Id::plgRecheck, "Re-check plugins the safety check blocked", "Revisar de nuevo los plugins bloqueados por la comprobación"},
    {Id::plgBlockedMenu, "Blocked plugins (crashed while playing)", "Plugins bloqueados (fallaron al sonar)"},
    {Id::plgPreflight, "Check plugins before loading them (recommended)", "Comprobar los plugins antes de cargarlos (recomendado)"},
    {Id::plgSandbox, "Run effect plugins in a separate process (experimental)", "Ejecutar los efectos en un proceso aparte (experimental)"},
    {Id::plgSandboxInst, "Run instrument plugins in a separate process (experimental, stereo output only)", "Ejecutar los instrumentos en un proceso aparte (experimental, solo salida estéreo)"},
    {Id::plgStartupScan, "Look for new plugins when Alien Studio starts", "Buscar plugins nuevos al abrir Alien Studio"},
    {Id::plgScanLog, "Show the last scan log", "Ver el registro de la última búsqueda"},
    {Id::plgProblemLog, "Show the plugin problem log", "Ver el registro de problemas de plugins"},
    {Id::plgLoadImpulse, "Load WAV impulse response…", "Cargar respuesta al impulso WAV…"},
    {Id::plgChamber, "Use built-in chamber", "Usar la cámara integrada"},
    {Id::plgBlockedPick, "%1 is blocked because it crashed earlier. Allow it again from Scan plugins > Blocked plugins.", "%1 está bloqueado porque falló antes. Vuelve a permitirlo en Buscar plugins > Plugins bloqueados."},
    {Id::plgFxOnly, "Master FX, returns and buses take effects only. Choose a track to use an instrument.", "Los FX del máster, retornos y buses solo admiten efectos. Elige una pista para usar un instrumento."},
    {Id::plgAddLayerFx, "Add the chosen effect to layer %1's own FX, which only that layer plays through.", "Añade el efecto elegido a los FX propios de la capa %1, por los que solo pasa esa capa."},
    {Id::plgAddFxTip, "Add the chosen effect at the end of this rack's FX.", "Añade el efecto elegido al final de los FX de este rack."},
    {Id::plgCustom, "Custom (%1 LUFS)", "Personalizado (%1 LUFS)"},
    {Id::plgCustomTitle, "Custom mastering loudness", "Sonoridad de máster personalizada"},
    {Id::plgCustomText, "Enter a target between -30 and -6 LUFS. The current tonal balance is kept.", "Escribe un objetivo entre -30 y -6 LUFS. Se mantiene el balance tonal actual."},
    {Id::plgIntegrated, "Integrated LUFS", "LUFS integrados"},
    {Id::plgApply, "Apply", "Aplicar"},
    {Id::plgCancel, "Cancel", "Cancelar"},
    {Id::plgBadLoudness, "Enter a loudness target between -30 and -6 LUFS.", "Escribe un objetivo de sonoridad entre -30 y -6 LUFS."},
    {Id::plgBadKeys, "A layer plays MIDI notes 0 to 127, its lowest key first.", "Una capa toca las notas MIDI de 0 a 127, primero la más grave."},
    {Id::plgBadVelocity, "A layer plays velocities 1 to 127, its lowest first.", "Una capa toca velocidades de 1 a 127, primero la menor."},
    {Id::plgBadLevel, "A layer's level is from 0 to 400%.", "El nivel de una capa va de 0 a 400 %."},
    {Id::plgBadTranspose, "A layer is transposed by -24 to +24 semitones.", "Una capa se transpone de -24 a +24 semitonos."},
    {Id::plgLayerHelp, "Which MIDI notes this layer plays (0 to 127; middle C is 60), how hard they must be struck (velocity 1 to 127) and its level (100% is as loud as it plays alone).", "Qué notas MIDI toca esta capa (0 a 127; el do central es 60), con qué fuerza hay que tocarlas (velocidad 1 a 127) y su nivel (100 % es como suena sola)."},
    {Id::plgLowKey, "Lowest key", "Tecla más grave"},
    {Id::plgHighKey, "Highest key", "Tecla más aguda"},
    {Id::plgLowVel, "Lowest velocity", "Velocidad mínima"},
    {Id::plgHighVel, "Highest velocity", "Velocidad máxima"},
    {Id::plgLevelPercent, "Level (%)", "Nivel (%)"},
    {Id::plgTranspose, "Transpose (semitones, -24 to +24)", "Transposición (semitonos, -24 a +24)"},
    {Id::plgLayerTitle, "Layer %1 keys, velocities and level", "Capa %1: teclas, velocidades y nivel"},
    {Id::plgEmpty, "Empty", "Vacío"},
    {Id::plgBypassed, "bypassed", "en bypass"},
    {Id::plgKeyedBy, "keyed by %1", "señal de %1"},
    {Id::plgABus, "a bus", "un bus"},
    {Id::plgAReturn, "a return", "un retorno"},
    {Id::plgTrackN, "Track %1", "Pista %1"},
    {Id::plgAfterFader, "%1 after its fader", "%1 tras su fader"},
    {Id::devStockEffect, "Stock effect", "Efecto integrado"},
    {Id::devStockInstrument, "Stock instrument", "Instrumento integrado"},
    {Id::devResetTip, "%1: double-click to reset", "%1: doble clic para restablecer"},
    {Id::leyTip, "Strings tuned to the song's scale ring along with what you play into them.", "Cuerdas afinadas en la escala de la canción resuenan con lo que tocas."},
    {Id::leyRing, "Ring", "Resonancia"},
    {Id::leyBrightness, "Brightness", "Brillo"},
    {Id::leyLowNote, "Low note", "Nota grave"},
    {Id::leySpan, "Span", "Extensión"},
    {Id::leyTuning, "Tuning", "Afinación"},
    {Id::leyTuningScale, "Project scale", "Escala del proyecto"},
    {Id::leyTuningOctaves, "Octaves", "Octavas"},
    {Id::leyTuningFifths, "Fifths", "Quintas"},
    {Id::leyDrift, "Drift", "Deriva"},
    {Id::leyWidth, "Width", "Amplitud"},
    {Id::leyMix, "Mix", "Mezcla"},
    {Id::leyHarp, "Harp Behind the Drums", "Arpa tras la batería"},
    {Id::leyHarpTip, "A short, bright halo under a drum loop.", "Un halo corto y brillante bajo un loop de batería."},
    {Id::leyTemple, "Temple Floor", "Suelo del templo"},
    {Id::leyTempleTip, "Long, low and dark.", "Largo, grave y oscuro."},
    {Id::leyFifth, "Fifth Gate", "Puerta de quintas"},
    {Id::leyFifthTip, "Open fifths on the root of the song.", "Quintas abiertas sobre la tónica de la canción."},
    {Id::leyFrost, "Frost Strings", "Cuerdas de escarcha"},
    {Id::leyFrostTip, "High, bright and slowly drifting.", "Agudas, brillantes y en lenta deriva."},
    {Id::vortexTip, "A sweep that keeps climbing or sinking and never arrives.", "Un barrido que sube o baja sin fin y nunca llega."},
    {Id::vortexDirection, "Direction", "Dirección"},
    {Id::vortexSync, "Sync", "Sincronía"},
    {Id::vortexSpeed, "Speed", "Velocidad"},
    {Id::vortexShape, "Shape", "Forma"},
    {Id::vortexFocus, "Focus", "Foco"},
    {Id::vortexSpiral, "Spiral", "Espiral"},
    {Id::vortexStereo, "Stereo offset", "Desfase estéreo"},
    {Id::vortexMix, "Mix", "Mezcla"},
    {Id::vortexUp, "Up", "Arriba"},
    {Id::vortexDown, "Down", "Abajo"},
    {Id::vortexPeaks, "Peaks", "Picos"},
    {Id::vortexNotches, "Notches", "Muescas"},
    {Id::vortexFree, "Free", "Libre"},
    {Id::vortexBar1, "1 bar", "1 compás"},
    {Id::vortexBar2, "2 bars", "2 compases"},
    {Id::vortexBar4, "4 bars", "4 compases"},
    {Id::vortexBar8, "8 bars", "8 compases"},
    {Id::vortexBar16, "16 bars", "16 compases"},
    {Id::vortexBar32, "32 bars", "32 compases"},
    {Id::vortexLift, "Endless Lift", "Ascenso sin fin"},
    {Id::vortexLiftTip, "Rises over eight bars, for a build-up.", "Sube durante ocho compases, para una subida."},
    {Id::vortexFall, "Falling In", "Caída"},
    {Id::vortexFallTip, "Falls, with echoes that fall again.", "Cae, con ecos que vuelven a caer."},
    {Id::vortexOrbit, "Slow Orbit", "Órbita lenta"},
    {Id::vortexOrbitTip, "Very slow notches under a pad.", "Muescas muy lentas bajo un pad."},
    {Id::vortexSpin, "Saucer Spin", "Giro del platillo"},
    {Id::vortexSpinTip, "Fast and wide.", "Rápido y amplio."},
    {Id::premonitionTip, "What you just played comes back backwards, swelling into the next beat.", "Lo que acabas de tocar vuelve al revés y crece hasta el siguiente pulso."},
    {Id::premonitionLength, "Length", "Duración"},
    {Id::premonitionSwell, "Swell", "Crecida"},
    {Id::premonitionOctave, "Octave", "Octava"},
    {Id::premonitionFeedback, "Feedback", "Realimentación"},
    {Id::premonitionTone, "Tone", "Tono"},
    {Id::premonitionDuck, "Duck", "Atenuación"},
    {Id::premonitionMix, "Mix", "Mezcla"},
    {Id::premonitionEighth, "1/8", "1/8"},
    {Id::premonitionQuarter, "1/4", "1/4"},
    {Id::premonitionHalf, "1/2", "1/2"},
    {Id::premonitionBar, "1 bar", "1 compás"},
    {Id::premonitionBars, "2 bars", "2 compases"},
    {Id::premonitionBreath, "Breath Before", "Aliento previo"},
    {Id::premonitionBreathTip, "Half-bar swells that step aside for a voice.", "Crecidas de medio compás que dejan paso a una voz."},
    {Id::premonitionSnare, "Snare Omen", "Presagio de caja"},
    {Id::premonitionSnareTip, "A sharp swell into each snare.", "Una crecida brusca antes de cada caja."},
    {Id::premonitionTides, "Tides", "Mareas"},
    {Id::premonitionTidesTip, "Long swells that stack.", "Crecidas largas que se acumulan."},
    {Id::premonitionStar, "Star Echo", "Eco estelar"},
    {Id::premonitionStarTip, "A bar back, with an octave above.", "Un compás atrás, con una octava por encima."},
    {Id::doppelTip, "Harmony voices in the song's scale. For one note at a time, between 70 Hz and 1 kHz.", "Voces en la escala de la canción. Para una sola nota a la vez, entre 70 Hz y 1 kHz."},
    {Id::doppelVoice1, "Voice 1", "Voz 1"},
    {Id::doppelVoice2, "Voice 2", "Voz 2"},
    {Id::doppelVoice3, "Voice 3", "Voz 3"},
    {Id::doppelGlide, "Glide", "Deslizamiento"},
    {Id::doppelDrift, "Drift", "Deriva"},
    {Id::doppelLag, "Lag", "Retraso"},
    {Id::doppelSpread, "Spread", "Apertura"},
    {Id::doppelTone, "Tone", "Tono"},
    {Id::doppelMix, "Mix", "Mezcla"},
    {Id::doppelOff, "Off", "No"},
    {Id::doppelDown8, "-8", "-8"},
    {Id::doppelDown7, "-7", "-7"},
    {Id::doppelDown6, "-6", "-6"},
    {Id::doppelDown5, "-5", "-5"},
    {Id::doppelDown4, "-4", "-4"},
    {Id::doppelDown3, "-3", "-3"},
    {Id::doppelDown2, "-2", "-2"},
    {Id::doppelDown1, "-1", "-1"},
    {Id::doppelUnison, "0", "0"},
    {Id::doppelUp1, "+1", "+1"},
    {Id::doppelUp2, "+2", "+2"},
    {Id::doppelUp3, "+3", "+3"},
    {Id::doppelUp4, "+4", "+4"},
    {Id::doppelUp5, "+5", "+5"},
    {Id::doppelUp6, "+6", "+6"},
    {Id::doppelUp7, "+7", "+7"},
    {Id::doppelUp8, "+8", "+8"},
    {Id::doppelTwin, "Twin from Elsewhere", "Gemelo de otra parte"},
    {Id::doppelTwinTip, "One voice a third above.", "Una voz una tercera por encima."},
    {Id::doppelChoir, "Ghost Choir", "Coro fantasma"},
    {Id::doppelChoirTip, "A third and a fifth above and an octave below, wide.", "Tercera y quinta arriba y octava abajo, amplio."},
    {Id::doppelUnder, "Under the Floor", "Bajo el suelo"},
    {Id::doppelUnderTip, "Dark voices an octave and a fifth down.", "Voces oscuras una octava y una quinta abajo."},
    {Id::doppelFlicker, "Flicker", "Parpadeo"},
    {Id::doppelFlickerTip, "Late, unsteady voices.", "Voces tardías e inestables."},
    {Id::afterglowTip, "Hold a moment of sound as an endless pad, or leave a long blur behind it.", "Retiene un instante de sonido como un pad sin fin, o deja una larga estela."},
    {Id::afterglowHold, "Hold", "Retener"},
    {Id::afterglowBlur, "Blur", "Desenfoque"},
    {Id::afterglowMelt, "Melt", "Derretido"},
    {Id::afterglowShimmer, "Shimmer", "Destello"},
    {Id::afterglowShift, "Shift", "Transposición"},
    {Id::afterglowTilt, "Tilt", "Inclinación"},
    {Id::afterglowWidth, "Width", "Amplitud"},
    {Id::afterglowMix, "Mix", "Mezcla"},
    {Id::afterglowDownOctave, "Octave down", "Una octava abajo"},
    {Id::afterglowNoShift, "No shift", "Sin transponer"},
    {Id::afterglowUpFifth, "Fifth up", "Una quinta arriba"},
    {Id::afterglowUpOctave, "Octave up", "Una octava arriba"},
    {Id::afterglowSunset, "Hold the Sunset", "Retén el atardecer"},
    {Id::afterglowSunsetTip, "Warm. Press Hold on the chord you want.", "Cálido. Pulsa Retener en el acorde que quieras."},
    {Id::afterglowVapour, "Vapour Trail", "Estela de vapor"},
    {Id::afterglowVapourTip, "A flowing blur behind everything.", "Una estela que fluye tras todo."},
    {Id::afterglowCathedral, "Ice Cathedral", "Catedral de hielo"},
    {Id::afterglowCathedralTip, "Bright and an octave up.", "Brillante y una octava arriba."},
    {Id::afterglowHangar, "Low Hum from the Hangar", "Zumbido del hangar"},
    {Id::afterglowHangarTip, "Dark, an octave down, slowly melting.", "Oscuro, una octava abajo, derritiéndose."},
    {Id::doppelFirst, "unison", "unísono"},
    {Id::doppelSecond, "second", "segunda"},
    {Id::doppelThird, "third", "tercera"},
    {Id::doppelFourth, "fourth", "cuarta"},
    {Id::doppelFifth, "fifth", "quinta"},
    {Id::doppelSixth, "sixth", "sexta"},
    {Id::doppelSeventh, "seventh", "séptima"},
    {Id::doppelOctave, "octave", "octava"},
    {Id::doppelNinth, "ninth", "novena"},
    {Id::doppelTenth, "tenth", "décima"},
    {Id::doppelEleventh, "eleventh", "undécima"},
    {Id::doppelTwelfth, "twelfth", "duodécima"},
    {Id::doppelThirteenth, "thirteenth", "decimotercera"},
    {Id::doppelMinor, "minor", "menor"},
    {Id::doppelMajor, "major", "mayor"},
    {Id::doppelPerfect, "perfect", "justa"},
    {Id::doppelAugmented, "augmented", "aumentada"},
    {Id::doppelDiminished, "diminished", "disminuida"},
    {Id::doppelNamed, "%1 %2", "%2 %1"},
    {Id::doppelEither, "%1 or %2", "%1 o %2"},
    {Id::doppelAbove, "%1 up", "%1 arriba"},
    {Id::doppelBelow, "%1 down", "%1 abajo"},
    {Id::doppelRange, "%1 to %2 semitones", "de %1 a %2 semitonos"},
    {Id::menuChordPads, "Chord pads...", "Pads de acordes..."},
    {Id::chordPadsTitle, "Chord pads", "Pads de acordes"},
    {Id::chordPadsKey, "Key", "Tonalidad"},
    {Id::chordPadsProjectKey, "Project key", "Tonalidad del proyecto"},
    {Id::chordPadsMajor, "major", "mayor"},
    {Id::chordPadsMinor, "minor", "menor"},
    {Id::chordPadsSevenths, "7th chords", "Acordes de 7.ª"},
    {Id::chordPadsSmooth, "Smooth voicing", "Enlace suave"},
    {Id::chordPadsSmoothTip, "Plays each chord close to the one before it.", "Toca cada acorde cerca del anterior."},
    {Id::chordPadsKeys, "One key plays a chord", "Una tecla toca un acorde"},
    {Id::chordPadsKeysTip, "While this window is open, one note from a MIDI controller or the typing keyboard plays the chord of the key on it.", "Mientras esta ventana está abierta, una nota de un controlador MIDI o del teclado toca el acorde de la tonalidad en ella."},
    {Id::chordPadsStrum, "Strum", "Rasgueo"},
    {Id::chordPadsHumanize, "Humanize", "Humanizar"},
    {Id::chordPadsHint, "Click a pad or press 1 to 7. Record a clip to keep what you play.", "Haz clic en un pad o pulsa 1 a 7. Graba un clip para conservar lo que tocas."},
    {Id::chordBankLabel, "Bank", "Banco"},
    {Id::chordBankTip, "Which chords the pads play. Right-click a pad to give it another chord.", "Qué acordes tocan los pads. Haz clic derecho en un pad para darle otro acorde."},
    {Id::chordBankKeyChords, "Chords of the key", "Acordes de la tonalidad"},
    {Id::chordBankUnsaved, "Own chords, not saved", "Acordes propios, sin guardar"},
    {Id::chordBankSave, "Save bank", "Guardar banco"},
    {Id::chordBankNotSaved, "The chord bank could not be saved.", "No se pudo guardar el banco de acordes."},
    {Id::chordBankUnreadable, "That file is not a chord bank this version can read.", "Ese archivo no es un banco de acordes que esta versión pueda leer."},
    {Id::backingButton, "Add backing track", "Añadir acompañamiento"},
    {Id::backingTip, "Puts this row on the chord track with drums, bass and keys on new tracks. One Undo removes it all.", "Pone esta fila en la pista de acordes con batería, bajo y teclas en pistas nuevas. Un solo Deshacer lo quita todo."},
    {Id::backingDone, "Added the chords with drums, bass and keys. Press Play to hear them.", "Añadidos los acordes con batería, bajo y teclas. Pulsa Reproducir para oírlos."},
    {Id::ideaSafeTip, "Safe: plain chords that belong to the key.", "Seguro: acordes sencillos propios de la tonalidad."},
    {Id::ideaColourTip, "Colour: richer chords of the key, such as 7ths.", "Color: acordes más ricos de la tonalidad, como las séptimas."},
    {Id::ideaBoldTip, "Bold: at least one chord borrowed from outside the key.", "Atrevido: al menos un acorde de fuera de la tonalidad."},
    {Id::moodDark, "Dark", "Oscuro"},
    {Id::moodUplifting, "Uplifting", "Animado"},
    {Id::styleAny, "Any", "Cualquiera"},
    {Id::styleLabel, "Style", "Estilo"},
    {Id::circleButton, "Circle", "Círculo"},
    {Id::circleTip, "The circle of fifths for this key. Click a chord to hear it.", "El círculo de quintas de esta tonalidad. Haz clic en un acorde para oírlo."},
    {Id::dragMidi, "Drag MIDI", "Arrastrar MIDI"},
    {Id::dragMidiTip, "Drag this onto the Piano Roll or into another program to copy the row as notes.", "Arrástralo al Piano Roll o a otro programa para copiar la fila como notas."},
    {Id::chordReadoutLabel, "Chord", "Acorde"},
    {Id::chordReadoutTip, "The chord you are playing, and its Roman numeral in the project key.", "El acorde que estás tocando y su número romano en la tonalidad del proyecto."},
    {Id::progressionMine, "Mine", "Mías"},
    {Id::progressionMenu, "My progressions", "Mis progresiones"},
    {Id::progressionMenuTip, "Save the row you are looking at, or bring back one you saved, moved to this key.", "Guarda la fila que estás viendo o recupera una guardada, llevada a esta tonalidad."},
    {Id::progressionSave, "Save this row", "Guardar esta fila"},
    {Id::progressionFolderOpen, "Open the folder (to share files)", "Abrir la carpeta (para compartir archivos)"},
    {Id::progressionSaved, "Saved:", "Guardada:"},
    {Id::progressionNotSaved, "The progression could not be saved.", "No se pudo guardar la progresión."},
    {Id::progressionUnreadable, "That file is not a progression this version can read.", "Ese archivo no es una progresión que esta versión pueda leer."},
    {Id::ideaPassing, "Passing chords", "Acordes de paso"},
    {Id::ideaPassingTip, "Two chords in a bar: a short chord leads into the next one.", "Dos acordes por compás: un acorde breve lleva al siguiente."},
    {Id::ideaLiftNone, "Same key", "Misma tonalidad"},
    {Id::ideaLiftHalf, "Key up a half step", "Subir medio tono"},
    {Id::ideaLiftWhole, "Key up a whole step", "Subir un tono"},
    {Id::rollHarmonize, "Add chords under the selected notes", "Añadir acordes bajo las notas seleccionadas"},
    {Id::rollHarmonized, "Added one chord for each bar of the melody.", "Se añadió un acorde por cada compás de la melodía."},
    {Id::rollHarmonizeNothing, "No changes: the chords do not fit in this clip.", "Sin cambios: los acordes no caben en este clip."},
    {Id::whistlerTip, "A gliding one-voice lead: overlap two notes to slide between them.", "Solista de una voz que se desliza: solapa dos notas para pasar de una a otra."},
    {Id::whistlerGlide, "Glide", "Deslizamiento"},
    {Id::whistlerFall, "Fall", "Caída"},
    {Id::whistlerVibratoRate, "Vibrato rate", "Velocidad del vibrato"},
    {Id::whistlerVibratoDepth, "Vibrato depth", "Profundidad del vibrato"},
    {Id::whistlerStatic, "Static", "Estática"},
    {Id::whistlerColour, "Colour", "Color"},
    {Id::whistlerAttack, "Attack", "Ataque"},
    {Id::whistlerRelease, "Release", "Liberación"},
    {Id::whistlerSpace, "Space", "Espacio"},
    {Id::whistlerUpper, "Upper Atmosphere", "Alta atmósfera"},
    {Id::whistlerUpperTip, "An airy lead with a long echo.", "Solista aéreo con eco largo."},
    {Id::whistlerSaucer, "Saucer Theme", "Tema del platillo"},
    {Id::whistlerSaucerTip, "A slow slide and a deep vibrato.", "Deslizamiento lento y vibrato profundo."},
    {Id::whistlerClean, "Clean Signal", "Señal limpia"},
    {Id::whistlerCleanTip, "A plain, dry whistle.", "Un silbido sencillo y seco."},
    {Id::whistlerLost, "Lost Transmission", "Transmisión perdida"},
    {Id::whistlerLostTip, "Much static, falling into each phrase.", "Mucha estática, cayendo al empezar cada frase."},
    {Id::postTuned, "Tuned", "Sintonía"},
    {Id::postFlight, "Flight", "Vuelo"},
    {Id::postSignal, "Signal", "Señal"},
    {Id::postPitchTrace, "Pitch trace", "Trazo de tono"},
    {Id::postEcho, "Echo", "Eco"},
    {Id::fxpTitle, "%1 presets", "Presets de %1"},
    {Id::fxpLoaded, "Loaded \"%1\".", "\"%1\" cargado."},
    {Id::fxpEqLowCutAir, "Low cut and air", "Recorte grave y aire"},
    {Id::fxpEqLowCutAirTip, "Trim the lows and open the top, for a vocal.", "Recorta los graves y abre los agudos, para una voz."},
    {Id::fxpEqWarmLows, "Warm lows", "Graves cálidos"},
    {Id::fxpEqWarmLowsTip, "Add body to a thin part.", "Da cuerpo a una parte delgada."},
    {Id::fxpEqLessMud, "Less mud", "Menos barro"},
    {Id::fxpEqLessMudTip, "Cut the build-up around 300 Hz.", "Recorta la acumulación en torno a 300 Hz."},
    {Id::fxpEqPresence, "Presence boost", "Más presencia"},
    {Id::fxpEqPresenceTip, "Bring a lead forward.", "Acerca al frente una voz o un solista."},
    {Id::fxpCompVocal, "Vocal levelling", "Nivelar la voz"},
    {Id::fxpCompVocalTip, "Evens out a voice.", "Iguala el volumen de una voz."},
    {Id::fxpCompPunch, "Drum punch", "Pegada de batería"},
    {Id::fxpCompPunchTip, "Slow attack and fast release keep the hits sharp.", "Ataque lento y relajación rápida para golpes marcados."},
    {Id::fxpCompGlue, "Bus glue", "Pegamento de bus"},
    {Id::fxpCompGlueTip, "A low ratio that holds a group together.", "Una razón baja que une un grupo."},
    {Id::fxpCompSmash, "Parallel smash", "Aplastado en paralelo"},
    {Id::fxpCompSmashTip, "Hard compression blended under the dry sound.", "Compresión fuerte mezclada bajo el sonido original."},
    {Id::fxpReverbRoom, "Small room", "Sala pequeña"},
    {Id::fxpReverbRoomTip, "A short, close space.", "Un espacio corto y cercano."},
    {Id::fxpReverbPlate, "Vocal plate-style", "Placa para voz"},
    {Id::fxpReverbPlateTip, "Bright, with pre-delay so words stay clear.", "Brillante, con pre-delay para que se entienda la letra."},
    {Id::fxpReverbHall, "Large hall", "Sala grande"},
    {Id::fxpReverbHallTip, "A long, wide hall.", "Una sala larga y amplia."},
    {Id::fxpReverbDarkWash, "Dark wash", "Lavado oscuro"},
    {Id::fxpReverbDarkWashTip, "A long, muffled tail for pads.", "Una cola larga y apagada para pads."},
    {Id::fxpDelaySlapback, "Slapback", "Slapback"},
    {Id::fxpDelaySlapbackTip, "One quick echo.", "Un eco único y rápido."},
    {Id::fxpDelayPingPong, "1/8 ping-pong", "Ping-pong 1/8"},
    {Id::fxpDelayPingPongTip, "Eighth notes that bounce left and right.", "Corcheas que saltan de izquierda a derecha."},
    {Id::fxpDelayDotted, "Dotted 1/8", "1/8 con puntillo"},
    {Id::fxpDelayDottedTip, "A rhythmic dotted-eighth echo.", "Un eco rítmico de corchea con puntillo."},
    {Id::fxpDelayDarkQuarter, "Dark 1/4 repeats", "Repeticiones 1/4 oscuras"},
    {Id::fxpDelayDarkQuarterTip, "Quarter notes that get duller as they fade.", "Negras que se apagan al desvanecerse."},
    {Id::fxpLimiterSafety, "Safety ceiling", "Techo de seguridad"},
    {Id::fxpLimiterSafetyTip, "Stops peaks at -1 dBTP without adding level.", "Detiene los picos a -1 dBTP sin subir el nivel."},
    {Id::fxpLimiterLoud, "Loud master", "Máster fuerte"},
    {Id::fxpLimiterLoudTip, "Pushes a finished mix louder.", "Sube el volumen de una mezcla terminada."},
    {Id::fxpLimiterCatcher, "Track peak catcher", "Atrapapicos de pista"},
    {Id::fxpLimiterCatcherTip, "Catches stray peaks on one track.", "Atrapa picos sueltos en una pista."},
    {Id::fxpGateDrums, "Drum tightener", "Ajustar batería"},
    {Id::fxpGateDrumsTip, "Shortens ring and bleed on drums.", "Acorta la resonancia y el sangrado en la batería."},
    {Id::fxpGateVocal, "Vocal noise floor", "Ruido de fondo de voz"},
    {Id::fxpGateVocalTip, "Quiets the room between phrases.", "Silencia la sala entre frases."},
    {Id::fxpGateChop, "Sidechain chop", "Corte por sidechain"},
    {Id::fxpGateChopTip, "Choose a sidechain key to chop in time.", "Elige una señal de sidechain para cortar a tiempo."},
    {Id::fxpTransientAttack, "More attack", "Más ataque"},
    {Id::fxpTransientAttackTip, "Sharper hits.", "Golpes más marcados."},
    {Id::fxpTransientLessRoom, "Less room", "Menos sala"},
    {Id::fxpTransientLessRoomTip, "Lowers the sustain to dry up a room.", "Baja la cola para secar la sala."},
    {Id::fxpTransientFat, "Fat drums", "Batería gorda"},
    {Id::fxpTransientFatTip, "Longer, bigger drum hits.", "Golpes de batería más largos y grandes."},
    {Id::fxpDeEsserGentle, "Gentle", "Suave"},
    {Id::fxpDeEsserGentleTip, "Light control of s sounds.", "Control ligero de las eses."},
    {Id::fxpDeEsserStrong, "Strong", "Fuerte"},
    {Id::fxpDeEsserStrongTip, "Firm control of harsh s sounds.", "Control firme de las eses ásperas."},
    {Id::fxpMultibandMaster, "Gentle master", "Máster suave"},
    {Id::fxpMultibandMasterTip, "Light three-band control of a mix.", "Control ligero de tres bandas para una mezcla."},
    {Id::fxpMultibandLows, "Tame lows", "Domar graves"},
    {Id::fxpMultibandLowsTip, "Holds a boomy low end.", "Sujeta unos graves retumbantes."},
    {Id::fxpMultibandBright, "Bright control", "Control de brillo"},
    {Id::fxpMultibandBrightTip, "Softens sharp highs.", "Suaviza los agudos punzantes."},
    {Id::fxpDrumBusPunchy, "Punchy kit", "Batería con pegada"},
    {Id::fxpDrumBusPunchyTip, "More attack and body for a drum group.", "Más ataque y cuerpo para un grupo de batería."},
    {Id::fxpDrumBusCrunchy, "Crunchy", "Crujiente"},
    {Id::fxpDrumBusCrunchyTip, "Adds grit to the drums.", "Añade grano a la batería."},
    {Id::fxpDrumBusLowEnd, "Big low end", "Graves grandes"},
    {Id::fxpDrumBusLowEndTip, "A deeper kick.", "Un bombo más profundo."},
    {Id::fxpSoftClipShave, "Master shave", "Recorte de máster"},
    {Id::fxpSoftClipShaveTip, "Shaves a few peaks off a mix.", "Recorta unos pocos picos de una mezcla."},
    {Id::fxpSoftClipDrums, "Drum clip", "Recorte de batería"},
    {Id::fxpSoftClipDrumsTip, "Louder, flatter drum peaks.", "Picos de batería más fuertes y planos."},
    {Id::fxpChorusWidener, "Subtle widener", "Ensanchar suave"},
    {Id::fxpChorusWidenerTip, "A little extra width.", "Un poco más de anchura."},
    {Id::fxpChorusEighties, "80s synth", "Sinte de los 80"},
    {Id::fxpChorusEightiesTip, "A rich, moving synth chorus.", "Un chorus de sinte rico y en movimiento."},
    {Id::fxpChorusSwirl, "Deep swirl", "Remolino profundo"},
    {Id::fxpChorusSwirlTip, "A strong, slow swirl.", "Un remolino lento y marcado."},
    {Id::fxpPhaserSlow, "Slow sweep", "Barrido lento"},
    {Id::fxpPhaserSlowTip, "A gentle, slow sweep.", "Un barrido suave y lento."},
    {Id::fxpPhaserFunk, "Funk guitar", "Guitarra funk"},
    {Id::fxpPhaserFunkTip, "A quick swirl for rhythm guitar.", "Un giro rápido para guitarra rítmica."},
    {Id::fxpPhaserIntense, "Intense", "Intenso"},
    {Id::fxpPhaserIntenseTip, "Deep, with high feedback.", "Profundo, con mucha realimentación."},
    {Id::fxpFlangerGentle, "Gentle", "Suave"},
    {Id::fxpFlangerGentleTip, "A soft flange.", "Un flanger ligero."},
    {Id::fxpFlangerJet, "Jet", "Reactor"},
    {Id::fxpFlangerJetTip, "A jet-plane sweep.", "Un barrido como de avión a reacción."},
    {Id::fxpAutoPanDrift, "Slow drift", "Deriva lenta"},
    {Id::fxpAutoPanDriftTip, "Drifts slowly from side to side.", "Se desplaza despacio de un lado a otro."},
    {Id::fxpAutoPanTremolo, "Tremolo", "Trémolo"},
    {Id::fxpAutoPanTremoloTip, "Volume pulses in both speakers together.", "Pulsos de volumen en ambos altavoces a la vez."},
    {Id::fxpAutoPanPing, "Fast ping", "Ping rápido"},
    {Id::fxpAutoPanPingTip, "Quick left and right movement.", "Movimiento rápido entre izquierda y derecha."},
    {Id::fxpAutoFilterSlow, "Slow sweep", "Barrido lento"},
    {Id::fxpAutoFilterSlowTip, "The filter opens and closes slowly.", "El filtro se abre y se cierra despacio."},
    {Id::fxpAutoFilterWobble, "Wobble", "Temblor"},
    {Id::fxpAutoFilterWobbleTip, "A wobbling resonant filter.", "Un filtro resonante que se tambalea."},
    {Id::fxpAutoFilterRhythm, "Fast rhythmic", "Rítmico rápido"},
    {Id::fxpAutoFilterRhythmTip, "A quick pulsing filter at its own rate.", "Un filtro que pulsa rápido a su propio ritmo."},
    {Id::fxpRingModRobot, "Robot voice", "Voz robótica"},
    {Id::fxpRingModRobotTip, "A metallic robot tone for a voice.", "Un tono metálico de robot para una voz."},
    {Id::fxpRingModBell, "Metallic bell", "Campana metálica"},
    {Id::fxpRingModBellTip, "Clangorous, bell-like tones.", "Tonos vibrantes como de campana."},
    {Id::fxpFreqShiftDetune, "Slight detune", "Desafinar un poco"},
    {Id::fxpFreqShiftDetuneTip, "A small shift that thickens the sound.", "Un pequeño desplazamiento que engorda el sonido."},
    {Id::fxpFreqShiftAlien, "Alien voice", "Voz alienígena"},
    {Id::fxpFreqShiftAlienTip, "A strange, inharmonic voice.", "Una voz extraña y sin armonía."},
    {Id::fxpFilterPhone, "Telephone", "Teléfono"},
    {Id::fxpFilterPhoneTip, "A narrow, phone-line sound.", "Un sonido estrecho como de teléfono."},
    {Id::fxpFilterNextRoom, "Muffled (next room)", "Apagado (otra sala)"},
    {Id::fxpFilterNextRoomTip, "As if heard through a wall.", "Como si se oyera a través de una pared."},
    {Id::fxpFilterRumble, "Low-cut rumble", "Quitar retumbo"},
    {Id::fxpFilterRumbleTip, "Removes low rumble.", "Elimina el retumbo grave."},
    {Id::fxpSaturatorWarmth, "Gentle warmth", "Calidez suave"},
    {Id::fxpSaturatorWarmthTip, "A touch of warmth.", "Un toque de calidez."},
    {Id::fxpSaturatorTape, "Tape-style glue", "Pegamento tipo cinta"},
    {Id::fxpSaturatorTapeTip, "Rounds peaks, like tape.", "Redondea los picos, como una cinta."},
    {Id::fxpSaturatorHard, "Hard drive", "Saturación dura"},
    {Id::fxpSaturatorHardTip, "Obvious, hard distortion.", "Distorsión dura y evidente."},
    {Id::fxpOverdriveEdge, "Edge of breakup", "Al borde de romper"},
    {Id::fxpOverdriveEdgeTip, "Clean until you play hard.", "Limpio hasta que se toca fuerte."},
    {Id::fxpOverdriveCrunch, "Crunch", "Crujido"},
    {Id::fxpOverdriveCrunchTip, "A classic crunch.", "Un crujido clásico."},
    {Id::fxpOverdriveFull, "Full drive", "Saturación total"},
    {Id::fxpOverdriveFullTip, "Heavy overdrive.", "Saturación intensa."},
    {Id::fxpCabinetClean, "Clean combo", "Combo limpio"},
    {Id::fxpCabinetCleanTip, "A clean amp and speaker.", "Un ampli limpio con su altavoz."},
    {Id::fxpCabinetStack, "Crunch stack", "Torre crujiente"},
    {Id::fxpCabinetStackTip, "A driven stack.", "Un stack saturado."},
    {Id::fxpCabinetLead, "Hot lead", "Solista caliente"},
    {Id::fxpCabinetLeadTip, "High gain for solos.", "Mucha ganancia para solos."},
    {Id::fxpCrusherTwelve, "12-bit sampler", "Sampler de 12 bits"},
    {Id::fxpCrusherTwelveTip, "The grit of an early sampler.", "El grano de un sampler antiguo."},
    {Id::fxpCrusherEight, "8-bit game", "Videojuego de 8 bits"},
    {Id::fxpCrusherEightTip, "Crunchy game-console sound.", "Sonido crujiente de consola."},
    {Id::fxpCrusherLoFi, "Lo-fi blend", "Mezcla lo-fi"},
    {Id::fxpCrusherLoFiTip, "Some crush under the dry sound.", "Un poco de degradación bajo el sonido original."},
    {Id::fxpVinylOld, "Old record", "Disco viejo"},
    {Id::fxpVinylOldTip, "Crackle and slight wobble.", "Chasquidos y un ligero bamboleo."},
    {Id::fxpVinylWarped, "Warped", "Deformado"},
    {Id::fxpVinylWarpedTip, "A badly warped record.", "Un disco muy deformado."},
    {Id::fxpImagerMono, "Mono", "Mono"},
    {Id::fxpImagerMonoTip, "Folds the sound to the centre.", "Lleva el sonido al centro."},
    {Id::fxpImagerWider, "Slightly wider", "Algo más ancho"},
    {Id::fxpImagerWiderTip, "A small widening.", "Un ligero ensanchamiento."},
    {Id::fxpImagerExtra, "Extra wide", "Muy ancho"},
    {Id::fxpImagerExtraTip, "A very wide image.", "Una imagen muy amplia."},
    {Id::fxpEchoTape, "Tape-style", "Tipo cinta"},
    {Id::fxpEchoTapeTip, "Warm repeats with a little wobble.", "Repeticiones cálidas con un leve temblor."},
    {Id::fxpEchoDub, "Dub", "Dub"},
    {Id::fxpEchoDubTip, "Long, filtered repeats.", "Repeticiones largas y filtradas."},
    {Id::fxpEchoWobble, "Wide wobble", "Temblor amplio"},
    {Id::fxpEchoWobbleTip, "Modulated, spread repeats.", "Repeticiones moduladas y abiertas."},
    {Id::fxpGrainShimmer, "Shimmer", "Destello"},
    {Id::fxpGrainShimmerTip, "Grains pitched up.", "Granos subidos de tono."},
    {Id::fxpGrainCloud, "Cloud", "Nube"},
    {Id::fxpGrainCloudTip, "A soft cloud of grains.", "Una nube suave de granos."},
    {Id::fxpGrainOctave, "Octave down", "Una octava abajo"},
    {Id::fxpGrainOctaveTip, "Grains an octave lower.", "Granos una octava más graves."},
    {Id::fxpBeatRepeatFill, "1/8 fill", "Relleno 1/8"},
    {Id::fxpBeatRepeatFillTip, "Repeats eighth notes as a fill.", "Repite corcheas como relleno."},
    {Id::fxpBeatRepeatStutter, "1/16 stutter", "Tartamudeo 1/16"},
    {Id::fxpBeatRepeatStutterTip, "A fast sixteenth-note stutter.", "Un tartamudeo rápido de semicorcheas."},
    {Id::fxpBeatRepeatGlitch, "Occasional glitch", "Fallo ocasional"},
    {Id::fxpBeatRepeatGlitchTip, "A surprise repeat now and then.", "Una repetición sorpresa de vez en cuando."},
    {Id::synNameLeadSaw, "Lead (saw)", "Líder (sierra)"},
    {Id::synNameBassSquare, "Bass (square)", "Bajo (cuadrada)"},
    {Id::synNamePluckSine, "Pluck (sine)", "Punteo (senoidal)"},
    {Id::synNameSubBass, "Sub Bass", "Subgrave"},
    {Id::synNameAcidBass, "Acid Bass", "Bajo ácido"},
    {Id::synNameSoftPad, "Soft Pad", "Colchón suave"},
    {Id::synNameStrings, "Strings", "Cuerdas"},
    {Id::synNameBrass, "Brass", "Metales"},
    {Id::synNameSquareLead, "Square Lead", "Líder cuadrado"},
    {Id::synNameOrgan, "Organ", "Órgano"},
    {Id::synNameElectricKeys, "Electric Keys", "Teclado eléctrico"},
    {Id::synNameBell, "Bell", "Campana"},
    {Id::synNameFMElectricPiano, "FM Electric Piano", "Piano eléctrico FM"},
    {Id::synNameFMBell, "FM Bell", "Campana FM"},
    {Id::synNameFMBass, "FM Bass", "Bajo FM"},
    {Id::synNameWTSweepPad, "WT Sweep Pad", "Colchón WT con barrido"},
    {Id::synNameWTDigitalLead, "WT Digital Lead", "Líder WT digital"},
    {Id::synNameWTGrowlBass, "WT Growl Bass", "Bajo WT gruñón"},
    {Id::synNameMarimba, "Marimba", "Marimba"},
    {Id::synNameVibraphone, "Vibraphone", "Vibráfono"},
    {Id::synNameStruckGlass, "Struck Glass", "Vidrio golpeado"},
    {Id::synNameHandDrum, "Hand Drum", "Tambor de mano"},
    {Id::synNameDrumKick, "Drum Kick", "Bombo"},
    {Id::synNameDrumSnare, "Drum Snare", "Caja"},
    {Id::synNameDrumClosedHat, "Drum Closed Hat", "Charles cerrado"},
    {Id::synNameDrumOpenHat, "Drum Open Hat", "Charles abierto"},
    {Id::synNameDrumClap, "Drum Clap", "Palmada"},
    {Id::synNameDrumTom, "Drum Tom", "Tom"},
    {Id::synNameAdditiveOrgan, "Additive Organ", "Órgano aditivo"},
    {Id::synNameAdditiveGlassPad, "Additive Glass Pad", "Colchón de vidrio aditivo"},
    {Id::synNameAdditiveBrightKeys, "Additive Bright Keys", "Teclado brillante aditivo"},
    {Id::synNameAdditiveHollowLead, "Additive Hollow Lead", "Líder hueco aditivo"},
    {Id::synNameNylonGuitar, "Nylon Guitar", "Guitarra de nailon"},
    {Id::synNameHarp, "Harp", "Arpa"},
    {Id::synNamePluckedBass, "Plucked Bass", "Bajo punteado"},
    {Id::synNameBowedCello, "Bowed Cello", "Chelo frotado"},
    {Id::synNameMPEBreathPad, "MPE Breath Pad", "Colchón soplado MPE"},
    {Id::synNameMPEFMVoice, "MPE FM Voice", "Voz FM MPE"},
    {Id::synNameMPEBowedSwell, "MPE Bowed Swell", "Crescendo frotado MPE"},
    {Id::synNameMPEPressLead, "MPE Press Lead", "Líder a presión MPE"},
    {Id::synNameMPEMorphPad, "MPE Morph Pad", "Colchón mutante MPE"},
    {Id::synNameMPESlideKeys, "MPE Slide Keys", "Teclado deslizante MPE"},
    {Id::synNameMPEDualLead, "MPE Dual Lead", "Líder doble MPE"},
    {Id::synNameLayerWideSaw, "Layer Wide Saw", "Sierra ancha en capas"},
    {Id::synNameStringPiano, "String Piano", "Piano de cuerdas"},
    {Id::synNameStiffWire, "Stiff Wire", "Alambre rígido"},
    {Id::synNameDrumRim, "Drum Rim", "Aro"},
    {Id::synNameDrumCowbell, "Drum Cowbell", "Cencerro"},
    {Id::synNameConcertPiano, "Concert Piano", "Piano de concierto"},
    {Id::synNameMPEBowedViolin, "MPE Bowed Violin", "Violín frotado MPE"},
    {Id::synNamePWMLead, "PWM Lead", "Líder PWM"},
    {Id::synNamePWMBass, "PWM Bass", "Bajo PWM"},
    {Id::synNamePWMPad, "PWM Pad", "Colchón PWM"},
    {Id::synNameUnisonLead, "Unison Lead", "Líder al unísono"},
    {Id::synNameUnisonBass, "Unison Bass", "Bajo al unísono"},
    {Id::synNameUnisonPad, "Unison Pad", "Colchón al unísono"},
    {Id::synNameEDMSupersawLead, "EDM Supersaw Lead", "Líder supersierra EDM"},
    {Id::synNameEDMPluck, "EDM Pluck", "Punteo EDM"},
    {Id::synNameFutureBassChords, "Future Bass Chords", "Acordes future bass"},
    {Id::synNameTranceGatePad, "Trance Gate Pad", "Colchón trance gate"},
    {Id::synNameReeseBass, "Reese Bass", "Bajo Reese"},
    {Id::synName808Bass, "808 Bass", "Bajo 808"},
    {Id::synNameDeepHouseBass, "Deep House Bass", "Bajo deep house"},
    {Id::synNameDonkBass, "Donk Bass", "Bajo donk"},
    {Id::synNamePopKeys, "Pop Keys", "Teclado pop"},
    {Id::synNamePopSynthBrass, "Pop Synth Brass", "Metales synth pop"},
    {Id::synNameBigRoomKick, "Big Room Kick", "Bombo big room"},
    {Id::synNameTrap808Kick, "Trap 808 Kick", "Bombo trap 808"},
    {Id::synNameEDMClap, "EDM Clap", "Palmada EDM"},
    {Id::synNameTrapHat, "Trap Hat", "Charles trap"},
    {Id::synNameFM6TinePiano, "FM6 Tine Piano", "Piano FM6 de láminas"},
    {Id::synNameFM6TowerBell, "FM6 Tower Bell", "Campana de torre FM6"},
    {Id::synNameFM6SlapBass, "FM6 Slap Bass", "Bajo slap FM6"},
    {Id::synNameFM6DrawbarOrgan, "FM6 Drawbar Organ", "Órgano de barras FM6"},
    {Id::synNameFM4Brass, "FM4 Brass", "Metales FM4"},
    {Id::mfxNameMajorTriad, "Major triad", "Tríada mayor"},
    {Id::mfxNameMinor7thStabs, "Minor 7th stabs", "Acordes de 7.ª menor"},
    {Id::mfxNameOctaveDoubler, "Octave doubler", "Doblado a la octava"},
    {Id::mfxNameUpArpeggio116, "Up arpeggio, 1/16", "Arpegio ascendente, 1/16"},
    {Id::mfxNameChordArpeggio2Octaves, "Chord arpeggio, 2 octaves", "Arpegio de acordes, 2 octavas"},
    {Id::mfxNameKeepInCMinor, "Keep in C minor", "Mantener en Do menor"},
    {Id::mfxNameStaccato, "Staccato", "Staccato"},
    {Id::mfxNameLooseAndHuman, "Loose and human", "Suelto y humano"},
    {Id::drumKitButton, "Load kit...", "Cargar kit..."},
    {Id::drumKitButtonTip, "Put a Starter Pack drum kit on pads 1 to 16 of this track. Undo restores the pads.", "Pone un kit de batería del Starter Pack en los pads 1 a 16 de esta pista. Deshacer restaura los pads."},
    {Id::drumKitAcoustic, "Acoustic (kick, snare, hats, toms, cymbals)", "Acústico (bombo, caja, hi-hats, toms, platos)"},
    {Id::drumKitEdm, "EDM (big kick, snare, hats, clap, shaker, crash)", "EDM (bombo grande, caja, hi-hats, palmada, shaker, crash)"},
    {Id::drumKitTrap, "Trap (kick, snare, hat, 808, snap)", "Trap (bombo, caja, hi-hat, 808, chasquido)"},
    {Id::drumKitPopHouse, "Pop and house (two kicks, snare, hats, clap)", "Pop y house (dos bombos, caja, hi-hats, palmada)"},
    {Id::drumKitPercussion, "Percussion (congas, bongos, agogos, shakers)", "Percusión (congas, bongós, agogós, shakers)"},
    {Id::drumKitMissing, "Starter Pack not found next to Alien Studio. The pads are unchanged.", "No se encontró el Starter Pack junto a Alien Studio. Los pads no cambian."},
    {Id::drumKitFailed, "Could not load the drum kit. The pads are unchanged.", "No se pudo cargar el kit de batería. Los pads no cambian."},
    {Id::drumKitLoaded, "Drum kit loaded on pads 1 to 16. Undo restores the pads.", "Kit de batería cargado en los pads 1 a 16. Deshacer restaura los pads."},
    {Id::clipEditorNotes, "Notes", "Notas"},
    {Id::clipEditorNotesTip, "Edit this clip's notes on the piano roll", "Editar las notas de este clip en el piano roll"},
    {Id::clipEditorSteps, "Steps", "Pasos"},
    {Id::clipEditorStepsTip, "Enter this clip's notes on a sixteen-step grid", "Introducir las notas de este clip en una cuadrícula de dieciséis pasos"},
    {Id::stepsThisClip, "This clip", "Este clip"},
    {Id::stepsLoop, "Step loop", "Bucle de pasos"},
    {Id::stepsLoopHint, "One-bar step loop for the built-in synth. It plays on its own, not with any clip.", "Bucle de un compás para el sinte integrado. Suena por sí solo, no con ningún clip."},
    {Id::stepsBar, "Bar", "Compás"},
    {Id::stepsPreviousBar, "Previous bar", "Compás anterior"},
    {Id::stepsNextBar, "Next bar", "Compás siguiente"},
    {Id::simpleMode, "Simple", "Simple"},
    {Id::simpleModeTip, "Simple mode hides clock sync, tempo nudge, track delay, phase, VCA, output and routing controls. A control that is in use stays in view. The sound and the project do not change.",
        "El modo simple oculta la sincronía de reloj, el ajuste de tempo, el retardo de pista, la fase, el VCA, la salida y el enrutamiento. Un control en uso sigue visible. El sonido y el proyecto no cambian."},
    {Id::fxpYours, "Your presets", "Tus presets"},
    {Id::fxpNameHint, "Preset name", "Nombre del preset"},
    {Id::fxpSave, "Save", "Guardar"},
    {Id::fxpSaved, "Saved \"%1\".", "\"%1\" guardado."},
    {Id::fxpReplaced, "Replaced \"%1\".", "\"%1\" reemplazado."},
    {Id::fxpDeleted, "Deleted \"%1\".", "\"%1\" eliminado."},
    {Id::fxpDeleteTip, "Move this preset to the Recycle Bin.", "Mover este preset a la Papelera de reciclaje."},
    {Id::fxpDeleteFailed, "The preset could not be deleted.", "No se pudo eliminar el preset."},
    {Id::fxpNoneYet, "None saved yet.", "Aún no hay ninguno."},
    {Id::fxpBadName, "Give the preset a name of up to 64 characters.", "Pon al preset un nombre de hasta 64 caracteres."},
    {Id::fxpNothingToSave, "This effect has no settings to save.", "Este efecto no tiene ajustes que guardar."},
    {Id::fxpWriteFailed, "The preset could not be written.", "No se pudo escribir el preset."},
    {Id::sketchOpen, "More help...", "Más ayuda..."},
    {Id::sketchOpenTip, "Melody, bass line, synth sound and song layout help, worked out on this computer", "Ayuda con melodía, línea de bajo, sonido y estructura, calculada en este ordenador"},
    {Id::sketchTitle, "Assistant help", "Ayuda del asistente"},
    {Id::sketchWhat, "Help with", "Ayuda con"},
    {Id::sketchMelody, "Melody", "Melodía"},
    {Id::sketchBass, "Bass line", "Línea de bajo"},
    {Id::sketchSound, "Synth sound", "Sonido de sintetizador"},
    {Id::sketchSong, "Song layout", "Estructura de la canción"},
    {Id::sketchAsk, "In your words", "Con tus palabras"},
    {Id::sketchHint, "For example: busy house bass, a warm pad, make it brighter, dance layout", "Escribe en inglés, por ejemplo: busy house bass, a warm pad, make it brighter"},
    {Id::sketchSuggest, "Suggest", "Sugerir"},
    {Id::sketchAnother, "Another idea", "Otra idea"},
    {Id::sketchApply, "Apply", "Aplicar"},
    {Id::sketchLoop, "The Song loop", "El bucle de la canción"},
    {Id::sketchRange, "Write it in", "Escribir en"},
    {Id::sketchTrack, "Track", "Pista"},
    {Id::sketchApplied, "Done. One Undo removes it.", "Hecho. Un solo Deshacer lo quita."},
    {Id::sketchCommand, "Ask or do something", "Preguntar o hacer algo"},
    {Id::sketchMix, "Mixing help", "Ayuda de mezcla"},
    {Id::sketchCommandHint, "mute the drums, set the tempo to 96, how do I export", "mute the drums, set the tempo to 96 (en inglés)"},
    {Id::sketchAudition, "Hear it", "Escucharlo"},
    {Id::sketchStop, "Stop", "Parar"},
    {Id::sketchAuditioning, "Playing the suggestion. Nothing changes until you press Apply.", "Sonando la sugerencia. Nada cambia hasta pulsar Aplicar."},
    {Id::askAssistant, "Ask the assistant...", "Preguntar al asistente..."},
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
        case Id::genreEdm: return "EDM";
        case Id::genrePop: return "Pop";
        case Id::genreRock: return "Rock";
        case Id::genrePunk: return "Punk";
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
        case Id::exportDdp: return "Export CD image (DDP)...";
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
        case Id::gatePerimeter: return "Perimeter";
        case Id::gateLock: return "Lock";
        case Id::gateInOut: return "Infrared";
        case Id::gateThreshold: return "Threshold";
        case Id::gateRange: return "Range";
        case Id::gateAttack: return "Attack";
        case Id::gateHold: return "Hold";
        case Id::gateRelease: return "Release";
        case Id::gateCamera: return "Rec";
        case Id::gateLockLights: return "Lock lights";
        case Id::gateOpenWords: return "Gate open";
        case Id::gateShutWords: return "Gate shut";
        case Id::gateNow: return "Gate now";
        case Id::gateOpen: return "Open";
        case Id::gateShut: return "Shut";
        case Id::gateIn: return "In";
        case Id::gateOut: return "Out";
        case Id::gateFoot: return "Opens for anything above";
        case Id::ringOrbs: return "Twin orbs";
        case Id::ringSky: return "Sky";
        case Id::ringBeating: return "Beating";
        case Id::ringOrbTone: return "Orb tone";
        case Id::ringOrb: return "Orb";
        case Id::ringYourSound: return "Your sound";
        case Id::ringHear: return "What you hear";
        case Id::ringFrequency: return "Frequency";
        case Id::ringFine: return "Fine";
        case Id::ringWidth: return "Width";
        case Id::ringMix: return "Mix";
        case Id::ringFoot: return "Two tones in one sky";
        case Id::timberTape: return "Tape";
        case Id::timberRecorder: return "Recorder";
        case Id::timberCurve: return "Curve";
        case Id::timberHeat: return "Heat added";
        case Id::timberDrive: return "Drive";
        case Id::timberTone: return "Tone";
        case Id::timberMix: return "Mix";
        case Id::timberOutput: return "Level";
        case Id::timberCharacter: return "Character";
        case Id::timberSoft: return "Soft";
        case Id::timberWarm: return "Warm";
        case Id::timberHard: return "Hard";
        case Id::timberRecording: return "Field recorder";
        case Id::timberLine: return "Timberline";
        case Id::timberFoot: return "Tops trimmed above";
        case Id::camTrigger: return "Trigger";
        case Id::camFilm: return "Film";
        case Id::camRepeats: return "Repeats";
        case Id::camInterval: return "Interval";
        case Id::camVariation: return "Variation";
        case Id::camGate: return "Gate";
        case Id::camMix: return "Mix";
        case Id::camCaught: return "Caught";
        case Id::camCaughtAgain: return "Caught again";
        case Id::camOfSixteen: return "of 16 frames";
        case Id::camNone: return "nothing repeats";
        case Id::camFoot: return "Frames caught again";
        case Id::drawnEchoes: return "Echoes";
        case Id::delaySend: return "Send";
        case Id::delayReturn: return "Return";
        case Id::delayTime: return "Time";
        case Id::delayFeedback: return "Feedback";
        case Id::delayTone: return "Tone";
        case Id::delayMix: return "Mix";
        case Id::delaySync: return "Sync";
        case Id::delayPingPong: return "Ping-pong";
        case Id::delayStraight: return "Straight";
        case Id::delayCaption: return "A ping sent out comes back smaller";
        case Id::delayEvery: return "Echo every";
        case Id::chamberShape: return "Shape";
        case Id::chamberOut: return "Mix";
        case Id::chamberTone: return "Tone";
        case Id::chamberOutput: return "Output";
        case Id::chamberMix: return "Mix";
        case Id::chamberBuiltIn: return "Built-in chamber";
        case Id::chamberOwn: return "Your impulse response";
        case Id::chamberSpace: return "Space";
        case Id::chamberTail: return "Tail";
        case Id::lockVoice: return "Voice";
        case Id::lockTarget: return "Target";
        case Id::lockSpeed: return "Speed";
        case Id::lockMix: return "Mix";
        case Id::lockKey: return "Key";
        case Id::lockScale: return "Scale";
        case Id::lockOwnKey: return "Own key";
        case Id::lockProject: return "Project";
        case Id::lockHeard: return "Heard";
        case Id::lockLanding: return "Red is the voice, white is where it lands";
        case Id::lockQuiet: return "no clear note";
        case Id::paAmp: return "Amp";
        case Id::paCabinet: return "Cabinet";
        case Id::paDrive: return "Drive";
        case Id::paCharacter: return "Character";
        case Id::paTone: return "Tone";
        case Id::paCab: return "Cab";
        case Id::paMix: return "Mix";
        case Id::paOutput: return "Output";
        case Id::paInto: return "into";
        case Id::paRig: return "Rig";
        case Id::meteorGrain: return "Grain";
        case Id::meteorCloud: return "Cloud";
        case Id::meteorSize: return "Size";
        case Id::meteorPitch: return "Pitch";
        case Id::meteorDensity: return "Density";
        case Id::meteorMix: return "Mix";
        case Id::meteorCaption: return "Longer streaks are bigger grains";
        case Id::meteorEach: return "Grain size";
        case Id::meteorShower: return "Shower";
        case Id::forgeHit: return "Hit";
        case Id::forgeLow: return "Low end";
        case Id::forgeRings: return "Held back";
        case Id::forgeDrive: return "Drive";
        case Id::forgeCrunch: return "Crunch";
        case Id::forgeThreshold: return "Thresh";
        case Id::forgeRatio: return "Ratio";
        case Id::forgeAttack: return "Attack";
        case Id::forgeRelease: return "Release";
        case Id::forgeTransients: return "Snap";
        case Id::forgeBoomHz: return "Boom Hz";
        case Id::forgeBoom: return "Boom";
        case Id::forgeMix: return "Mix";
        case Id::forgeOutput: return "Output";
        case Id::sweepListen: return "Listen";
        case Id::sweepOut: return "Output";
        case Id::sweepAmount: return "Amount";
        case Id::sweepReduction: return "Reduction";
        case Id::sweepMix: return "Mix";
        case Id::sweepLearn: return "Learn";
        case Id::sweepNoiseOnly: return "Noise only";
        case Id::sweepForget: return "Forget";
        case Id::sweepNoise: return "Noise";
        case Id::sweepKnown: return "Learned noise";
        case Id::sweepNothing: return "Press Learn on noise alone first";
        case Id::sweepLearning: return "Learning: play only the noise";
        case Id::deckRecord: return "Record";
        case Id::deckMute: return "Mute";
        case Id::deckUndo: return "Undo";
        case Id::deckClear: return "Clear";
        case Id::deckStop: return "Stop all";
        case Id::deckSnapOff: return "Snap off";
        case Id::deckSnapBar: return "Snap to bar";
        case Id::deckLevel: return "Level";
        case Id::deckFeedback: return "Feedback";
        case Id::deckDry: return "Dry";
        case Id::deckEmpty: return "empty";
        case Id::deckRecording: return "recording";
        case Id::deckOverdub: return "overdubbing";
        case Id::deckPlaying: return "playing";
        case Id::deckMuted: return "muted";
        case Id::deckStopped: return "stopped";
        case Id::deckTooLong: return "not saved: too long";
        case Id::deckFoot: return "Four orbits, one per lane";
        case Id::ringsSweep: return "Sweep";
        case Id::ringsBlend: return "Blend";
        case Id::ringsRate: return "Rate";
        case Id::ringsDepth: return "Depth";
        case Id::ringsFeedback: return "Feedback";
        case Id::ringsMix: return "Mix";
        case Id::ringsCaption: return "Six stages, three notches";
        case Id::wakeSweep: return "Sweep";
        case Id::wakeBlend: return "Blend";
        case Id::wakeRate: return "Rate";
        case Id::wakeDepth: return "Depth";
        case Id::wakeFeedback: return "Feedback";
        case Id::wakeMix: return "Mix";
        case Id::wakeCaption: return "The comb behind the craft";
        case Id::tractorFilter: return "Filter";
        case Id::tractorBlend: return "Blend";
        case Id::tractorCutoff: return "Cutoff";
        case Id::tractorReso: return "Reso";
        case Id::tractorRate: return "Rate";
        case Id::tractorDepth: return "Depth";
        case Id::tractorMix: return "Mix";
        case Id::tractorOutput: return "Output";
        case Id::tractorLowPass: return "Low-pass";
        case Id::tractorHighPass: return "High-pass";
        case Id::tractorBandPass: return "Band-pass";
        case Id::tractorNotch: return "Notch";
        case Id::tractorSlope12: return "12 dB/oct";
        case Id::tractorSlope24: return "24 dB/oct";
        case Id::tractorSine: return "Sine";
        case Id::tractorTriangle: return "Triangle";
        case Id::treePush: return "Push";
        case Id::treeOut: return "Output";
        case Id::treeDrive: return "Drive";
        case Id::treeCeiling: return "Ceiling";
        case Id::treeMix: return "Mix";
        case Id::treeOutput: return "Output";
        case Id::moonsBands: return "Bands";
        case Id::moonsShape: return "Shape";
        case Id::moonsLow: return "Low";
        case Id::moonsMid: return "Mid";
        case Id::moonsHigh: return "High";
        case Id::moonsRatio: return "Ratio";
        case Id::moonsAttack: return "Attack";
        case Id::moonsRelease: return "Release";
        case Id::moonsOutput: return "Output";
        case Id::moonsMix: return "Mix";
        case Id::moonsHeld: return "Held back";
        case Id::moonsCaption: return "Splits at 250 Hz and 2.5 kHz";
        case Id::whisperCatch: return "Catch";
        case Id::whisperTame: return "Tame";
        case Id::whisperFrequency: return "Frequency";
        case Id::whisperThreshold: return "Threshold";
        case Id::whisperReduction: return "Reduction";
        case Id::whisperMix: return "Mix";
        case Id::whisperHeld: return "Held back";
        case Id::impactShape: return "Shape";
        case Id::impactOut: return "Output";
        case Id::impactAttack: return "Attack";
        case Id::impactSustain: return "Sustain";
        case Id::impactMix: return "Mix";
        case Id::impactOutput: return "Output";
        case Id::impactCaption: return "An example hit, shaped";
        case Id::dopplerMove: return "Move";
        case Id::dopplerBlend: return "Blend";
        case Id::dopplerShift: return "Shift";
        case Id::dopplerFine: return "Fine";
        case Id::dopplerSpread: return "Spread";
        case Id::dopplerMix: return "Mix";
        case Id::dopplerCaption: return "Every tone moves by the same Hz";
        case Id::reactorCore: return "Core";
        case Id::reactorOut: return "Output";
        case Id::reactorDrive: return "Drive";
        case Id::reactorTone: return "Tone";
        case Id::reactorDynamics: return "Dynamics";
        case Id::reactorMix: return "Mix";
        case Id::reactorOutput: return "Output";
        case Id::reactorCaption: return "The two halves clip unevenly";
        case Id::arrayWidth: return "Width";
        case Id::arrayOut: return "Output";
        case Id::arrayMix: return "Mix";
        case Id::arrayOutput: return "Output";
        case Id::arrayMono: return "Mono";
        case Id::arrayWider: return "Wider than it came in";
        case Id::arrayNarrower: return "Narrower than it came in";
        case Id::arraySame: return "As it came in";
        case Id::umbilLevels: return "Levels";
        case Id::umbilBlend: return "Blend";
        case Id::umbilSendGain: return "Send gain";
        case Id::umbilReturnGain: return "Return gain";
        case Id::umbilMix: return "Mix";
        case Id::umbilOffset: return "Offset";
        case Id::umbilPing: return "Ping";
        case Id::umbilSend: return "Send";
        case Id::umbilReturn: return "Return";
        case Id::umbilLatency: return "Latency";
        case Id::remoteBack: return "Coming back";
        case Id::remoteTiming: return "Timing";
        case Id::remoteReturnGain: return "Return gain";
        case Id::remoteOffset: return "Offset";
        case Id::remotePing: return "Ping";
        case Id::remoteMidiOut: return "MIDI out";
        case Id::remoteAudioBack: return "Audio back";
        case Id::remoteReturn: return "Return";
        case Id::remoteLatency: return "Latency";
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
        case Id::genreEdm: return "EDM";
        case Id::genrePop: return "Pop";
        case Id::genreRock: return "Rock";
        case Id::genrePunk: return "Punk";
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
        case Id::exportDdp: return "Exportar imagen de CD (DDP)...";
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
        case Id::gatePerimeter: return "Perímetro";
        case Id::gateLock: return "Cerrojo";
        case Id::gateInOut: return "Infrarrojo";
        case Id::gateThreshold: return "Umbral";
        case Id::gateRange: return "Rango";
        case Id::gateAttack: return "Ataque";
        case Id::gateHold: return "Sostén";
        case Id::gateRelease: return "Relajación";
        case Id::gateCamera: return "Grab.";
        case Id::gateLockLights: return "Luces del cerrojo";
        case Id::gateOpenWords: return "Puerta abierta";
        case Id::gateShutWords: return "Puerta cerrada";
        case Id::gateNow: return "Puerta";
        case Id::gateOpen: return "Abierta";
        case Id::gateShut: return "Cerrada";
        case Id::gateIn: return "Ent.";
        case Id::gateOut: return "Sal.";
        case Id::gateFoot: return "Se abre con todo lo que pase de";
        case Id::ringOrbs: return "Orbes gemelos";
        case Id::ringSky: return "Cielo";
        case Id::ringBeating: return "Batido";
        case Id::ringOrbTone: return "Tono del orbe";
        case Id::ringOrb: return "Orbe";
        case Id::ringYourSound: return "Tu sonido";
        case Id::ringHear: return "Lo que oyes";
        case Id::ringFrequency: return "Frecuencia";
        case Id::ringFine: return "Ajuste fino";
        case Id::ringWidth: return "Anchura";
        case Id::ringMix: return "Mezcla";
        case Id::ringFoot: return "Dos tonos en un cielo";
        case Id::timberTape: return "Cinta";
        case Id::timberRecorder: return "Grabadora";
        case Id::timberCurve: return "Curva";
        case Id::timberHeat: return "Calor añadido";
        case Id::timberDrive: return "Saturación";
        case Id::timberTone: return "Tono";
        case Id::timberMix: return "Mezcla";
        case Id::timberOutput: return "Nivel";
        case Id::timberCharacter: return "Carácter";
        case Id::timberSoft: return "Suave";
        case Id::timberWarm: return "Cálido";
        case Id::timberHard: return "Duro";
        case Id::timberRecording: return "Grabadora de campo";
        case Id::timberLine: return "Límite arbóreo";
        case Id::timberFoot: return "Copas recortadas desde";
        case Id::camTrigger: return "Disparador";
        case Id::camFilm: return "Película";
        case Id::camRepeats: return "Repeticiones";
        case Id::camInterval: return "Intervalo";
        case Id::camVariation: return "Variación";
        case Id::camGate: return "Puerta";
        case Id::camMix: return "Mezcla";
        case Id::camCaught: return "Captado";
        case Id::camCaughtAgain: return "Captado de nuevo";
        case Id::camOfSixteen: return "de 16 fotogramas";
        case Id::camNone: return "nada se repite";
        case Id::camFoot: return "Fotogramas captados de nuevo";
        case Id::drawnEchoes: return "Ecos";
        case Id::delaySend: return "Envío";
        case Id::delayReturn: return "Retorno";
        case Id::delayTime: return "Tiempo";
        case Id::delayFeedback: return "Realimentación";
        case Id::delayTone: return "Tono";
        case Id::delayMix: return "Mezcla";
        case Id::delaySync: return "Sincronía";
        case Id::delayPingPong: return "Ping-pong";
        case Id::delayStraight: return "En línea";
        case Id::delayCaption: return "Un pulso enviado vuelve cada vez más débil";
        case Id::delayEvery: return "Eco cada";
        case Id::chamberShape: return "Forma";
        case Id::chamberOut: return "Mezcla";
        case Id::chamberTone: return "Tono";
        case Id::chamberOutput: return "Salida";
        case Id::chamberMix: return "Mezcla";
        case Id::chamberBuiltIn: return "Cámara integrada";
        case Id::chamberOwn: return "Tu respuesta al impulso";
        case Id::chamberSpace: return "Espacio";
        case Id::chamberTail: return "Cola";
        case Id::lockVoice: return "Voz";
        case Id::lockTarget: return "Objetivo";
        case Id::lockSpeed: return "Velocidad";
        case Id::lockMix: return "Mezcla";
        case Id::lockKey: return "Tono";
        case Id::lockScale: return "Escala";
        case Id::lockOwnKey: return "Tono propio";
        case Id::lockProject: return "Proyecto";
        case Id::lockHeard: return "Oído";
        case Id::lockLanding: return "Rojo es la voz, blanco es donde aterriza";
        case Id::lockQuiet: return "sin nota clara";
        case Id::paAmp: return "Ampli";
        case Id::paCabinet: return "Caja";
        case Id::paDrive: return "Saturación";
        case Id::paCharacter: return "Carácter";
        case Id::paTone: return "Tono";
        case Id::paCab: return "Caja";
        case Id::paMix: return "Mezcla";
        case Id::paOutput: return "Salida";
        case Id::paInto: return "hacia";
        case Id::paRig: return "Equipo";
        case Id::meteorGrain: return "Grano";
        case Id::meteorCloud: return "Nube";
        case Id::meteorSize: return "Tamaño";
        case Id::meteorPitch: return "Tono";
        case Id::meteorDensity: return "Densidad";
        case Id::meteorMix: return "Mezcla";
        case Id::meteorCaption: return "Los trazos largos son granos grandes";
        case Id::meteorEach: return "Tamaño del grano";
        case Id::meteorShower: return "Lluvia";
        case Id::forgeHit: return "Golpe";
        case Id::forgeLow: return "Graves";
        case Id::forgeRings: return "Retenido";
        case Id::forgeDrive: return "Saturación";
        case Id::forgeCrunch: return "Crunch";
        case Id::forgeThreshold: return "Umbral";
        case Id::forgeRatio: return "Razón";
        case Id::forgeAttack: return "Ataque";
        case Id::forgeRelease: return "Relajar";
        case Id::forgeTransients: return "Pegada";
        case Id::forgeBoomHz: return "Boom Hz";
        case Id::forgeBoom: return "Boom";
        case Id::forgeMix: return "Mezcla";
        case Id::forgeOutput: return "Salida";
        case Id::sweepListen: return "Escucha";
        case Id::sweepOut: return "Salida";
        case Id::sweepAmount: return "Cantidad";
        case Id::sweepReduction: return "Reducción";
        case Id::sweepMix: return "Mezcla";
        case Id::sweepLearn: return "Aprender";
        case Id::sweepNoiseOnly: return "Solo ruido";
        case Id::sweepForget: return "Olvidar";
        case Id::sweepNoise: return "Ruido";
        case Id::sweepKnown: return "Ruido aprendido";
        case Id::sweepNothing: return "Pulsa Aprender con solo ruido";
        case Id::sweepLearning: return "Aprendiendo: reproduce solo el ruido";
        case Id::deckRecord: return "Grabar";
        case Id::deckMute: return "Silenciar";
        case Id::deckUndo: return "Deshacer";
        case Id::deckClear: return "Borrar";
        case Id::deckStop: return "Parar todo";
        case Id::deckSnapOff: return "Sin ajuste";
        case Id::deckSnapBar: return "Ajustar al compás";
        case Id::deckLevel: return "Nivel";
        case Id::deckFeedback: return "Realim.";
        case Id::deckDry: return "Seco";
        case Id::deckEmpty: return "vacío";
        case Id::deckRecording: return "grabando";
        case Id::deckOverdub: return "sobregrabando";
        case Id::deckPlaying: return "sonando";
        case Id::deckMuted: return "silenciado";
        case Id::deckStopped: return "parado";
        case Id::deckTooLong: return "no se guarda: muy largo";
        case Id::deckFoot: return "Cuatro órbitas, una por pista";
        case Id::ringsSweep: return "Barrido";
        case Id::ringsBlend: return "Mezcla";
        case Id::ringsRate: return "Velocidad";
        case Id::ringsDepth: return "Profundidad";
        case Id::ringsFeedback: return "Realim.";
        case Id::ringsMix: return "Mezcla";
        case Id::ringsCaption: return "Seis etapas, tres muescas";
        case Id::wakeSweep: return "Barrido";
        case Id::wakeBlend: return "Mezcla";
        case Id::wakeRate: return "Velocidad";
        case Id::wakeDepth: return "Profundidad";
        case Id::wakeFeedback: return "Realim.";
        case Id::wakeMix: return "Mezcla";
        case Id::wakeCaption: return "El peine tras la nave";
        case Id::tractorFilter: return "Filtro";
        case Id::tractorBlend: return "Mezcla";
        case Id::tractorCutoff: return "Corte";
        case Id::tractorReso: return "Reso";
        case Id::tractorRate: return "Velocidad";
        case Id::tractorDepth: return "Profundidad";
        case Id::tractorMix: return "Mezcla";
        case Id::tractorOutput: return "Salida";
        case Id::tractorLowPass: return "Paso bajo";
        case Id::tractorHighPass: return "Paso alto";
        case Id::tractorBandPass: return "Paso banda";
        case Id::tractorNotch: return "Muesca";
        case Id::tractorSlope12: return "12 dB/oct";
        case Id::tractorSlope24: return "24 dB/oct";
        case Id::tractorSine: return "Senoidal";
        case Id::tractorTriangle: return "Triangular";
        case Id::treePush: return "Empuje";
        case Id::treeOut: return "Salida";
        case Id::treeDrive: return "Saturación";
        case Id::treeCeiling: return "Techo";
        case Id::treeMix: return "Mezcla";
        case Id::treeOutput: return "Salida";
        case Id::moonsBands: return "Bandas";
        case Id::moonsShape: return "Forma";
        case Id::moonsLow: return "Graves";
        case Id::moonsMid: return "Medios";
        case Id::moonsHigh: return "Agudos";
        case Id::moonsRatio: return "Razón";
        case Id::moonsAttack: return "Ataque";
        case Id::moonsRelease: return "Relajar";
        case Id::moonsOutput: return "Salida";
        case Id::moonsMix: return "Mezcla";
        case Id::moonsHeld: return "Retenido";
        case Id::moonsCaption: return "Cortes en 250 Hz y 2,5 kHz";
        case Id::whisperCatch: return "Atrapar";
        case Id::whisperTame: return "Domar";
        case Id::whisperFrequency: return "Frecuencia";
        case Id::whisperThreshold: return "Umbral";
        case Id::whisperReduction: return "Reducción";
        case Id::whisperMix: return "Mezcla";
        case Id::whisperHeld: return "Retenido";
        case Id::impactShape: return "Forma";
        case Id::impactOut: return "Salida";
        case Id::impactAttack: return "Ataque";
        case Id::impactSustain: return "Cola";
        case Id::impactMix: return "Mezcla";
        case Id::impactOutput: return "Salida";
        case Id::impactCaption: return "Un golpe de ejemplo";
        case Id::dopplerMove: return "Mover";
        case Id::dopplerBlend: return "Mezcla";
        case Id::dopplerShift: return "Despl.";
        case Id::dopplerFine: return "Fino";
        case Id::dopplerSpread: return "Apertura";
        case Id::dopplerMix: return "Mezcla";
        case Id::dopplerCaption: return "Cada tono se mueve los mismos Hz";
        case Id::reactorCore: return "Núcleo";
        case Id::reactorOut: return "Salida";
        case Id::reactorDrive: return "Saturación";
        case Id::reactorTone: return "Tono";
        case Id::reactorDynamics: return "Dinámica";
        case Id::reactorMix: return "Mezcla";
        case Id::reactorOutput: return "Salida";
        case Id::reactorCaption: return "Las dos mitades recortan distinto";
        case Id::arrayWidth: return "Anchura";
        case Id::arrayOut: return "Salida";
        case Id::arrayMix: return "Mezcla";
        case Id::arrayOutput: return "Salida";
        case Id::arrayMono: return "Mono";
        case Id::arrayWider: return "Más ancho que al entrar";
        case Id::arrayNarrower: return "Más estrecho que al entrar";
        case Id::arraySame: return "Como entró";
        case Id::umbilLevels: return "Niveles";
        case Id::umbilBlend: return "Mezcla";
        case Id::umbilSendGain: return "Envío";
        case Id::umbilReturnGain: return "Retorno";
        case Id::umbilMix: return "Mezcla";
        case Id::umbilOffset: return "Desfase";
        case Id::umbilPing: return "Ping";
        case Id::umbilSend: return "Envío";
        case Id::umbilReturn: return "Retorno";
        case Id::umbilLatency: return "Latencia";
        case Id::remoteBack: return "Regreso";
        case Id::remoteTiming: return "Tiempo";
        case Id::remoteReturnGain: return "Retorno";
        case Id::remoteOffset: return "Desfase";
        case Id::remotePing: return "Ping";
        case Id::remoteMidiOut: return "Salida MIDI";
        case Id::remoteAudioBack: return "Audio de vuelta";
        case Id::remoteReturn: return "Retorno";
        case Id::remoteLatency: return "Latencia";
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
