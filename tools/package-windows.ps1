<#
.SYNOPSIS
  Builds the Voyager Editor for Windows and packs it as a portable zip: unzip it and run the program.

.DESCRIPTION
  1. Builds VoyagerEditor.sln (Release, x64) with the newest Visual Studio.
  2. Runs VoyagerTests.exe and stops if a test fails.
  3. Makes bin\x64\VoyagerEditor-<version>-windows-x64-portable.zip. It holds one folder,
     "Voyager Editor", with VoyagerEditor.exe, the DLLs it needs (wxWidgets and its
     libraries, WebView2Loader and the Visual C++ runtime), README.md and LICENSE.txt.
     The version comes from vcpkg.json.

.PARAMETER NoBuild
  Pack the program already in bin\x64\Release, without building or testing.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\package-windows.ps1
#>
param([switch]$NoBuild)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$version = (Get-Content (Join-Path $root 'vcpkg.json') -Raw | ConvertFrom-Json).version
$bin = Join-Path $root 'bin\x64\Release'

if (-not $NoBuild) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio was not found. Install it with the C++ workload and try again.' }
    $msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
    if (-not $msbuild) { throw 'MSBuild was not found. Install the C++ workload of Visual Studio and try again.' }
    & $msbuild (Join-Path $root 'VoyagerEditor.sln') /p:Configuration=Release /p:Platform=x64 /m /v:minimal /nologo
    if ($LASTEXITCODE -ne 0) { throw "The build failed (exit code $LASTEXITCODE). See the messages above." }
    & (Join-Path $bin 'VoyagerTests.exe')
    if ($LASTEXITCODE -ne 0) { throw 'The tests failed, so no zip was made.' }
}

if (-not (Test-Path (Join-Path $bin 'VoyagerEditor.exe'))) { throw "VoyagerEditor.exe is not in $bin. Run this script without -NoBuild." }

$stage = Join-Path $root 'bin\x64\package\Voyager Editor'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item (Join-Path $bin 'VoyagerEditor.exe') $stage
# Every DLL next to the program, except the parts of the Visual C++ runtime it doesn't use.
Copy-Item (Join-Path $bin '*.dll') $stage -Exclude vcamp140.dll, vcomp140.dll, vccorlib140.dll
foreach ($needed in 'WebView2Loader.dll', 'vcruntime140.dll', 'msvcp140.dll') {
    if (-not (Test-Path (Join-Path $stage $needed))) { throw "$needed is not in $bin. Rebuild the Release configuration and try again." }
}
Copy-Item (Join-Path $root 'README.md') $stage
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $stage 'LICENSE.txt')

$zip = Join-Path $root "bin\x64\VoyagerEditor-$version-windows-x64-portable.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Write-Host "Made $zip"
