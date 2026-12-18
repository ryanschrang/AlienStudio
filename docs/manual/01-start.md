# Getting started
## Install and launch
Alien Studio is an original, open-source DAW for Windows 11. This edition documents main at **5ffeb3fe**, December 18, 2026. The supported release capacity is 32 Session tracks and 64 scenes. A new project starts with a smaller grid.

Obtain a Windows build from the [repository](https://github.com/ryanschrang/AlienStudio) or build the application with C++20, CMake, Visual Studio and JUCE. Keep the included Starter Pack alongside the application. Launch Alien Studio, then File > New (Ctrl+N) for an empty project. Ctrl+S saves it. Use Save portable to collect media; keep its adjacent media folder together with the project.

The application is GPL-licensed. Dependencies and plugins have their own licenses. Source and build instructions are linked in the repository.

## Set up audio
1. Open Audio settings at the upper right, or Ctrl+,.
2. Select a Windows audio device and supported driver type. Enable the output feeding your speakers or headphones.
3. Choose a sample rate supported by the device. Start with a practical buffer size; smaller buffers improve playing response, larger buffers provide processing time.
4. Confirm the device, rate and buffer displayed on the status bar.
5. Audition the on-screen piano or a Starter Pack sound at a comfortable level. If the device fails, reconnect it and reselect it in Audio settings.

The Windows audio checklist records physical device and latency acceptance. A passing offline audio test does not establish audible playback or driver behavior on your setup.

## Make your first beat
![Steps workspace: steps 1, 5, 9 and 13 active.](screenshots/steps.png)
1. Select Steps and click steps 1, 5, 9 and 13. Use the inspector to set each selected note's pitch and velocity.
2. Press Play. With Song mode off, the selected view plays its own pattern or clip context.
3. Select Rack to make a multichannel beat. Put Kick on steps 1, 5, 9 and 13, Snare or Clap on 5 and 13, and Hat on alternating eighth-note steps.
4. Click Play, adjust tempo and swing, then save.
5. Make a melody in Piano Roll, place a pattern or clip in Song, enable Song mode and export from the Song workspace.

CHECK: Reopen a test project to confirm its patterns and media survive saving. A complete first project has an audible clip or pattern, an arrangement and a rendered audio file.
