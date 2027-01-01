# Builds the program and its tests, and runs the tests (no receiver or Teensy needed).
# The program is an old-style project: it needs the MSBuild of Visual Studio, not "dotnet build".
$ErrorActionPreference = 'Stop'
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -prerelease -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
if (-not $msbuild) { throw 'MSBuild was not found: install Visual Studio or its Build Tools.' }
$project = Join-Path $PSScriptRoot 'AOGConfigOMatic.Tests\AOGConfigOMatic.Tests.csproj'
& $msbuild $project /restore /p:Configuration=Release /m /v:m /nologo
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
dotnet test (Join-Path $PSScriptRoot 'AOGConfigOMatic.Tests\bin\Release\net48\AOGConfigOMatic.Tests.dll') --nologo
exit $LASTEXITCODE
