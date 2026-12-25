# Builds and runs the host tests of the shared firmware parts (no Teensy needed). build.ps1 runs them first.
#   .\run-tests.ps1
# Needs a host g++ (e.g. MSYS2: C:\msys64\ucrt64\bin\g++.exe). tests\shim stands in for the Teensy core.

param([string]$Gxx = 'C:\msys64\ucrt64\bin\g++.exe')

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$env:PATH = (Split-Path -Parent $Gxx) + ';' + $env:PATH

foreach ($test in 'AutoBaudTests', 'BridgeTests', 'NetUpdateTests', 'ImuSummaryTests', 'Tm171Tests', 'PortsTests', 'SteerSafetyTests') {
    Write-Host "== $test"
    $exe = Join-Path $env:TEMP "aog-$test.exe"
    # compiler warnings come on stderr: Windows PowerShell 5.1 would stop on them with 'Stop'; the exit code decides
    $ErrorActionPreference = 'Continue'
    & $Gxx -std=c++11 -O1 -Wall -Wextra -I (Join-Path $here 'shim') -o $exe (Join-Path $here "$test.cpp") 2>&1 | ForEach-Object { "$_" }
    $ok = $LASTEXITCODE -eq 0
    $ErrorActionPreference = 'Stop'
    if (-not $ok) { throw "$test did not build" }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "$test failed" }
}
