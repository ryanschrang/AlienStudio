# Instruments and VST3 plugins
## Built-in and external instruments
Use the Devices live/step synth browser to search factory sounds, Audition C4, select Use preset or Edit synth. Set Session track instruments in Mixer; Rack channels can have their own synth/sample/plugin. Establish a working built-in sound before diagnosing a third-party instrument.

Open More > Plugins. Scan standard VST3 directories, a containing folder (recursive) or a single plugin. Windows VST3 bundles may be folders ending .vst3; retain the complete bundle.
1. Install a compatible x64 VST3.
2. Scan and complete the existing safety check.
3. Add a synth to an instrument slot or effect to a desired rack.
4. Open the editor, audition and save/reopen a test project.

If a plugin is blocked, inspect the scan/problem logs and check architecture, installation and compatibility. Use bypass/retry/recheck controls as appropriate. The [compatibility guide](https://github.com/ryanschrang/AlienStudio/blob/main/docs/PLUGIN_COMPATIBILITY.md) describes the safety battery.

## MDA suite — draft integration
[PR #907](https://github.com/ryanschrang/AlienStudio/pull/907) adds an optional pinned build for 24 MDA JUCE VST3 plugins. It is still draft at the baseline. The existing VST3 host can use compatible binaries.

Instruments: DX10, EPiano, JX10, Piano.
Effects: Ambience, Bandisto, BeatBox, Degrade, Delay, Detune, Dither, Dynamics, Envelope, Image, Limiter, Loudness, Overdrive, RezFilter, RingMod, Shepard, Splitter, Stereo, SubSynth, TestTone.

On the feature branch:
    cmake -S tools/mda-plugins -B build/mda-plugins
    cmake --build build/mda-plugins --config Release --target AlienMdaPlugins
Scan build/mda-plugins/VST3/Release. The bundles carry the upstream MDA and JUCE licensing/build attribution. Delay and DX10 passed Windows quick compatibility checks; all 24 processor sources passed syntax tests and all packaging targets configured. Runtime/editor tests for the remaining 22 binaries are pending.

The [PlugInGuru MDA archive](https://github.com/pluginguru/mda-effects) uses discontinued VST2 wrappers and would need ports for additional effects.

## State, automation and troubleshooting
Save a project after editing parameters, and verify reopening restores the plugin state. Host automation, plugin presets and plugin identity are distinct. Recent changes include plugin instance rename (#871) and editor tab workflows (#867).

The optional AlienPluginCheck CLI tests plugin loading, bus layout, audio, state round-trip and unload:
    AlienPluginCheck check "C:\path\to\plugins" --quick --no-editor
Read its report and scan logs. If a third-party processor fails, bypass it, check the source/track sound and substitute a known stock effect before retrying. Freeze or bounce performance-heavy tracks where supported; keep the original session.
