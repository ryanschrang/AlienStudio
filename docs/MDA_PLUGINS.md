# MDA plugins

Alien Studio can host the MDA JUCE port as VST3 effects and instruments. This optional build uses the [MIT-licensed upstream project](https://github.com/hollance/mda-plugins-juce) at a pinned revision with JUCE 8.0.10, the DAW's JUCE version. The upstream source is credited to Paul Kellett and M. I. Hollemans. Every resulting bundle contains the MDA and JUCE license notices and the pinned build script. The open-source JUCE 8 modules use AGPLv3 terms, as stated in the [JUCE license](https://github.com/juce-framework/JUCE/blob/8.0.10/LICENSE.md).

## Build on Windows

From the Alien Studio repository in a Visual Studio x64 developer shell with CMake:

```powershell
cmake -S tools/mda-plugins -B build/mda-plugins
cmake --build build/mda-plugins --config Release --target AlienMdaPlugins
```

To build a smaller selection, configure with `-DALIEN_MDA_PLUGINS="Delay;DX10"`. For an offline build, set `FETCHCONTENT_SOURCE_DIR_JUCE` and `FETCHCONTENT_SOURCE_DIR_MDA` to local checkouts of the pinned revisions. The optional project is independent of the DAW build.

## Load in Alien Studio

1. Open Plugins and select Scan VST3 > Scan a folder (including subfolders).
2. Select `build/mda-plugins/VST3/Release`. Let the existing plugin safety check complete.
3. Add DX10, EPiano, JX10 or Piano as a VST3 instrument. Add effects from the track or master FX browser.

The remaining 20 effects are Ambience, Bandisto, BeatBox, Degrade, Delay, Detune, Dither, Dynamics, Envelope, Image, Limiter, Loudness, Overdrive, RezFilter, RingMod, Shepard, Splitter, Stereo, SubSynth and TestTone. TestTone is a signal generator, so start with a low monitoring volume. Upstream plugins expose JUCE's generic parameter editor. The optional build assigns stable VST3 identifiers for this distribution; sessions using unrelated legacy MDA binaries may need to select their original plugin.


The [PlugInGuru MDA source archive](https://github.com/pluginguru/mda-effects) is another MIT-licensed collection of the original algorithms. Its current wrappers require the discontinued VST 2.4 SDK. Additional effects from that archive would need a VST3 port before Alien Studio can host them.
The optional Windows MDA plugins workflow also builds downloadable VST3 bundles. Run it with ALL to produce the complete suite, or supply a semicolon-separated selection. Pull requests touching the build use Delay and DX10 as representative effect and instrument build checks.

## Verification

Windows x64 Release builds of mda Delay and mda DX10 were scanned and passed AlienPluginCheck quick compatibility tests (load, bus layout, audio processing, state round trip and unload). All 24 upstream processors passed MSVC syntax checks with JUCE 8.0.10, and CMake generated all 24 packaging targets. The other 22 binaries and interactive plugin editors still require runtime verification.
