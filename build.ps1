$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$dist = Join-Path $root 'dist'
New-Item -ItemType Directory -Force -Path $dist | Out-Null

$asiOut = Join-Path $dist 'ClearerCriminalProfile.asi'
$testExe = Join-Path $dist 'test_patcher.exe'

Write-Host '=== Compiling ClearerCriminalProfile.asi ==='
& clang++ -std=c++20 -O2 -Wall -Wextra -shared -static -static-libgcc -static-libstdc++ `
    -DUNICODE -D_UNICODE `
    -I (Join-Path $root 'include') `
    -I (Join-Path $root 'src') `
    (Join-Path $root 'src\plugin_main.cpp') `
    -o $asiOut `
    -lkernel32 -luser32
if ($LASTEXITCODE -ne 0) { throw "ASI compile failed ($LASTEXITCODE)" }

Write-Host "Built: $asiOut ($((Get-Item $asiOut).Length) bytes)"

Write-Host '=== Checking PE exports & imports ==='
$objOut = & llvm-objdump -p $asiOut
$objOut | Select-String -Pattern 'Name\s*:\s*.*\.dll|DLL Name:|Export Table|vise_plugin' -Context 0,0

Write-Host '=== Compiling & running offline test suite ==='
& clang++ -std=c++20 -O2 -Wall -Wextra -static -static-libgcc -static-libstdc++ `
    -I (Join-Path $root 'include') `
    -I (Join-Path $root 'src') `
    (Join-Path $root 'tests\test_patcher.cpp') `
    -o $testExe
if ($LASTEXITCODE -ne 0) { throw "Test compile failed ($LASTEXITCODE)" }

$scratchGfx = 'C:\Users\Louis\.gemini\antigravity\brain\eb319cf9-eef6-43d1-bf38-af380ff29bd8\scratch\gfx'
$hdDump = 'C:\Users\Louis\.gemini\antigravity\brain\eb319cf9-eef6-43d1-bf38-af380ff29bd8\scratch\hd_gfx'
if (Test-Path $scratchGfx) {
    & $testExe $scratchGfx (Join-Path $root 'variants') $hdDump
    if ($LASTEXITCODE -ne 0) { throw "Unit tests failed ($LASTEXITCODE)" }
} else {
    Write-Warning "Scratch GFx dir not found at $scratchGfx; skipping byte-match test."
}
