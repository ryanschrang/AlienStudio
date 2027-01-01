# Alien Studio installers

There are two kinds of download:

- **Stable version:** none has been released yet. When one is, it will be on [Releases](https://github.com/ryanschrang/AlienStudio/releases), marked **Latest**.
- **Nightly build:** the [nightly](https://github.com/ryanschrang/AlienStudio/releases/tag/nightly) is whatever was last merged to `main`, not a tested release.

Compare the download with the matching entry in `SHA256SUMS.txt` using `Get-FileHash` on Windows, `shasum -a 256` on Mac or `sha256sum` on Linux. A checksum detects corruption. It does not authenticate the publisher.

## macOS (experimental)

Open the universal DMG and drag Alien Studio to Applications. The target is macOS 12 or newer on Intel and Apple Silicon. Allow microphone access for recording. Gatekeeper may block the ad-hoc signed nightly. For normal distribution use a notarized build.

## Linux x86-64 (experimental)

Builds target Ubuntu 24.04 and require compatible system libraries, including ALSA, X11 and font libraries. JACK is optional. Choose one format from the release and run the matching command from a directory containing only that version.

- Debian or Ubuntu — `sudo apt install ./AlienStudio-*.deb`
- Fedora — `sudo dnf install ./AlienStudio-*.rpm`
- AppImage — `chmod +x AlienStudio-*.AppImage` then `./AlienStudio-*.AppImage`. If FUSE is unavailable, try `--appimage-extract-and-run`. This image relies on host libraries and may fail on older distributions.

Launch an installed package from the application menu or run `alienstudio`. Remove it with `sudo apt remove alienstudio` or `sudo dnf remove alienstudio`. For AppImage, delete the downloaded file.

## Windows

Alien Studio ships as a per-user Windows installer, `AlienStudio-Setup-<version>.exe`, built with
[Inno Setup 6](https://jrsoftware.org/isinfo.php). Every merge to `main` can publish a new one to the
rolling **nightly** pre-release.

## For testers

1. Open the repository's Releases page and the **Alien Studio nightly** pre-release.
2. Download `AlienStudio-Setup-<version>.exe` and run it. No administrator rights are needed; it installs
   to `%LOCALAPPDATA%\Programs\Alien Studio` and adds a Start menu entry (a desktop shortcut is optional).
3. To update, run a newer Setup. It recognises the existing install, closes a running Alien Studio, and
   replaces the files in place. Settings, projects and logs (`%APPDATA%\Alien Studio`) are kept.
4. Uninstall from Windows Settings > Apps. That removes only the installed files.

A nightly is whatever was last merged, not a tested release. A newer build can save projects that an older
one cannot open (the project format number goes up), so back up important projects before updating.
The installer is **not code signed**, so Windows SmartScreen shows "Windows protected your PC": choose
More info > Run anyway.

There is no in-app "check for updates" yet: updating is running the newer Setup.

## What gets built

| Piece | Where |
| --- | --- |
| Installer script | `packaging/windows/AlienStudio.iss` |
| Local build script | `tools/build_installer.ps1` |
| Nightly workflow | `.github/workflows/windows-nightly.yml` |

The Setup contains everything the Release build puts beside the app: `Alien Studio.exe`,
`AlienPluginWorker.exe` (the app finds it by sibling path) and the `Starter Pack` folder, plus the
third-party notices.

## Version numbers

Every program, installer and release is `1.0.<build number>`, for example `1.0.3450`. The build number is the
number of commits in the checkout (`git rev-list --count HEAD`), worked out by `cmake/AlienVersion.cmake` at build
time, so local builds, CI and the nightly agree for the same commit and each new commit on `main` is higher,
which is what lets a newer Setup upgrade an older install (including the earlier `0.1.0.x` nightlies). The
About dialog also shows the short commit hash, with a `+` for uncommitted changes. `1.0` comes from `project()`
in `CMakeLists.txt`. A shallow clone or a source archive without git gives build number 0; set
`ALIEN_BUILD_NUMBER` to choose one.

## Download links

Every release carries each file twice: once with the version in its name and once without, for example
`AlienStudio-Setup-1.0.3450.exe` and `AlienStudio-Setup.exe`. Link to the name without a version, because
publishing a nightly deletes the previous nightly's versioned files:

- Nightly: `https://github.com/ryanschrang/AlienStudio/releases/download/nightly/AlienStudio-Setup.exe`
- Newest stable version: `https://github.com/ryanschrang/AlienStudio/releases/latest/download/AlienStudio-Setup.exe` (works once a stable version is published)

The other names are `AlienStudio-DJ-Setup.exe`, `AlienStudio-macos-universal.dmg` and `AlienStudio-linux-x86_64`
with `.deb`, `.rpm` or `.AppImage`. `packaging/publish.sh` makes the copies and `SHA256SUMS.txt` lists both sets.

## Release process

### Making a nightly the stable version

1. Choose a nightly that passed the listening and install checks. Its release notes give the version and the full commit.
2. Tag that commit and push the tag: `git tag v1.0.3450 <commit>`, then `git push origin v1.0.3450`. The number must be
   that commit's own version. The installer workflow rebuilds it and makes a **draft** release.
3. Install from the draft's files and check them as described below.
4. On GitHub, edit the draft, tick **Set as the latest release** and publish it. Leave **pre-release** off, or the
   `latest` links do not find it.
5. In the wiki's Home page, this page, the README and the manual's setup chapter, replace "none has been released yet" with the
   `releases/latest/download/` links above. They then follow every later stable version without another edit.

### Details

**Actions → Alien Studio installers → Run workflow** builds artifacts only. Packaging pull requests also build without publishing. The Windows CI suite runs separately. After a qualifying push to main, all three platform jobs must succeed before the rolling nightly is updated. The Windows DJ installer remains separate.

For a stable candidate, push a tag matching the version of the tagged commit, e.g. `v1.0.3450` (`cmake -DSOURCE_DIR=<checkout> -DPRINT=ON -P cmake/AlienVersion.cmake` prints it). This creates a **draft** with six installers, each under a versioned and a fixed name, and checksums. Only create the tag from a reviewed commit with passing CI. Review JUCE, bundled content, dependency notices and corresponding source availability before publishing.

For a Developer ID build on a Mac, configure the universal Release build as in the workflow. Set `MAC_SIGN_IDENTITY` to a local Developer ID Application identity and `MAC_NOTARY_PROFILE` to a notarytool keychain profile. Run `bash packaging/macos/package.sh 1.0.3450` with the candidate version from a clean build. The host and worker allow loading third-party plug-ins. Keep credentials out of the repository. Sign Windows installers with Authenticode before distribution. Replace draft assets, under both names, with signed copies and regenerate `SHA256SUMS.txt` over the final files.

Before publishing, install on clean machines, check launch and uninstall, load the Starter Pack and manuals, record and play back audio and MIDI, scan and load a sandboxed plugin, then reopen a saved project on another OS. Check both Mac architectures and each Linux format. Record the results in the release notes.

## Building the Windows installer locally

```powershell
winget install JRSoftware.InnoSetup
cmake --build build --config Release --target AlienStudio
./tools/build_installer.ps1
```

The Setup is written to `build/installer`.

## Not done yet

- In-app update check and one-click update (planned: Velopack or WinSparkle reading the release feed).
- Code signing. A certificate (or Azure Trusted Signing) removes the SmartScreen warning.
- Windows 11 hand checks of the Setup: install, upgrade over an older install, uninstall, and launching
  from the Start menu on a clean machine.
