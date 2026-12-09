# External Audio Effect (part 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A stock "External Audio Effect" that sends a chain's audio to hardware, brings it back, measures the round trip and compensates it.

**Architecture:** The engine publishes the device's channel pointers for each block as a `HardwareIO`; `PluginRuntime` binds it to external devices when it prepares their slot. The effect is an ordinary `stock::Effect`, so chains, bypass, saving, undo and delay compensation work unchanged.

**Tech Stack:** C++20, JUCE 8, CMake, CTest, MSVC on Windows x64.

**Spec:** `docs/superpowers/specs/2026-12-08-external-hardware-devices-design.md`. Parts 2 and 3 get their own plans.

## Global Constraints

- No allocation, lock, blocking call or logging in the audio callback.
- No new dependency. Original code only.
- Sends never use outputs 1 or 2; the mix goes to outputs 1 and 2 only.
- Latency is clamped to `0 .. PluginRuntime::maxDelay` (96,000 samples).
- A project without the device sounds and exports exactly as before.
- Do not edit `docs/ROADMAP.md` or `docs/FEATURE_CHECKLIST.md`.
- Build one target at a time, never concurrently:
  `cmake --build build --config Release --target <T> --parallel 1 -- /p:CL_MPCount=1`
- Branch `hardware/external-audio-effect`, cut from `hardware/external-devices-design`.
- Commit messages end with the session's `Co-Authored-By` line.

## Review Focus

1. A saved send or return channel that the current device does not have (laptop without the interface): the project loads, the device says the channel is unavailable, nothing crashes. (Task 2)
2. NaN, Inf or huge audio coming back from hardware or going out: send is finite and within ±1, return is finite. (Task 2)
3. Audio device restarted or changed during a ping: the ping ends as failed and the old latency stays. (Task 3)
4. A ping that hears its own click through the interface's direct monitoring or a constant hum: noise above the threshold ceiling fails the ping instead of reporting 0. (Task 3)
5. A saved latency larger than the host limit in a hand-edited project: clamped, not refused. (Task 2)

## What the user sees (pattern checklist)

Reference: the stock effect editors in `src/StockEffectEditors.h` (18 of them).

| Position | Write it as | Settled by |
| --- | --- | --- |
| Window frame and header | subclass `EffectEditor`; accent `ui::colours::accent`, 640 wide | all 18; accent is the common one |
| Continuous controls | `addKnob` + `layoutKnobs` | shared piece, whole family |
| Choice from a list | `juce::ComboBox`, 32 px row, as in `DelayEditor` | the 3 editors with menus (Saturator, Delay, Filter) |
| Captions | `ui::drawCaption` | shared helper in `StudioTheme.h` |
| Ping action | `juce::TextButton` "Ping" (new in stock editors; the request names it) | request |
| Status line | one line of `ui::drawCaption` text under the menus | shared helper; no family instance |

New words for the user to read: "Send", "Return", "Ping", "Send gain", "Return gain", "Mix", "Offset", and the status
messages quoted in Tasks 2 and 3.

## File structure

| File | Responsibility |
| --- | --- |
| `src/HardwareIO.h` (new) | The per-block channel view and the `HardwareDevice` binding interface |
| `src/ExternalEffect.h` (new) | `stock::ExternalEffect`: routing, dry delay, ping, state |
| `src/AudioDeviceSettings.h` (new) | Load and save the device XML |
| `tests/ExternalDeviceTests.cpp` (new) | Fake loopback hardware and all tests below |
| `src/ToneEngine.{h,cpp}`, `src/PluginRuntime.h`, `src/PluginHost.h` | Publish, bind, poll |
| `src/StockEffects.h`, `src/StockEffectEditors.h` | Catalogue entry 18 and its editor |
| `src/WavExport.h`, `src/SessionProject.h`, `src/MainComponent.h` | Refusal, format 70, settings |

---

### Task 1: Hardware channels through the engine

