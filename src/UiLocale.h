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

    count
};

inline Language& activeLanguage() {
    static Language language = Language::english;
    return language;
}

inline void setLanguage(Language language) { activeLanguage() = language; }
inline Language language() { return activeLanguage(); }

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
        case Id::exportForeignProject: return "Export to DAWproject...";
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
    }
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
        case Id::exportForeignProject: return "Exportar a DAWproject...";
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
    }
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
