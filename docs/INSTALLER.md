# Windows installer and nightly builds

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
third-party notices. The version is `<CMake project version>.<workflow run number>`, so each nightly is
higher than the last, which is what lets a newer Setup upgrade an older install.

The workflow runs on pushes to `main` (not for docs-only changes) and by hand (Actions > Windows nightly
installer > Run workflow). It builds Release and the installer, uploads the Setup as a workflow artifact
and, for `main`, replaces the assets on the `nightly` pre-release and moves the `nightly` tag to that
commit. It does not run the test suite: `Windows C++ CI` gates every pull request before it merges. A
pull request that changes `packaging/`, the build script or the workflow builds the Setup without
publishing, to prove it still works.

## Building one locally

```powershell
winget install JRSoftware.InnoSetup
cmake --build build --config Release --target AlienStudio
./tools/build_installer.ps1 -Version 0.1.0.1
```

The Setup is written to `build/installer`.

## Not done yet

- In-app update check and one-click update (planned: Velopack or WinSparkle reading the release feed).
- A separate stable channel promoted by a tag.
- Code signing. A certificate (or Azure Trusted Signing) removes the SmartScreen warning.
- Windows 11 hand checks of the Setup: install, upgrade over an older install, uninstall, and launching
  from the Start menu on a clean machine.
