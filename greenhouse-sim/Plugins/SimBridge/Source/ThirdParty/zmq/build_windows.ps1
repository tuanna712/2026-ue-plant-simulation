# Build static libzmq 4.3.5 for SimBridge on Windows (Win64), like build_mac.sh: no CURVE/libsodium, release CRT
# as a DLL (/MD, what Unreal links). Writes lib/Win64/libzmq.lib and include/zmq.h next to this script.
# Needs CMake 3.16+ and Visual Studio 2022 17.14 or 2026 (the C++ workload Unreal uses), and network access.
# Run in PowerShell:  powershell -ExecutionPolicy Bypass -File build_windows.ps1 [work_dir]
# Then commit lib/Win64/libzmq.lib (Git LFS) so the rest of the team does not need to build it.
param([string]$Work = (Join-Path $env:TEMP "libzmq-build"))
$ErrorActionPreference = "Stop"

$Version = "4.3.5"
$Sha256 = "6653ef5910f17954861fe72332e68b03ca6e4d9c7160eb3a8de5a5a913bfab43"
$Url = "https://github.com/zeromq/libzmq/releases/download/v$Version/zeromq-$Version.tar.gz"
$Here = $PSScriptRoot

New-Item -ItemType Directory -Force -Path $Work | Out-Null
Set-Location $Work
if (-not (Test-Path zeromq.tar.gz)) { Invoke-WebRequest -Uri $Url -OutFile zeromq.tar.gz }
$Actual = (Get-FileHash zeromq.tar.gz -Algorithm SHA256).Hash.ToLower()
if ($Actual -ne $Sha256) { throw "zeromq.tar.gz: SHA-256 $Actual, expected $Sha256" }
if (Test-Path "zeromq-$Version") { Remove-Item -Recurse -Force "zeromq-$Version" }
if (Test-Path build) { Remove-Item -Recurse -Force build }
tar -xzf zeromq.tar.gz

cmake -S "zeromq-$Version" -B build -A x64 `
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5 `
  -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL `
  -DBUILD_SHARED=OFF -DBUILD_STATIC=ON -DBUILD_TESTS=OFF `
  -DWITH_LIBSODIUM=OFF -DENABLE_CURVE=OFF -DWITH_DOCS=OFF -DENABLE_DRAFTS=OFF `
  -DENABLE_CPACK=OFF -DWITH_PERF_TOOL=OFF -DZMQ_BUILD_TESTS=OFF | Out-File cmake.log
if ($LASTEXITCODE -ne 0) { throw "cmake configure failed, see $Work\cmake.log" }
cmake --build build --config Release --target libzmq-static | Out-File build.log
if ($LASTEXITCODE -ne 0) { throw "build failed, see $Work\build.log" }

# The static library is named after the toolset, e.g. libzmq-v143-mt-s-4_3_5.lib.
$Lib = Get-ChildItem -Recurse -Path build -Filter "libzmq*-mt-s-*.lib" | Select-Object -First 1
if (-not $Lib) { throw "no static libzmq .lib under $Work\build" }
New-Item -ItemType Directory -Force -Path (Join-Path $Here "lib\Win64"), (Join-Path $Here "include") | Out-Null
Copy-Item $Lib.FullName (Join-Path $Here "lib\Win64\libzmq.lib") -Force
Copy-Item "zeromq-$Version\include\zmq.h" (Join-Path $Here "include\zmq.h") -Force
Copy-Item "zeromq-$Version\LICENSE" (Join-Path $Here "LICENSE") -Force
Write-Host "libzmq $Version -> $Here\lib\Win64\libzmq.lib (from $($Lib.Name))"
