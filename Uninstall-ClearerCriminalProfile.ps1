param(
    [string]$VodkaDir = "$env:LOCALAPPDATA\VODKA",
    [switch]$DryRun,
    [switch]$Force
)

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
& (Join-Path $ScriptDir "Install-ClearerCriminalProfile.ps1") -VodkaDir $VodkaDir -Uninstall -DryRun:$DryRun -Force:$Force
exit $LASTEXITCODE
