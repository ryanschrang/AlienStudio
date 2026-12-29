#pragma once
#include "StockPresetTypes.h"

// INST-08 item D, colour and space: filter, saturator, overdrive, cabinet, bit crusher, vinyl, imager, echo, grain delay, beat repeat.
// Empty until that item lands. Every name and tooltip is already in UiLocale.h: add one Preset per line below
// (see CorePresets.h) and change the array size. Nothing else needs editing.
// effect id, preset id, locale::Id of the name (its tooltip is the same id plus "Tip"):
//   filter      telephone            fxpFilterPhone
//   filter      muffled-next-room    fxpFilterNextRoom
//   filter      low-cut-rumble       fxpFilterRumble
//   saturator   gentle-warmth        fxpSaturatorWarmth
//   saturator   tape-style-glue      fxpSaturatorTape
//   saturator   hard-drive           fxpSaturatorHard
//   overdrive   edge-of-breakup      fxpOverdriveEdge
//   overdrive   crunch               fxpOverdriveCrunch
//   overdrive   full-drive           fxpOverdriveFull
//   cabinet     clean-combo          fxpCabinetClean
//   cabinet     crunch-stack         fxpCabinetStack
//   cabinet     hot-lead             fxpCabinetLead
//   bitcrusher  12-bit-sampler       fxpCrusherTwelve
//   bitcrusher  8-bit-game           fxpCrusherEight
//   bitcrusher  lo-fi-blend          fxpCrusherLoFi
//   vinyl       old-record           fxpVinylOld
//   vinyl       warped               fxpVinylWarped
//   imager      mono                 fxpImagerMono
//   imager      slightly-wider       fxpImagerWider
//   imager      extra-wide           fxpImagerExtra
//   echo        tape-style           fxpEchoTape
//   echo        dub                  fxpEchoDub
//   echo        wide-wobble          fxpEchoWobble
//   graindelay  shimmer              fxpGrainShimmer
//   graindelay  cloud                fxpGrainCloud
//   graindelay  octave-down          fxpGrainOctave
//   beatrepeat  eighth-fill          fxpBeatRepeatFill
//   beatrepeat  sixteenth-stutter    fxpBeatRepeatStutter
//   beatrepeat  occasional-glitch    fxpBeatRepeatGlitch
namespace alien::stock_presets {
inline constexpr std::array<Preset, 0> colourPresets{};
} // namespace alien::stock_presets
