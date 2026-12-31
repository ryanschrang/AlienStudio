# Installation and setup

This chapter explains how to install Alien Studio, configure your audio device and connect a MIDI controller. Complete these steps once before you start your first project.

## Installing Alien Studio

Alien Studio is distributed as a per-user Windows installer named `AlienStudio-Setup-<version>.exe`. You do not need administrator rights to install it.

There are two kinds of download on the [Releases page](https://github.com/ryanschrang/AlienStudio/releases):

- A **stable version** is a tested release, marked **Latest**. None has been released yet.
- The **[nightly build](https://github.com/ryanschrang/AlienStudio/releases/tag/nightly)** holds the newest changes and is not a tested release.

1. Open the release you want and, under **Assets**, download the **AlienStudio-Setup** file.
2. Run the installer. Alien Studio installs to `%LOCALAPPDATA%\Programs\Alien Studio` and adds a Start menu entry. A desktop shortcut is optional.
3. Start **Alien Studio** from the Start menu.

The installer is not code-signed. If Windows SmartScreen shows "Windows protected your PC", choose **More info › Run anyway**.

To update, run a newer installer. It closes a running copy of Alien Studio and replaces the program files. Your settings, projects and logs in `%APPDATA%\Alien Studio` are kept. To uninstall, open **Windows Settings › Apps**. Uninstalling removes only the program files.

> **Caution:** A newer version of Alien Studio can save projects that an older version cannot open. Back up important projects before you update.

> **Note:** Keep the **Starter Pack** folder next to the application. It contains the built-in sounds that the tutorials and factory presets use. The installer puts it in the correct place for you.

### Building from source

Developers can build Alien Studio with a C++20 compiler, CMake, Visual Studio 2022 and JUCE. CMake downloads JUCE when you configure the project for the first time. The repository README describes the build in detail.

## Configuring audio

Alien Studio plays and records through an audio device that Windows exposes. Configure the device before you play or record.

1. Click **Audio settings** at the upper right of the main window, or press `Ctrl+,`.
2. Select the audio device and a supported driver type.
3. Enable the output pair that feeds your speakers or headphones. If you plan to record, also enable the inputs you will use.
4. Select a sample rate that your device supports.
5. Select a buffer size. Start with a medium value and adjust it later (see below).
6. Close the dialog. The status bar shows the active device, sample rate and buffer size.
7. Play a key on the on-screen piano, or audition a Starter Pack sound, at a low volume to confirm that you hear audio.

### Choosing a buffer size

The buffer size sets how much audio Alien Studio processes at one time.

- A **smaller buffer** reduces latency, which is the delay between playing a note and hearing it. Use a small buffer while you record or play an instrument live.
- A **larger buffer** gives the computer more time to process audio. Use a larger buffer when you mix a project that uses many plugins, or if you hear clicks or dropouts.

> **Caution:** Turn down your speakers or headphones before you change audio devices. Some devices produce a loud click or full-volume noise when they reconnect.

If the device stops working, reconnect it and select it again in **Audio settings**.

### ASIO drivers

![ASIO Compatible logo](../../assets/branding/ASIO-compatible-logo-Steinberg-TM-BW.png)

On Windows, you can use an audio interface through its ASIO® driver. Install the driver from the maker of the interface, then choose the driver type **ASIO** in **Audio settings**. Some drivers set the buffer size only in their own control panel, and some let only one program use the device at a time.

If an ASIO device cannot be opened when Alien Studio starts, the app tries the Windows audio devices. Its own search for a replacement never picks another ASIO driver.

ASIO is a registered trademark of Steinberg Media Technologies GmbH.

## Connecting a MIDI controller

1. Connect the controller to the computer with USB, or through a MIDI interface.
2. Click **MIDI** on the toolbar.
3. Enable the controller's ordinary performance port. If the controller is not listed, click **Refresh**.
4. Play a few notes. The selected instrument should sound.

Alien Studio recognises several controllers automatically. Chapter 11 describes controller profiles, the **Pad Bank** and control surfaces in detail.

## The Starter Pack

The **Starter Pack** contains drum samples, instrument sounds and presets that you can use immediately. Open the **Devices** panel (`Shift+Tab`) and choose **Starter Pack** in the sample browser to audition its content. Use a Starter Pack sound whenever you test a new audio or MIDI setup, because it removes plugins and your own files from the signal path.
