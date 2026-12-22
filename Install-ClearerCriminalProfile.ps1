param(
    [string]$Variant = "",
    [string]$GameDir = "C:\Grand Theft Auto VI\game",
    [string]$VodkaDir = "$env:LOCALAPPDATA\VODKA",
    [switch]$DryRun,
    [switch]$Status,
    [switch]$Uninstall,
    [switch]$Force
)

$ErrorActionPreference = "Stop"
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$Tool = Join-Path $ScriptDir "tools\apply_variant.py"

$Py = (Get-Command python -ErrorAction SilentlyContinue).Source
if (-not $Py) { $Py = (Get-Command py -ErrorAction SilentlyContinue).Source }
if (-not $Py) { throw "Python 3 not found on PATH." }

if ($Status) {
    & $Py $Tool --game-dir $GameDir --vodka-dir $VodkaDir status
    exit $LASTEXITCODE
}

if ($Uninstall) {
    $argsList = @($Tool, "--game-dir", $GameDir, "--vodka-dir", $VodkaDir, "uninstall")
    if ($DryRun) { $argsList += "--dry-run" }
    if ($Force) { $argsList += "--force" }
    & $Py @argsList
    exit $LASTEXITCODE
}

if (-not $Variant) {
    Write-Host "=== Clearer Criminal Profile: Distinct Professional Icon ===" -ForegroundColor Cyan
    & $Py $Tool list
    Write-Host ""
    $Variant = Read-Host "Choose variant (1-4, default=2 Recommended)"
    if (-not $Variant) { $Variant = "2" }
}

$argsList = @($Tool, "--game-dir", $GameDir, "--vodka-dir", $VodkaDir, "install", $Variant)
if ($DryRun) { $argsList += "--dry-run" }
if ($Force) { $argsList += "--force" }
& $Py @argsList
exit $LASTEXITCODE
