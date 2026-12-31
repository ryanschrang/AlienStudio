# Welcome to Alien Studio

Alien Studio is an original, open-source digital audio workstation (DAW) for Windows 11. It brings pattern-based beat making, clip-based live performance, linear arrangement, audio recording, mixing and plugin hosting (VST3 and CLAP) together in one application and one shared project. This manual explains how each part of Alien Studio works and how the parts fit together.

## About this manual

This manual is written for musicians, producers and engineers of every level. If you are new to Alien Studio, read Chapter 2 to install and configure the application, then follow the guided session in Chapter 3. Chapter 4 introduces the main window. The chapters that follow are reference chapters organised by workspace. You can read them in any order.

The appendices list keyboard shortcuts, troubleshooting steps, specifications and a glossary of terms. An index of controls and features follows the appendices.

This edition describes Alien Studio as of December 31, 2026 (main branch commit 60d86fb6). The screenshots show the Windows application of December 23, 2026. The pictures of the chord and session player windows, the chord track, the step grid and the DJ module are newer. The pictures of the Pad Bank and the FX device dock are older, so a few of their controls can look slightly different in your version.

## Conventions used in this manual

The following conventions are used throughout this manual:

| Convention | Meaning |
| --- | --- |
| **Bold text** | A control, button, menu, panel or workspace that you can see on screen, for example **Song mode** or **Audio settings**. |
| **File › Export song...** | A menu path: choose **Export song...** from the **File** menu. A command that ends in an ellipsis (...) opens a dialog. |
| `Ctrl+S` | A keyboard shortcut. Hold the first key and press the second. |
| Click, double-click, right-click | Use the left mouse button once, twice quickly, or the right mouse button once. |
| Drag | Hold the left mouse button while you move the pointer, then release it. |

Numbered lists describe procedures. Complete the steps in order. Bulleted lists describe options or facts that have no fixed order.

> **Tip:** Tips suggest a faster method or a good practice.

> **Note:** Notes give important background information or describe a limit of the feature.

> **Caution:** Cautions warn about a risk of data loss, unexpected loud audio or damage to equipment.

## System requirements

| Item | Requirement |
| --- | --- |
| Operating system | Windows 11, 64-bit (x64) |
| Audio | A Windows audio device. A dedicated audio interface is recommended for recording and low-latency playing. |
| MIDI (optional) | A USB MIDI keyboard, pad controller or MIDI interface recognised by Windows |
| Plugins (optional) | 64-bit (x64) VST3 and CLAP instruments and effects |
| Storage | Space for the application, the Starter Pack and your recordings. Recording streams audio to disk, so use a fast local drive. |
| Optional tools | A separate FFmpeg executable for MP3 and M4A export. The DJ module, which has its own installer (Chapter 15). |

## Licence

This version of Alien Studio is released under the GNU General Public License, version 3 (GPLv3). The source code and build instructions are available in the [Alien Studio repository](https://github.com/ryanschrang/AlienStudio). Third-party components, the Starter Pack content and the plugins you install have their own licences. The application installer includes the third-party notices.

## Getting help

- Hover the pointer over any control. The status bar at the bottom of the main window shows a short hint for it.
- Press `Ctrl+K` to open the command palette and search for a command by name.
- See Appendix B for solutions to common problems.
- To report a problem, open an issue in the [Alien Studio repository](https://github.com/ryanschrang/AlienStudio/issues). Include the details listed in Section B.5.