**Files:** Create `src/HardwareIO.h`, `tests/ExternalDeviceTests.cpp`; modify `CMakeLists.txt` (copy the
`StockEffectsTests` block), `src/ToneEngine.cpp:96-108` and the output loop near line 692, `src/PluginRuntime.h`
(`prepareSlot`).

**Interfaces (produces):**

```cpp
namespace alien {
struct HardwareIO {
    const float* const* inputs{}; std::atomic<int> inputCount{0};   // the window reads the counts
    float* const* outputs{};      std::atomic<int> outputCount{0};
    int offset{};                 // first sample of this block in the device buffers
    int deviceBlock{};            // the device's buffer size
    const float* input(int channel) const noexcept;   // null when absent; already offset
    float* send(int channel) const noexcept;          // null when absent or channel < 2; already offset
};
struct HardwareDevice {
    virtual ~HardwareDevice() = default;
    virtual void bindHardware(const HardwareIO*) noexcept = 0;
};
}
// PluginRuntime member:  alien::HardwareIO hardware;
```

- [ ] Write failing tests `hardwareViewRefusesMainOutputs` (`send(0)`, `send(1)`, `send(99)`, `send(-1)` are null; `send(2)` is `outputs[2] + offset`; `input` likewise from 0) and `mixStaysOnOutputsOneAndTwo` (drive a `ToneEngine` with a playing note and 4 outputs pre-filled with 0.5: channels 0-1 non-zero, channels 2-3 exactly 0).
- [ ] Build `ExternalDeviceTests`, run `ctest --test-dir build -C Release -R ExternalDeviceTests`; expect failure.
- [ ] Implement: set `plugins->hardware` before each `renderBlock` (same `offset` as the sub-block); at the start of `renderBlock` zero channels 2 and up; the final loop writes channels 0 and 1 only. `prepareSlot` calls `bindHardware(&hardware)` when `dynamic_cast<HardwareDevice*>` succeeds. Offline (`inputs == nullptr`) leaves `inputCount` 0.
- [ ] Run the new test, `ToneEngineTests` and `MixerRoutingTests`; all pass.
- [ ] Commit `Hardware channel view for devices; keep the mix on outputs 1-2`.

### Task 2: The effect

**Files:** Create `src/ExternalEffect.h`; modify `src/StockEffects.h` (catalogue entry
`{"external", "External Audio Effect", "Sends the chain to outboard hardware and brings it back, delay compensated"}`,
array size 19, `create`), `tests/StockEffectsTests.cpp`.

**Interfaces (consumes `HardwareIO`, `HardwareDevice`; produces):**

```cpp
namespace alien::stock {
namespace external { inline constexpr const char *sendGain = "sendGain", *returnGain = "returnGain", *mix = "mix", *offset = "offset"; }
class ExternalEffect final : public Effect, public HardwareDevice {
public:
    struct Port { int first{-1}; bool stereo{true}; };       // first < 0: none
    Port sendPort() const noexcept;  Port returnPort() const noexcept;
    void setSendPort(Port);  void setReturnPort(Port);       // message thread
    void setMeasured(int samples, double rate, int deviceBlock);
    int measuredSamples() const noexcept;                    // converted to the current rate
    bool measurementStale() const noexcept;                  // rate or device buffer differs
    juce::String problem() const;                            // empty when both channels exist
};
}
```

Ports and measurement are properties of `parameters.state` (so the base class saves them), mirrored into atomics for
the audio thread; `setStateInformation` refreshes the mirrors. Ranges: `sendGain`, `returnGain` -24..+24 dB
default 0; `mix` 0..1 default 1; `offset` -100..+100 ms default 0.
Reported latency = `clamp(measuredSamples() + round(offset * rate / 1000), 0, PluginRuntime::maxDelay)`.
Every change to a port or measurement calls `updateHostDisplay` with `nonParameterStateChanged`.
Mono send puts `0.5 * (L + R)` on one channel; mono return feeds both sides. Send samples are added (two devices
sum), sanitised and clipped to ±1.

