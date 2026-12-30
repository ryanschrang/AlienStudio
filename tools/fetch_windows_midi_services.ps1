<#
.SYNOPSIS
  Fetches Microsoft's preview Windows.Devices.Midi2 package (MIDI 2.0, see docs/MIDI2_WINDOWS.md), checks it against
  the pinned SHA-256 and unpacks the x64 parts for -DALIEN_WINDOWS_MIDI_SERVICES_PACKAGE.

.PARAMETER Destination
  Folder that receives the Windows.Devices.Midi2.<version> folder.
.PARAMETER PackageFile
  Optional: an already downloaded .nupkg to use instead of downloading it. It is checked against the same hash.
#>
param(
    [Parameter(Mandatory)][string]$Destination,
    [string]$PackageFile
)
$ErrorActionPreference = "Stop"
# To move to another preview, change these three together and tools/agent_build.sh, then check the licence again.
$version = "0.99.107-preview.15"
$release = "inbox-preview-15"
$sha256 = "267a321f3d07ab4c6702684c674cf001f4198a91cc73d5d061dd03f160ff5c3f"

$name = "Windows.Devices.Midi2.$version"
$target = Join-Path $Destination $name
if (Test-Path (Join-Path $target "runtimes/win-x64/native/Windows.Devices.Midi2.dll")) { Write-Host "Already unpacked: $target"; return }

New-Item -ItemType Directory -Force $Destination | Out-Null
$downloaded = $false
if (-not $PackageFile) {
    $PackageFile = Join-Path ([IO.Path]::GetTempPath()) "$name.nupkg"
    $ProgressPreference = "SilentlyContinue"
    Invoke-WebRequest "https://github.com/microsoft/MIDI/releases/download/$release/$name.nupkg" -OutFile $PackageFile -MaximumRetryCount 3 -RetryIntervalSec 10
    $downloaded = $true
}
$actual = (Get-FileHash $PackageFile -Algorithm SHA256).Hash
if ($actual -ne $sha256) { throw "$PackageFile has SHA-256 $actual, expected $sha256." }

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path $PackageFile).Path)
try {
    # Not the other architectures, and not the debug symbols (several hundred MB).
    foreach ($entry in $zip.Entries | Where-Object { $_.FullName -match '^(ref/native/|build/native/include/|runtimes/win-x64/native/.*\.(dll|pri)$|[^/]+\.(nuspec|md)$)' }) {
        $path = Join-Path $target $entry.FullName
        New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $path, $true)
    }
} finally { $zip.Dispose() }
if ($downloaded) { Remove-Item $PackageFile }
Write-Host "Unpacked $name to $Destination"
