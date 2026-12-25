# Copyright (c) 2026 KSLengYu
# SPDX-License-Identifier: GPL-3.0-only

param(
    [ValidateSet("x64", "arm64")]
    [string]$Arch = "x64",
    [switch]$PortableOnly
)

$ErrorActionPreference = "Stop"

$Root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$WinDir = Join-Path $Root "win"
$Rid = "win-$Arch"
$WorkDir = Join-Path $Root "installer\build\win-$Arch"
$OutDir = Join-Path $Root "dist"
$Staging = Join-Path $WorkDir "payload"

if (Test-Path $WorkDir) { Remove-Item -Recurse -Force $WorkDir }
New-Item -ItemType Directory -Force -Path $Staging, $OutDir | Out-Null

Write-Host "==> Publishing OmniFlow Release ($Rid)..."
Push-Location $WinDir
try {
    dotnet publish "OmniFlow.csproj" -c Release -r $Rid --self-contained false -o $Staging --nologo
    if ($LASTEXITCODE -ne 0) { throw "dotnet publish ($Rid) failed" }
} finally {
    Pop-Location
}

# Remove PDB debug symbols from payload to keep packages small
Get-ChildItem $Staging -Filter "*.pdb" | Remove-Item -Force -ErrorAction SilentlyContinue

# Include GPL-3.0 license and third-party notices in the payload
foreach ($doc in @("LICENSE", "THIRD_PARTY_NOTICES.md")) {
    $docPath = Join-Path $Root $doc
    if (Test-Path $docPath) { Copy-Item $docPath $Staging -Force }
}

# Include architecture-matched WinUSB/Wintun helpers only (never bundle x64 helpers into arm64)
foreach ($extra in @("omniflow-usb.exe", "omniflow-restore.exe", "wintun.dll")) {
    if ($Arch -eq "x64") {
        $cand1 = Join-Path $WinDir $extra
        $cand2 = Join-Path "C:\OmniFlow" $extra
        if (Test-Path $cand1) { Copy-Item $cand1 $Staging -Force }
        elseif (Test-Path $cand2) { Copy-Item $cand2 $Staging -Force }
    } else {
        $candArm = Join-Path $WinDir "arm64\$extra"
        if (Test-Path $candArm) { Copy-Item $candArm $Staging -Force }
    }
}

$OutZip = if ($Arch -eq "arm64") {
    Join-Path $OutDir "OmniFlow-Windows-ARM64-Portable.zip"
} else {
    Join-Path $OutDir "OmniFlow-Windows-x64-Portable.zip"
}
if (Test-Path $OutZip) { Remove-Item -Force $OutZip }
Write-Host "==> Creating portable archive: $OutZip ..."
Compress-Archive -Path (Join-Path $Staging "*") -DestinationPath $OutZip -Force

if ($PortableOnly) {
    Get-Item $OutZip | Select-Object FullName, Length
    exit 0
}

Write-Host "==> Compressing payload via LZX CAB..."
$DdfPath = Join-Path $WorkDir "payload.ddf"
$CabName = "omniflow_payload.cab"
$lines = @(
    ".OPTION EXPLICIT",
    ".Set CabinetNameTemplate=$CabName",
    ".Set DiskDirectoryTemplate=$WorkDir",
    ".Set CompressionType=LZX",
    ".Set CompressionMemory=21",
    ".Set Cabinet=ON",
    ".Set Compress=ON",
    ".Set UniqueFiles=OFF"
)
Get-ChildItem $Staging -File | ForEach-Object {
    $lines += "`"$($_.FullName)`""
}
Set-Content -Path $DdfPath -Value $lines -Encoding ASCII
Push-Location $WorkDir
try {
    & makecab.exe /V0 /F $DdfPath | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "makecab failed" }
} finally {
    Pop-Location
}

Copy-Item (Join-Path $PSScriptRoot "omniflow_setup.cpp") $WorkDir -Force
Copy-Item (Join-Path $PSScriptRoot "setup.rc") $WorkDir -Force
Copy-Item (Join-Path $PSScriptRoot "setup.manifest") $WorkDir -Force
Copy-Item (Join-Path $WinDir "app.ico") $WorkDir -Force
Copy-Item (Join-Path $Root "assets\github_avatar.jpg") (Join-Path $WorkDir "github_avatar.jpg") -Force

$OutExe = if ($Arch -eq "arm64") {
    Join-Path $OutDir "OmniFlow-Windows-ARM64-Setup.exe"
} else {
    Join-Path $OutDir "OmniFlow-Windows-Setup.exe"
}

$ClCmd = Get-Command cl.exe -ErrorAction SilentlyContinue
$RcCmd = Get-Command rc.exe -ErrorAction SilentlyContinue

if ($ClCmd -and $RcCmd) {
    Write-Host "==> Compiling native Win32 GUI setup with MSVC ($Arch)..."
    Push-Location $WorkDir
    try {
        & $RcCmd.Source /nologo /fo "setup_res.res" "setup.rc"
        if ($LASTEXITCODE -ne 0) { throw "rc.exe failed" }
        & $ClCmd.Source /nologo /std:c++17 /O2 /EHsc /utf-8 /DUNICODE /D_UNICODE /MT `
            "omniflow_setup.cpp" "setup_res.res" /Fe:"$OutExe" `
            /link /SUBSYSTEM:WINDOWS /MANIFEST:NO
        if ($LASTEXITCODE -ne 0) { throw "cl.exe link failed" }
    } finally {
        Pop-Location
    }
} elseif ($Arch -eq "x64") {
    $MingwBin = $env:MINGW_BIN
    if ([string]::IsNullOrWhiteSpace($MingwBin)) {
        $gxxCmd = Get-Command g++.exe -ErrorAction SilentlyContinue
        if ($gxxCmd) {
            $MingwBin = Split-Path -Parent $gxxCmd.Source
        } else {
            foreach ($cand in @("C:\msys64\mingw64\bin", "C:\mingw64\bin", (Join-Path $env:USERPROFILE "Desktop\mingw64\bin"))) {
                if (Test-Path (Join-Path $cand "g++.exe")) { $MingwBin = $cand; break }
            }
        }
    }
    if ([string]::IsNullOrWhiteSpace($MingwBin) -or !(Test-Path (Join-Path $MingwBin "g++.exe"))) {
        throw "Neither MSVC (cl.exe / rc.exe) nor MinGW-w64 (g++.exe / windres.exe) was found."
    }
    $Windres = Join-Path $MingwBin "windres.exe"
    $Gxx = Join-Path $MingwBin "g++.exe"

    Write-Host "==> Compiling native Win32 GUI setup with MinGW-w64 (x64)..."
    Push-Location $WorkDir
    try {
        & $Windres "setup.rc" -O coff -o "setup_res.o"
        if ($LASTEXITCODE -ne 0) { throw "windres failed" }
        & $Gxx -std=c++17 -O2 -Os -DUNICODE -D_UNICODE -municode -mwindows `
            "omniflow_setup.cpp" "setup_res.o" -o $OutExe `
            -static-libgcc -static-libstdc++ `
            -lgdiplus -lsetupapi -lwinhttp -lcomctl32 -lshell32 -lshlwapi -lole32 -luuid
        if ($LASTEXITCODE -ne 0) { throw "g++ link failed" }
    } finally {
        Pop-Location
    }
} else {
    throw "MSVC ARM64 toolchain (cl.exe / rc.exe) not found. Run from a VS ARM64 Developer Prompt, or pass -PortableOnly."
}

Get-Item $OutZip, $OutExe | Select-Object FullName, Length
