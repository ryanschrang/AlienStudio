// Command's converting constructor for command types 158-201 of CommandVariant (see Command in CommandEngine.h).
// It is compiled once, here, instead of in every file that makes a Command: building one alternative of a variant
// with about two hundred of them is a deep template instantiation. The types are split over CommandConvert1-3.cpp
// to keep each compile small; a new command type goes at the end of CommandConvert3.cpp. A type missing from these
// lists fails to link with an undefined reference to a Command constructor.
#include "CommandConvertDefinition.h"

namespace alien::command {
ALIEN_COMMAND_CONVERSION(RelinkAudio)
ALIEN_COMMAND_CONVERSION(SetConvolutionResponse)
ALIEN_COMMAND_CONVERSION(PlaceHarmonicMidi)
ALIEN_COMMAND_CONVERSION(FreezeTrack)
ALIEN_COMMAND_CONVERSION(LoadRackMultisample)
ALIEN_COMMAND_CONVERSION(SetRackMacro)
ALIEN_COMMAND_CONVERSION(RenameRackMacro)
ALIEN_COMMAND_CONVERSION(MapRackMacro)
ALIEN_COMMAND_CONVERSION(UnmapRackMacro)
ALIEN_COMMAND_CONVERSION(SetRackChannelKeyZone)
ALIEN_COMMAND_CONVERSION(RemoveRackChannelKeyZone)
ALIEN_COMMAND_CONVERSION(CopySongSection)
ALIEN_COMMAND_CONVERSION(SetPluginPreset)
ALIEN_COMMAND_CONVERSION(SwapSongSections)
ALIEN_COMMAND_CONVERSION(RecordAudioTakes)
ALIEN_COMMAND_CONVERSION(SetRackChannelGranular)
ALIEN_COMMAND_CONVERSION(SetRackChannelLayers)
ALIEN_COMMAND_CONVERSION(AddInstrumentLayer)
ALIEN_COMMAND_CONVERSION(RemoveInstrumentLayer)
ALIEN_COMMAND_CONVERSION(SetInstrumentLayer)
ALIEN_COMMAND_CONVERSION(AddLayerEffect)
ALIEN_COMMAND_CONVERSION(RemoveLayerEffect)
ALIEN_COMMAND_CONVERSION(SetRackChannelResynthesis)
ALIEN_COMMAND_CONVERSION(SetSceneFollowAction)
ALIEN_COMMAND_CONVERSION(StoreMacroVariation)
ALIEN_COMMAND_CONVERSION(RemoveMacroVariation)
ALIEN_COMMAND_CONVERSION(SetClipAudioLoop)
ALIEN_COMMAND_CONVERSION(SetClipFollowAction)
ALIEN_COMMAND_CONVERSION(SetRackRowLength)
ALIEN_COMMAND_CONVERSION(SetRackRowRate)
ALIEN_COMMAND_CONVERSION(SetProjectTuning)
ALIEN_COMMAND_CONVERSION(RenameMacroVariation)
ALIEN_COMMAND_CONVERSION(SetRackChannelDrum)
ALIEN_COMMAND_CONVERSION(SetRackChannelStrings)
ALIEN_COMMAND_CONVERSION(SetTrackDrum)
ALIEN_COMMAND_CONVERSION(SetTrackStrings)
ALIEN_COMMAND_CONVERSION(SetLiveDrum)
ALIEN_COMMAND_CONVERSION(SetLiveStrings)
ALIEN_COMMAND_CONVERSION(SetExportSettings)
ALIEN_COMMAND_CONVERSION(SetTrackMidiOutput)
ALIEN_COMMAND_CONVERSION(SetTrackMidiOutputOptions)
ALIEN_COMMAND_CONVERSION(SetAutomationMode)
ALIEN_COMMAND_CONVERSION(MapController)
ALIEN_COMMAND_CONVERSION(ClearControllerMapping)
static_assert(std::variant_size_v<CommandVariant> == 202, "list a new command type above");
} // namespace alien::command
