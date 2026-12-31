<#
.SYNOPSIS
  Builds AlienStudio-DJ-Setup-<version>.exe (the optional DJ module) from a Release build, with Inno Setup 6.

.PARAMETER ModuleFile
  AlienDJ.dll from the Release build. Default: build/dj/Release/AlienDJ.dll.
.PARAMETER Version
  Optional check (for example 1.0.123). Default: the version stamped into AlienDJ.dll; a different value is refused.
  It should match the Alien Studio Setup it goes with.
.PARAMETER OutputDir
  Where the Setup is written. Default: build/installer.

Needs Inno Setup 6 (ISCC.exe on PATH or in its default install folder): winget install JRSoftware.InnoSetup
#>
param(
    [string]$ModuleFile = "build/dj/Release/AlienDJ.dll",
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

$dll = Join-Path $root $ModuleFile
if (-not (Test-Path $dll)) { throw "$ModuleFile is missing. Build the AlienDJ target in Release first." }
$dll = (Resolve-Path $dll).Path
# The version is the one stamped into the file being packaged, so the Setup cannot say something else.
$stamped = (Get-Item $dll).VersionInfo.ProductVersion
if (-not $Version) { $Version = $stamped }
if ($Version -ne $stamped) { throw "Version '$Version' was asked for, but AlienDJ.dll is stamped '$stamped'. Rebuild it." }
if ($Version -notmatch '^\d+\.\d+\.\d+$') { throw "Version must have three numeric parts, got '$Version'." }
New-Item -ItemType Directory -Force (Join-Path $root $OutputDir) | Out-Null
$out = Resolve-Path (Join-Path $root $OutputDir)

& $iscc "/DAppVersion=$Version" "/DModuleFile=$dll" "/DOutputDir=$out" (Join-Path $root "packaging/windows/AlienDJ.iss")
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with exit code $LASTEXITCODE." }
Get-ChildItem $out -Filter "AlienStudio-DJ-Setup-$Version.exe" | ForEach-Object { Write-Host "Built $($_.FullName) ($([math]::Round($_.Length / 1MB, 2)) MB)" }