- [ ] Write failing tests, using a `Loopback` fixture (4 in, 4 out, a delay line of `D` samples from output n to input n-2, processed in 512-sample blocks):
  - `sendLandsOnChosenChannelsOnly`: send (2, stereo) writes outputs 2-3, leaves 0-1 untouched; port (0) writes nothing.
  - `returnReplacesSignalAtFullMix`: D=1000, measured 1000: an impulse comes out at sample 1000, gain 1.
  - `dryIsAlignedWithReturn`: mix 0.5, D=1000: one impulse of height 1 at sample 1000, nothing at 0.
  - `latencyIsClamped`: measured 200000 reports 96000; offset -100 ms with measured 0 reports 0.
  - `missingChannelsAreSilentAndNamed`: ports (6)/(6) on the 4-channel fixture: output silent at mix 1, `problem()` is "Output 7 is not available" ("Input 7 is not available" for the return alone); outputs 1-2 chosen as send gives "Outputs 1 and 2 carry the mix".
  - `hostileAudioStaysFinite`: NaN, Inf and 1e9 in both directions.
  - `sharedSendSums`: two bound effects on output 3 give the sum (clipped).
  - `stateRoundTrip`: ports, measurement and parameters survive get/set.
- [ ] Add `problem()` text "Shared with another device" when `HardwareIO` use counts exceed one: each sender marks its channels in `HardwareIO`; at the start of the next block a channel marked twice sets a bit in `std::atomic<std::uint32_t> sharedSends` and the marks are cleared; test `sharedSendIsReported`.
- [ ] Run; expect failure. Implement `ExternalEffect` (dry ring of `maxDelay + 1` allocated in `prepareToPlay`).
- [ ] In `StockEffectsTests`, change the count to 19 and make its `make()` and hosted-runtime helpers bind a `Loopback` with D = 512 for `external`; keep every other assertion.
- [ ] Run `ExternalDeviceTests`, `StockEffectsTests`, `PluginPanelTests`, `ProjectControllerTests`; all pass, including the allocation test.
- [ ] Commit `External Audio Effect: send, return and aligned dry/wet`.

### Task 3: Latency ping

**Files:** modify `src/ExternalEffect.h`, `src/PluginHost.h` (`poll`), `tests/ExternalDeviceTests.cpp`.

**Interfaces (produces):**

```cpp
enum class PingState { idle, listening, measuring, done, noSignal, tooNoisy };
void startPing() noexcept;               // message thread
PingState pingState() const noexcept;
bool collectPing();                      // message thread: applies a finished ping; true when latency changed
```

Algorithm, all on the audio thread: listen 4096 samples for the return's peak `n`; if `n > 0.1` end `tooNoisy`;
threshold `max(0.02, 4 * n)`; write one sample of 0.25 (-12 dBFS) to the send; count samples until `|return| > threshold`;
after `2 * rate` samples end `noSignal`. While pinging, the effect's output is silent. `prepareToPlay` ends a running
ping as `noSignal`. `PluginHost::poll` calls `collectPing` on every external device, then `reserveAlignment()`.

- [ ] Write failing tests: `pingFindsKnownDelay` for D = 513, 1000, 4097 (exact, across block boundaries); `pingTimesOutOnSilence` (state `noSignal`, old measurement kept); `pingRefusesNoise` (0.3 constant on the return gives `tooNoisy`); `restartEndsPing`; `pingAllocatesNothing`; `alignmentAfterPing`: two tracks in a hosted runtime, one with the effect over the loopback, impulses line up to the sample after `host.poll()`.
- [ ] Run; expect failure. Implement. Status strings: "Measuring...", "No signal came back", "Too much noise on the return", "Measured at a different setting, ping again".
- [ ] Run `ExternalDeviceTests`, `PluginRuntimeTests`; pass.
- [ ] Commit `External Audio Effect: latency ping`.

### Task 4: No silent renders, and format 70

**Files:** modify `src/WavExport.h` (before the engine is prepared, near line 185), `src/SessionProject.h:33`,
`tests/ExternalDeviceTests.cpp`, any test that pins format 69.

