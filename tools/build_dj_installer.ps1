<#
.SYNOPSIS
  Builds AlienStudio-DJ-Setup-<version>.exe (the optional DJ module) from a Release build, with Inno Setup 6.

.PARAMETER ModuleFile
  AlienDJ.dll from the Release build. Default: build/dj/Release/AlienDJ.dll.
.PARAMETER Version
  Numeric version, four parts (for example 0.1.0.123). Use the same version as the Alien Studio Setup it goes with.
.PARAMETER OutputDir
  Where the Setup is written. Default: build/installer.

Needs Inno Setup 6 (ISCC.exe on PATH or in its default install folder): winget install JRSoftware.InnoSetup
#>
param(
    [string]$ModuleFile = "build/dj/Release/AlienDJ.dll",
    [string]$Version = "0.1.0.0",
    [string]$OutputDir = "build/installer"
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
if ($Version -notmatch '^\d+\.\d+\.\d+\.\d+$') { throw "Version must have four numeric parts, got '$Version'." }

$iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
    foreach ($dir in "${env:ProgramFiles(x86)}\Inno Setup 6", "$env:ProgramFiles\Inno Setup 6", "$env:LOCALAPPDATA\Programs\Inno Setup 6") {
        if (Test-Path "$dir\ISCC.exe") { $iscc = "$dir\ISCC.exe"; break }
    }
}
if (-not $iscc) { throw "Inno Setup 6 was not found. Install it with: winget install JRSoftware.InnoSetup" }

$dll = Join-Path $root $ModuleFile
if (-not (Test-Path $dll)) { throw "$ModuleFile is missing. Build the AlienDJ target in Release first." }
$dll = (Resolve-Path $dll).Path
New-Item -ItemType Directory -Force (Join-Path $root $OutputDir) | Out-Null
$out = Resolve-Path (Join-Path $root $OutputDir)

& $iscc "/DAppVersion=$Version" "/DModuleFile=$dll" "/DOutputDir=$out" (Join-Path $root "packaging/windows/AlienDJ.iss")
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE." }
Get-ChildItem $out -Filter "AlienStudio-DJ-Setup-$Version.exe" | ForEach-Object { Write-Host "Built $($_.FullName) ($([math]::Round($_.Length / 1MB, 2)) MB)" }
