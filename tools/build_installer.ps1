<#
.SYNOPSIS
  Builds AlienStudio-Setup-<version>.exe from a Release build, with Inno Setup 6.

.PARAMETER SourceDir
  The Release output folder: "Alien Studio.exe", AlienPluginWorker.exe and "Starter Pack".
  Default: build/AlienStudio_artefacts/Release.
.PARAMETER Version
  Optional check (for example 1.0.123). Default: the version stamped into "Alien Studio.exe"; a different value is refused.
.PARAMETER OutputDir
  Where the Setup is written. Default: build/installer.

Needs Inno Setup 6 (ISCC.exe on PATH or in its default install folder): winget install JRSoftware.InnoSetup
#>
param(
    [string]$SourceDir = "build/AlienStudio_artefacts/Release",
    [string]$Version = "",
    [string]$OutputDir = "build/installer"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

$iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
    foreach ($dir in "${env:ProgramFiles(x86)}\Inno Setup 6", "$env:ProgramFiles\Inno Setup 6", "$env:LOCALAPPDATA\Programs\Inno Setup 6") {
        if (Test-Path "$dir\ISCC.exe") { $iscc = "$dir\ISCC.exe"; break }
    }
}
if (-not $iscc) { throw "Inno Setup 6 was not found. Install it with: winget install JRSoftware.InnoSetup" }

$src = Resolve-Path (Join-Path $root $SourceDir)
foreach ($need in "Alien Studio.exe", "AlienPluginWorker.exe", "Starter Pack") {
    if (-not (Test-Path (Join-Path $src $need))) { throw "$need is missing from $src. Build the AlienStudio target in Release first." }
}
# The version is the one stamped into the file being packaged, so the Setup cannot say something else.
$stamped = (Get-Item (Join-Path $src "Alien Studio.exe")).VersionInfo.ProductVersion
if (-not $Version) { $Version = $stamped }
if ($Version -ne $stamped) { throw "Version '$Version' was asked for, but Alien Studio.exe is stamped '$stamped'. Rebuild it." }
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "Version must have three numeric parts, got '$Version'." }
New-Item -ItemType Directory -Force (Join-Path $root $OutputDir) | Out-Null
$out = Resolve-Path (Join-Path $root $OutputDir)

& $iscc "/DAppVersion=$Version" "/DSourceDir=$src" "/DOutputDir=$out" (Join-Path $root "packaging/windows/AlienStudio.iss")
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE." }
Get-ChildItem $out -Filter "AlienStudio-Setup-$Version.exe" | ForEach-Object { Write-Host "Built $($_.FullName) ($([math]::Round($_.Length / 1MB, 1)) MB)" }
