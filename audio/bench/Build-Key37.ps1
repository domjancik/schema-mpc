param([string]$Zig = 'zig')

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Push-Location (Join-Path $PSScriptRoot '../..')
try {
    $zigPath = (Get-Command $Zig -CommandType Application).Source
    $build = New-Item -ItemType Directory -Force '.build'
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $build.FullName 'zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $build.FullName 'zig-local'
    $env:SCHEMA_KEY37_ZIG = $zigPath
    rustc arm-zig-driver.rs -o .build/arm-cc.exe
    Copy-Item .build/arm-cc.exe .build/arm-ar.exe
    $env:CC_armv7_unknown_linux_gnueabihf = (Resolve-Path .build/arm-cc.exe).Path
    $env:AR_armv7_unknown_linux_gnueabihf = (Resolve-Path .build/arm-ar.exe).Path
    $env:CARGO_TARGET_ARMV7_UNKNOWN_LINUX_GNUEABIHF_LINKER = $env:CC_armv7_unknown_linux_gnueabihf
    $env:RUSTFLAGS = '-C relocation-model=pic -C target-cpu=cortex-a17'
    $env:CARGO_PROFILE_RELEASE_OPT_LEVEL = '1'
    cargo build --locked --release --lib --target armv7-unknown-linux-gnueabihf --manifest-path audio/bench/Cargo.toml --target-dir .build/rust

    $library = '.build/rust/armv7-unknown-linux-gnueabihf/release/libschema_audio_bench.a'
    & $zigPath c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 -std=c++20 -O2 -Isdk/framework audio/bench/bench.cpp $library -ldl -lpthread -lm -o .build/audio-graph-bench
} finally {
    Pop-Location
}
