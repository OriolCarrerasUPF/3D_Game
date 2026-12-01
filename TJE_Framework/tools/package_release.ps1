# ARKFALL Release package (plan P11 item 8). Run from TJE_Framework/ in PowerShell:
#   powershell -ExecutionPolicy Bypass -File tools/package_release.ps1
# Builds the Release executable in build/release, installs it with its DLLs, data,
# licences and PLAY.txt into dist/ARKFALL and zips that folder as dist/ARKFALL.zip.
# Test the result outside Visual Studio: unzip it anywhere (another machine if possible)
# and double-click TJE_Framework.exe.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

cmake -S . -B build/release
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
cmake --build build/release --config Release --target TJE_Framework arkfall_tests
if ($LASTEXITCODE -ne 0) { throw "Release build failed" }

$dist = Join-Path $root "dist/ARKFALL"
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
cmake --install build/release --config Release --prefix $dist
if ($LASTEXITCODE -ne 0) { throw "Install failed" }

$zip = Join-Path $root "dist/ARKFALL.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $dist -DestinationPath $zip
Write-Host "Package ready: $dist (and $zip)"
Write-Host "Run the tests too:  build/release/Release/arkfall_tests.exe  (from TJE_Framework/)"
