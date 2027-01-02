; Inno Setup script for the Alien Studio Windows installer.
;
; Build it with tools/build_installer.ps1 (or the "Windows nightly" workflow), which passes:
;   /DAppVersion=1.0.123           numeric version shown in Apps & Features
;   /DSourceDir=<folder>           the Release output: "Alien Studio.exe", AlienPluginWorker.exe, "Starter Pack", "Documentation"
;   /DOutputDir=<folder>           where AlienStudio-Setup-<version>.exe is written
;
; Installs per user (no administrator prompt) under %LOCALAPPDATA%\Programs\Alien Studio. Running a newer
; Setup over an existing install upgrades it in place: the same AppId makes Inno Setup replace the files,
; and it closes a running Alien Studio first. Uninstalling never touches projects, settings or logs
; (%APPDATA%\Alien Studio) or anything outside the install folder.

#ifndef AppVersion
  #define AppVersion "0.0.0.0"
#endif
#ifndef SourceDir
  #error SourceDir is required: pass /DSourceDir=<Release output folder>
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

; Repository files, found relative to this script (the build script and the workflow do not need to pass them).
#ifndef SetupIconFile
  #define SetupIconFile SourcePath + "..\..\assets\branding\AlienStudio_Icon_Corrected.ico"
#endif
#ifndef LicenseFile
  #define LicenseFile SourcePath + "..\..\LICENSE"
#endif
#ifndef NoticesFile
  #define NoticesFile SourcePath + "..\..\THIRD_PARTY_NOTICES.md"
#endif

#define AppName "Alien Studio"
#define AppExe "Alien Studio.exe"

[Setup]
; Never change AppId: it is how a newer Setup recognises (and upgrades) an existing install.
AppId={{6E0C1B52-5B0F-4F1B-9C47-A11E57D10A7E}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Alien Studio
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=AlienStudio-Setup-{#AppVersion}
SetupIconFile={#SetupIconFile}
UninstallDisplayIcon={app}\{#AppExe}
LicenseFile={#LicenseFile}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
VersionInfoVersion={#AppVersion}

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Shortcuts:"; Flags: unchecked

[Files]
; Everything the build puts beside the app: the exe, AlienPluginWorker.exe (the app finds it by sibling path),
; the Starter Pack folder and the Documentation folder (the User Manual and What's New PDFs that Help opens).
; Test programs and build leftovers are not in this folder.
Source: "{#SourceDir}\*.exe"; DestDir: "{app}"; Flags: ignoreversion
; Stem separation's runtime (x64 builds) and its licence texts. A build without it has none of these.
Source: "{#SourceDir}\*.dll"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#SourceDir}\*-LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#SourceDir}\*-ThirdPartyNotices.txt"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#SourceDir}\Starter Pack\*"; DestDir: "{app}\Starter Pack"; Flags: ignoreversion recursesubdirs createallsubdirs
; A build from a checkout without the PDFs still packages; Help then opens them on GitHub.
Source: "{#SourceDir}\Documentation\*.pdf"; DestDir: "{app}\Documentation"; Flags: ignoreversion skipifsourcedoesntexist
Source: "{#NoticesFile}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{group}\{#AppName} User Manual"; Filename: "{app}\Documentation\Alien Studio User Manual.pdf"; Check: FileExists(ExpandConstant('{app}\Documentation\Alien Studio User Manual.pdf'))
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent
