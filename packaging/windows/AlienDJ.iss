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
; Same folder as Alien Studio, per-user or all-users, read from that install. An earlier DJ install
; never decides the folder or the rights: a module anywhere but beside the app is not loaded.
UsePreviousAppDir=no
UsePreviousPrivileges=no
DefaultDirName={code:AlienStudioDir}
DisableDirPage=auto
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=commandline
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
// Where the main Setup recorded Alien Studio under one registry root, or ''.
function InstalledUnder(Root: Integer): String;
begin
  if RegQueryStringValue(Root, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{6E0C1B52-5B0F-4F1B-9C47-A11E57D10A7E}_is1', 'InstallLocation', Result) and (Result <> '') then
    Result := RemoveBackslashUnlessRoot(Result)
  else
    Result := '';
end;

// The Alien Studio folder: the install these rights can write to first, then the main Setup's default.
function AlienStudioDir(Param: String): String;
begin
  if IsAdminInstallMode then
  begin
    Result := InstalledUnder(HKLM64);
    if Result = '' then Result := InstalledUnder(HKCU);
    if Result = '' then Result := ExpandConstant('{commonpf64}\Alien Studio');
  end
  else
  begin
    Result := InstalledUnder(HKCU);
    if Result = '' then Result := InstalledUnder(HKLM64);
    if Result = '' then Result := ExpandConstant('{localappdata}\Programs\Alien Studio');
  end;
end;

function InitializeSetup(): Boolean;
var
  Code: Integer;
begin
  Result := True;
  Log('Alien Studio folder: ' + AlienStudioDir(''));
  // An all-users Alien Studio is in Program Files: start again as administrator.
  if not IsAdminInstallMode and (InstalledUnder(HKCU) = '') and (InstalledUnder(HKLM64) <> '') then
  begin
    Result := False;
    if WizardSilent then
      Log('Alien Studio is installed for all users: run this Setup as administrator with /ALLUSERS.')
    else if not ShellExec('runas', ExpandConstant('{srcexe}'), '/ALLUSERS ' + GetCmdTail, '', SW_SHOWNORMAL, ewNoWait, Code) then
      MsgBox('Alien Studio is installed for all users, so this Setup needs administrator rights.' + #13#10 + SysErrorMessage(Code), mbError, MB_OK);
    Exit;
  end;
  if not FileExists(AlienStudioDir('') + '\Alien Studio.exe') then
    if SuppressibleMsgBox('Alien Studio was not found in ' + AlienStudioDir('') + '.' + #13#10 +
              'Install Alien Studio first, then run this Setup. Install the module there anyway?',
              mbConfirmation, MB_YESNO, IDNO) = IDNO then
      Result := False;
end;
