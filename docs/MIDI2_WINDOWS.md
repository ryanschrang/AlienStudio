# MIDI 2.0 on Windows (MIDI-10)

Checked against Microsoft's own sources on 2026-12-30.

## What the facts are

- Windows 11 25H2 and later include the Windows MIDI Services **service** and its USB and loopback transports.
  Windows 11 24H2 has an older service that will not get the API.
- The **API** (`Windows.Devices.Midi2`) is not in Windows yet. Until it is, an app carries
  `Windows.Devices.Midi2.dll` and `.pri` beside its exe. There is no separate runtime installer to run.
- Current package: `Windows.Devices.Midi2.0.99.107-preview.15.nupkg` (106,405,704 bytes), attached to the
  [inbox-preview-15 release](https://github.com/microsoft/MIDI/releases/tag/inbox-preview-15). It is not on nuget.org.
  Preview 17 (2026-12-14) says to keep building against it.
- Licence: the [repository](https://github.com/microsoft/MIDI/blob/main/LICENSE) is MIT, and the package's nuspec
  on the main branch says MIT.
- Microsoft also sets
  [go-live terms](https://github.com/microsoft/MIDI/releases/tag/inbox-preview-11) for shipping the preview DLL.
  Whoever distributes it agrees to: have a way to remove it once Windows has its own; keep up with new previews;
  tell users a preview API is used; not ship it below Windows 11 25H2; report problems; and tell users about the
  1.0 version.

## How the app meets those terms

- The installer puts the two files only on build 26200 or later, and removes old copies on every upgrade.
- When MIDI 2.0 is available the MIDI panels say it uses Microsoft's preview API.
- When Windows carries its own copy, Windows uses that one.

## Building with it

1. `tools/fetch_windows_midi_services.ps1 -Destination <folder>` downloads the package, checks its SHA-256 and unpacks it.
2. Configure with `-DALIEN_WINDOWS_MIDI_SERVICES=ON -DALIEN_WINDOWS_MIDI_SERVICES_PACKAGE=<folder>`.
   `tools/agent_build.sh setup` does this itself when `<folder>` is `build-deps/wms`.

The nightly installer and Windows CI do both. The repository owner approved the download and the go-live terms on
2026-12-30. The CMake default is OFF. A build without it starts and uses MIDI 1.0 everywhere, as does a build with it on a PC that
has no service or no API DLL.

## What works through it

- MIDI In: a MIDI 2.0 endpoint can be chosen in the MIDI row, with the driver's arrival times. System Exclusive
  reaches the SysEx librarian. Registered and assignable controllers arrive as RPN and NRPN messages.
- MIDI Out: UMP endpoints are listed per track, with an opt-in for MIDI 2.0 packets.

Not yet: MIDI-CI, per-note controllers, and more than 7-bit (or 14-bit) resolution inside the app. A MIDI 2.0
input does not go through controller profiles, the Pad Bank or step entry.

## macOS and Linux

The same code uses JUCE's Core MIDI and ALSA backends; nothing extra is downloaded, linked or licensed.

- **macOS:** endpoints report MIDI 2.0 from macOS 15. On older versions JUCE reads every device as MIDI 1.0, so none
  is listed as MIDI 2.0, and the MIDI 1.0 ports work as before. The app still targets macOS 12.
- **Linux:** needs a kernel with UMP support (6.5 or later) and alsa-lib 1.2.10 or later.
- CI compiles the app on both. Its tests run only on Windows, and MIDI 2.0 has not been run on either system.

## Needs a real MIDI 2.0 device

Enumeration and hot-plug, input timing, output and MIDI 2.0 packets on the device side, SysEx dumps over UMP,
and the preview DLL activating on a clean 25H2 PC. Windows' loopback endpoints can cover part of this.
