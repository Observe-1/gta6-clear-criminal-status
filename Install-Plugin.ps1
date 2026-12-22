param(
    [string]$VodkaDir = "$env:LOCALAPPDATA\VODKA",
    [switch]$Uninstall,
    [switch]$ForceOverwriteSettings
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$plugDir = Join-Path $VodkaDir 'plugins'
$cfgDir = Join-Path $plugDir 'ClearerCriminalProfile'
$asiDst = Join-Path $plugDir 'ClearerCriminalProfile.asi'
$cfgDst = Join-Path $cfgDir 'settings.json'

if ($Uninstall) {
    if (Test-Path $asiDst) { Remove-Item $asiDst -Force; Write-Host "Removed $asiDst" }
    Write-Host "Kept settings at $cfgDst (delete manually if desired)."
    exit 0
}

$asiSrc = Join-Path $root 'dist\ClearerCriminalProfile.asi'
if (-not (Test-Path $asiSrc)) {
    throw "Missing $asiSrc — run .\build.ps1 first."
}

New-Item -ItemType Directory -Force -Path $plugDir, $cfgDir | Out-Null
Copy-Item $asiSrc $asiDst -Force
Write-Host "Installed: $asiDst"

if (-not (Test-Path $cfgDst) -or $ForceOverwriteSettings) {
    Copy-Item (Join-Path $root 'settings.example.json') $cfgDst -Force
    Write-Host "Wrote config: $cfgDst"
} else {
    Write-Host "Preserved existing config: $cfgDst"
}
