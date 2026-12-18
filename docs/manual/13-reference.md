# Reference and troubleshooting
## Essential keyboard shortcuts
| Action | Shortcut or control |
| --- | --- |
| Project New / Open / Save | Ctrl+N / Ctrl+O / Ctrl+S |
| Audio settings | Ctrl+, |
| Command palette | Ctrl+K |
| Devices/editor toggle | Shift+Tab |
| Menus | F10, arrow keys, Escape |
| Typing piano | A W S E D F T G Y H U J |
| Change octave | Z / X outside text fields |
| Piano Roll select | Shift-drag |
| Note clipboard | Ctrl+C / V / D |
| Step recording rest/back | Right / Left |
| Full Song playback | Song mode |
| Return detached editors | View > Dock all views |
| Controller setup | MIDI, Ports, Refresh, Pad Bank |

## Troubleshooting
| Issue | First checks |
| --- | --- |
| No output | Device, enabled output pair, volume and known built-in sound |
| Pattern audible but song silent | Song placements and Song mode |
| Track silent | Mute/solo, volume, output and instrument/audio assignment |
| Controller silent | Connection, ordinary port, destination and note mode |
| Pad short playback | Frame range, Gate and choke group |
| Input unavailable | Interface, driver/input channel and arm |
| Plugin blocked | Scan/problem log, architecture and preflight |
| Missing media | Original path and portable folder |
| Dropouts | Buffer, driver, CPU and disk |
| Layout confusion | Dock views, toggle Devices or reset layout |

## Verification and sources
The application screenshots were taken from a clean installed Windows build. The current Pad Bank and FX dock illustrations are component renders from main with demonstration labels/values. These are real UI components, not a claimed live build of every new feature.

Recent hardware changes (#851/#895/#899) and FX dock (#896) are merged; physical controller and native listening tests are pending. MDA #907 remains draft; only representative plugin runtime checks are complete. MIDI 2.0 endpoints and peer/clock compatibility need real hardware validation. Partial roadmap items are not described as fully available.

[Repository](https://github.com/ryanschrang/AlienStudio) | [Feature checklist](https://github.com/ryanschrang/AlienStudio/blob/main/docs/FEATURE_CHECKLIST.md) | [Roadmap](https://github.com/ryanschrang/AlienStudio/blob/main/docs/ROADMAP.md) | [Change notes](https://github.com/ryanschrang/AlienStudio/tree/main/docs/changes) | [Plugin compatibility](https://github.com/ryanschrang/AlienStudio/blob/main/docs/PLUGIN_COMPATIBILITY.md).

When reporting an issue, include the build commit, Windows audio device/driver, sample rate/buffer, MIDI model, reproduction steps and the relevant scan log. Use a minimal demo project where possible.
