# Builds and runs the host tests of the shared firmware parts (no Teensy needed).
#   .\run-tests.ps1
# Needs a host g++ (e.g. MSYS2: C:\msys64\ucrt64\bin\g++.exe).

param([string]$Gxx = 'C:\msys64\ucrt64\bin\g++.exe')

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$exe = Join-Path $env:TEMP 'aog-autobaud-tests.exe'
$env:PATH = (Split-Path -Parent $Gxx) + ';' + $env:PATH

& $Gxx -std=c++11 -O1 -Wall -Wextra -o $exe (Join-Path $here 'AutoBaudTests.cpp')
if ($LASTEXITCODE -ne 0) { throw 'the tests did not build' }
& $exe
if ($LASTEXITCODE -ne 0) { throw 'tests failed' }
