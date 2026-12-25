# Builds the modified Teensy firmwares and puts the .hex files into this repository, from where the AgIO module
# configurator downloads them once they are committed and pushed:
#   Firmwares/AgOpenGPS-OTA-RawGNSS  the original code plus raw GNSS for TDCP, receiver commands, firmware update over Ethernet
#   Firmwares/AgOpenGPS-OTA          the original code plus the firmware update over Ethernet only
#   .\build.ps1
#
# Needs arduino-cli with the Teensy package 1.57.3 (these firmwares do not build with 1.58 or later):
#   arduino-cli config add board_manager.additional_urls https://www.pjrc.com/teensy/package_teensy_index.json
#   arduino-cli core install teensy:avr@1.57.3

param([string]$ArduinoCli = "$env:USERPROFILE\.local\arduino-cli\arduino-cli.exe")

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$outRaw = Join-Path $here '..\Firmwares\AgOpenGPS-OTA-RawGNSS'
$outOta = Join-Path $here '..\Firmwares\AgOpenGPS-OTA'
$build = Join-Path $env:TEMP 'aog-teensy-build'
$shared = 'AogGnssBridge.h', 'AogNetUpdate.h', 'AogImuSummary.h', 'AogGnssAutoBaud.h', 'AogGnssPorts.h', 'AogTm171.h', 'AogTm171Ports.h', 'AogSteerSafety.h'   # common\, copied into each sketch
$sharedOta = 'AogNetUpdate.h'   # the OTA-only sketches (original code + firmware update) use this one only

# the host tests of the shared parts first: a failing test stops the build before any .hex is written
& (Join-Path $here 'tests\run-tests.ps1')

# sketch folder, output (folder/name), and for a variant: the source folder and the text changes that make it
$firmwares = @(
    @{ Sketch = 'AIO_v4_Firmware';           Out = 'All-In-One\AIO v4 (OTA & RawGNSS)' }
    @{ Sketch = 'Autosteer_gps_teensy_v2_5'; Out = 'All-In-One\AIO v2.5 (OTA & RawGNSS)' }
    @{ Sketch = 'AIO_v4_CANBUS_Firmware';    Out = 'CANBUS\CANBUS All-In-One (OTA & RawGNSS)' }
    @{ Sketch = 'AIO_v4_CANBUS_CommonRail';  Out = 'CANBUS\CANBUS CommonRail (OTA & RawGNSS)'; From = 'AIO_v4_CANBUS_Firmware'
       Changes = @(
           @('AIO_v4_CANBUS_Firmware.ino', '#define isAllInOneBoard', '//#define isAllInOneBoard   // Tony''s (CommonRail) board'),
           @('zGnssBridge.ino', 'CANBUS All-In-One (OTA & RawGNSS)', 'CANBUS CommonRail (OTA & RawGNSS)')) }
    @{ Sketch = 'Keya_chriskinal';           Out = 'Keya\Keya (OTA & RawGNSS)' }
    # Ota = $true: the original code plus the firmware update over Ethernet only, built into Firmwares/AgOpenGPS-OTA
    @{ Sketch = 'AIO_v4_OTA';                Out = 'All-In-One\AIO v4 (OTA)';          Ota = $true }
    @{ Sketch = 'Autosteer_gps_teensy_v2_5_OTA'; Out = 'All-In-One\AIO v2.5 (OTA)';    Ota = $true }
    @{ Sketch = 'AIO_v4_CANBUS_OTA';         Out = 'CANBUS\CANBUS All-In-One (OTA)';   Ota = $true }
    @{ Sketch = 'AIO_v4_CANBUS_OTA_CommonRail'; Out = 'CANBUS\CANBUS CommonRail (OTA)'; Ota = $true; From = 'AIO_v4_CANBUS_OTA'
       Changes = @(
           @('AIO_v4_CANBUS_OTA.ino', '#define isAllInOneBoard', '//#define isAllInOneBoard   // Tony''s (CommonRail) board'),
           @('zNetUpdate.ino', 'CANBUS All-In-One (OTA)', 'CANBUS CommonRail (OTA)')) }
    @{ Sketch = 'Keya_OTA';                  Out = 'Keya\Keya (OTA)';                  Ota = $true }
)

foreach ($f in $firmwares) {
    $files = if ($f.Ota) { $sharedOta } else { $shared }
    $out = if ($f.Ota) { $outOta } else { $outRaw }
    $sketchDir = Join-Path $here $f.Sketch
    if ($f.From) {
        # a variant: a copy of its source with a few lines changed
        $sketchDir = Join-Path $build ('src\' + $f.Sketch)
        if (Test-Path $sketchDir) { Remove-Item -Recurse -Force $sketchDir }
        New-Item -ItemType Directory -Force $sketchDir | Out-Null
        Copy-Item (Join-Path $here ($f.From + '\*')) $sketchDir -Recurse
        Rename-Item (Join-Path $sketchDir ($f.From + '.ino')) ($f.Sketch + '.ino')
        foreach ($c in $f.Changes) {
            $file = Join-Path $sketchDir ($c[0] -replace [regex]::Escape($f.From + '.ino'), ($f.Sketch + '.ino'))
            $text = [IO.File]::ReadAllText($file)
            if (-not $text.Contains($c[1])) { throw "$($f.Sketch): '$($c[1])' not found in $($c[0])" }
            [IO.File]::WriteAllText($file, $text.Replace($c[1], $c[2]))
        }
    }
    $dir = Join-Path $build $f.Sketch
    $built = $false
    try {
        # the shared parts, the same in every sketch (inside the try: a copy that fails half way is removed again)
        foreach ($h in $files) { Copy-Item (Join-Path $here "common\$h") $sketchDir -Force }
        # compiler warnings come on stderr: Windows PowerShell 5.1 would stop on them with 'Stop'; the exit code decides
        $ErrorActionPreference = 'Continue'
        & $ArduinoCli compile --fqbn teensy:avr:teensy41 --output-dir $dir $sketchDir 2>&1 | ForEach-Object { "$_" }
        $built = $LASTEXITCODE -eq 0
        $ErrorActionPreference = 'Stop'
    }
    finally {
        # the copies go again: the shared parts live only in common/
        if (-not $f.From) { foreach ($h in $files) { Remove-Item (Join-Path $sketchDir $h) -ErrorAction SilentlyContinue } }
    }
    if (-not $built) { throw "$($f.Sketch) did not build" }
    $target = Join-Path $out ($f.Out + '.hex')
    New-Item -ItemType Directory -Force (Split-Path -Parent $target) | Out-Null
    Copy-Item (Join-Path $dir "$($f.Sketch).ino.hex") $target -Force
    Write-Host "$($f.Sketch) -> $($f.Out).hex"
}
Write-Host "Written to $outRaw and $outOta - commit and push for the AgIO module configurator to download them"
