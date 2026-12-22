param(
    [ValidateSet("both", "vodka", "larp")]
    [string]$Target = "both",
    [string]$VodkaDir = "$env:LOCALAPPDATA\VODKA",
    [string]$LarpDir = "D:\GTA6\GTA6_install\LarpMoreBetter-0.8.1\LarpMoreBetter-0.8.1\bin",
    [switch]$Uninstall,
    [switch]$ForceOverwriteSettings
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$asiSrc = Join-Path $root 'dist\ClearerCriminalProfile.asi'
$cfgSrc = Join-Path $root 'settings.example.json'

if (-not $Uninstall -and -not (Test-Path $asiSrc)) {
    throw "Missing $asiSrc — run .\build.ps1 first."
}

$targets = @()
if ($Target -eq 'both' -or $Target -eq 'vodka') { $targets += @{ Name = 'VODKA'; Root = $VodkaDir } }
if ($Target -eq 'both' -or $Target -eq 'larp')  { $targets += @{ Name = 'LARP';  Root = $LarpDir } }

foreach ($t in $targets) {
    $plugDir = Join-Path $t.Root 'plugins'
    $cfgDir = Join-Path $plugDir 'ClearerCriminalProfile'
    $asiDst = Join-Path $plugDir 'ClearerCriminalProfile.asi'
    $cfgDst = Join-Path $cfgDir 'settings.json'

    if (-not (Test-Path $t.Root)) {
        Write-Warning "[$($t.Name)] Directory not found: $($t.Root) (skipping)"
        continue
    }

    if ($Uninstall) {
        if (Test-Path $asiDst) { Remove-Item $asiDst -Force; Write-Host "[$($t.Name)] Removed $asiDst" }
        Write-Host "[$($t.Name)] Kept settings at $cfgDst (delete manually if desired)."
        continue
    }

    New-Item -ItemType Directory -Force -Path $plugDir, $cfgDir | Out-Null
    Copy-Item $asiSrc $asiDst -Force
    Write-Host "[$($t.Name)] Installed: $asiDst"

    if (-not (Test-Path $cfgDst) -or $ForceOverwriteSettings) {
        Copy-Item $cfgSrc $cfgDst -Force
        Write-Host "[$($t.Name)] Wrote config: $cfgDst"
    } else {
        Write-Host "[$($t.Name)] Preserved existing config: $cfgDst"
    }
}