**Interfaces (produces):**
`juce::String externalDeviceBlockingRender(const SessionProjectData&, int freezeTrack);` in `WavExport.h`, empty when
nothing blocks. It checks track racks, `masterPlugins`, `returnPlugins` and `busPlugins`; skips bypassed effects and
frozen tracks; when freezing, checks only that track's rack.

Message: `"<chain> has an External Audio Effect, which only runs on the audio device. Bypass it to render."` where
`<chain>` is the track name or "Track n", "Master", "Return A", or the bus name.

- [ ] Write failing tests: `exportRefusesActiveExternalEffect` (track, master, return, bus; no file written, existing file unchanged), `bypassedExternalEffectExports`, `freezingAnotherTrackStillWorks`.
- [ ] Run; expect failure. Implement; call it for export, stems and freeze. Bump `sessionProjectFormatVersion` to 70, prefixing the comment with `70: External Audio Effect;`.
- [ ] Run `ExternalDeviceTests`, `SessionProjectTests`, `ExportFormatTests`; pass.
- [ ] Commit `Refuse offline renders through hardware; project format 70`.

### Task 5: The device window

**Files:** modify `src/StockEffectEditors.h`, `src/ToneEngine.h` (channel names accessor if none), tests.

**Interfaces:** `class ExternalEditor final : public EffectEditor`, registered in `makeEditor` for `catalog[18]`.
Follow the checklist above. Menus: "None", then each pair "3-4" and single "3" (sends start at output 3; returns at
input 1), numbered among enabled channels. `HardwareIO::outputCount` and `inputCount` supply the lists, refreshed in
`tick()`; a saved channel that is absent stays selected, labelled "n (unavailable)". Ping is disabled without both
ports or while measuring. The status line shows, in priority: `problem()`, the ping state text, the stale text, else
"Latency: n samples (x.x ms)".

- [ ] Write failing tests: `editorListsNoMainOutputsAsSends`, `editorKeepsAbsentChannel`, `editorPingDisabledWithoutPorts`, `editorShowsMeasuredLatency`.
- [ ] Run; expect failure. Implement.
- [ ] Run `ExternalDeviceTests`, `StockEffectsTests`; pass. Render the editor to a PNG in the test and look at it.
- [ ] Run `ui-consistency:verifying` against the checklist.
- [ ] Commit `External Audio Effect: device window`.

### Task 6: Outputs and saved device settings

**Files:** Create `src/AudioDeviceSettings.h`; modify `src/MainComponent.h:285` and `:1605`, tests.

**Interfaces (produces):**
`juce::File audioDeviceSettingsFile();` (`userApplicationDataDirectory/Alien Studio/AudioDevice.xml`),
`std::unique_ptr<juce::XmlElement> loadAudioDeviceSettings(const juce::File&);`,
`bool saveAudioDeviceSettings(const juce::File&, const juce::XmlElement*);` (null writes nothing).

- [ ] Write failing tests: `deviceSettingsRoundTrip`, `damagedDeviceSettingsIgnored`, `nullStateKeepsFile`.
- [ ] Run; expect failure. Implement. Startup uses `audio.initialise(0, 2, saved.get(), true)`; save from a `ChangeListener` on the manager; the selector's output maximum becomes `alien::maxTrackInputs`.
- [ ] Run tests; build `AlienStudio`. Launch it, enable an input in Audio settings, close, relaunch, and confirm it is still enabled. Report the result.
- [ ] Commit `Remember audio device settings; allow up to 32 outputs`.

### Task 7: Finish

- [ ] Add `docs/changes/WS-1-external-audio-effect.md` in the format of `docs/changes/README.md`, with `checklist:` stating that no hardware was connected.
- [ ] Build each test target in turn, then run `ctest --test-dir build -C Release`; record the totals.
- [ ] Copy the Release `Alien Studio.exe` to `build-test/external-audio-effect/`.
- [ ] Push and open a pull request with test instructions. List as unverified: real round-trip accuracy, driver latency behaviour, sound through real gear.
