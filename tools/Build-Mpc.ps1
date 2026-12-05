param(
    [ValidateSet('mpc-arm32','mpc-arm64')][string]$Target = 'mpc-arm32',
    [Parameter(Mandatory)][string]$Output,
    [string]$Python = 'python',
    [string]$Zig = 'zig'
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if ((Test-Path -LiteralPath $destination) -and (Get-ChildItem -LiteralPath $destination -Force)) {
    throw "Use an empty output directory: $destination"
}
$zigPath = (Get-Command $Zig -CommandType Application).Source
Push-Location (Split-Path $PSScriptRoot)
try {
    $env:PYTHONUTF8 = '1'
    $targetInfo = Get-Content "targets/$Target.json" -Raw | ConvertFrom-Json
    $build = New-Item -ItemType Directory -Force .build
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $build.FullName 'zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $build.FullName 'zig-local'

    & $Python -m unittest discover -s tools -p test_release_packages.py
    & $Python -m unittest discover -s multi -p test_native_skin.py
    & $Python -m unittest discover -s multi -p test_xpj_session.py
    pwsh -NoProfile -File ./multi/Build-Key37.ps1 -Python $Python -Zig $zigPath -Architecture $targetInfo.sdkTarget
    cargo test --locked --manifest-path multi/worker/Cargo.toml --target-dir .build/rust

    $inputProject = 'audio/input'
    & $zigPath c++ -std=c++17 -O2 -Isdk/framework "$inputProject/input_test.cpp" -o .build/input-test.exe
    & ./.build/input-test.exe
    & $Python sdk/tools/build.py $inputProject --target $targetInfo.sdkTarget --no-validate --zig $zigPath
    $inputManifest = Get-Content "$inputProject/plugin.json" -Raw -Encoding utf8 | ConvertFrom-Json
    $inputBundle = Get-Item -LiteralPath "$inputProject/build/$($inputManifest.manufacturer) - VST - $($inputManifest.name)"
    & $Python tools/validate_mpc_bundle.py $inputBundle.FullName $targetInfo.sdkTarget

    $audio = 'audio/stack'
    & $zigPath c++ -std=c++17 -O2 -Isdk/framework "$audio/graph_test.cpp" -o .build/audio-graph-test.exe
    & ./.build/audio-graph-test.exe
    & $Python sdk/tools/build.py $audio --target $targetInfo.sdkTarget --no-validate --zig $zigPath
    $manifest = Get-Content "$audio/plugin.json" -Raw -Encoding utf8 | ConvertFrom-Json
    $bundle = Get-Item -LiteralPath "$audio/build/$($manifest.manufacturer) - VST - $($manifest.name)"
    & $Python "$audio/skin.py" $bundle.FullName
    & $Python tools/validate_mpc_bundle.py $bundle.FullName $targetInfo.sdkTarget

    & ./live-recorder/mpc-plugin/Build-Key37.ps1 -Python $Python -Zig $zigPath -Architecture $targetInfo.sdkTarget
    & $Python tools/release_packages.py --target $Target --out $destination
} finally {
    Pop-Location
}
