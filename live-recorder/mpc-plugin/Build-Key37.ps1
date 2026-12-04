param([string]$Python = 'python', [string]$Zig = 'zig', [ValidateSet('arm32','arm64')][string]$Architecture = 'arm32')

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Push-Location (Split-Path (Split-Path $PSScriptRoot))
try {
    $env:PYTHONUTF8 = '1'
    $base = 'live-recorder/mpc-plugin'
    $sdk = 'sdk'
    $zigPath = (Get-Command $Zig -CommandType Application).Source
    $cache = New-Item -ItemType Directory -Force '.build'
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $cache.FullName 'zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $cache.FullName 'zig-local'
    & $zigPath c++ -std=c++17 -Wall -Wextra "$base/recorder_wire_test.cpp" -o .build/recorder-wire-test.exe
    & ./.build/recorder-wire-test.exe
    & $Python "$sdk/tools/build.py" $base --target $Architecture --no-validate --zig $zigPath
    $manifest = Get-Content "$base/plugin.json" -Raw -Encoding utf8 | ConvertFrom-Json
    $package = Get-Item -LiteralPath "$base/build/$($manifest.manufacturer) - VST - $($manifest.name)"
    & $Python "$base/skin.py" $package.FullName
    & $Python tools/validate_mpc_bundle.py $package.FullName $Architecture
} finally {
    Pop-Location
}
