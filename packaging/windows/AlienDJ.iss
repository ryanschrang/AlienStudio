; Inno Setup script for the optional Alien Studio DJ module (DJ-01).
;
; Build it with tools/build_dj_installer.ps1 (or the "Windows nightly" workflow), which passes:
;   /DAppVersion=0.1.0.123         numeric version; must match the Alien Studio Setup it is built beside
;   /DModuleFile=<path>            AlienDJ.dll from the Release build (build/dj/Release)
;   /DOutputDir=<folder>           where AlienStudio-DJ-Setup-<version>.exe is written
;
; The module is not a program of its own: it installs AlienDJ.dll into the folder where Alien Studio is
; installed, and Alien Studio shows Tools > DJ module... when it finds the file. It needs Alien Studio of
; the same version (the app refuses a module of another version and says so). Uninstalling removes only
; the module; Alien Studio, projects and settings are untouched.

#ifndef AppVersion
  #define AppVersion "0.0.0.0"
#endif
#ifndef ModuleFile
  #error ModuleFile is required: pass /DModuleFile=<path to AlienDJ.dll>
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef LicenseFile
  #define LicenseFile SourcePath + "..\..\LICENSE"
#endif
#ifndef NoticesFile
  #define NoticesFile SourcePath + "..\..\THIRD_PARTY_NOTICES.md"
#endif

[Setup]
; Never change AppId: it is how a newer DJ Setup recognises (and upgrades) an installed module.
AppId={{B3D2A8C4-7E41-4C0B-9A57-5D0E2F6A1C93}
AppName=Alien Studio DJ module
AppVersion={#AppVersion}
AppPublisher=Alien Studio
; Same folder as the main Setup (per user), read from that install when there is one.
DefaultDirName={code:AlienStudioDir}
DisableDirPage=auto
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=AlienStudio-DJ-Setup-{#AppVersion}
LicenseFile={#LicenseFile}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
CreateUninstallRegKey=yes
UninstallFilesDir={app}\uninstall-dj
VersionInfoVersion={#AppVersion}

[Files]
Source: "{#ModuleFile}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#NoticesFile}"; DestDir: "{app}"; DestName: "THIRD_PARTY_NOTICES-DJ.md"; Flags: ignoreversion

[Code]
// The Alien Studio folder: where the main Setup put it, else its default per-user folder.
function AlienStudioDir(Param: String): String;
var
  Path: String;
begin
  if RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{6E0C1B52-5B0F-4F1B-9C47-A11E57D10A7E}_is1', 'InstallLocation', Path) and (Path <> '') then
    Result := RemoveBackslashUnlessRoot(Path)
  else
    Result := ExpandConstant('{localappdata}\Programs\Alien Studio');
end;

function InitializeSetup(): Boolean;
begin
  Result := True;
  if not FileExists(AlienStudioDir('') + '\Alien Studio.exe') then
    if MsgBox('Alien Studio was not found in ' + AlienStudioDir('') + '.' + #13#10 +
              'Install Alien Studio first, then run this Setup. Install the module there anyway?',
              mbConfirmation, MB_YESNO) = IDNO then
      Result := False;
end;
