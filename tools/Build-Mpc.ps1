param(
    [ValidateSet('mpc-arm32')][string]$Target = 'mpc-arm32',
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
    pwsh -NoProfile -File ./multi/Build-Key37.ps1 -Python $Python -Zig $zigPath
    cargo test --locked --manifest-path multi/worker/Cargo.toml --target-dir .build/rust

    $audio = 'audio/stack'
    & $zigPath c++ -std=c++17 -O2 -Isdk/framework "$audio/graph_test.cpp" -o .build/audio-graph-test.exe
    & ./.build/audio-graph-test.exe
    & $Python sdk/tools/build.py $audio --target $targetInfo.sdkTarget --no-validate --zig $zigPath
    $manifest = Get-Content "$audio/plugin.json" -Raw -Encoding utf8 | ConvertFrom-Json
    $bundle = Get-Item -LiteralPath "$audio/build/$($manifest.manufacturer) - VST - $($manifest.name)"
    & $Python "$audio/skin.py" $bundle.FullName
    & $Python -c "import sys; sys.path.insert(0,'sdk/tools'); import validate as v; v.REQUIRED_PLUGIN_KEYS=tuple(k for k in v.REQUIRED_PLUGIN_KEYS if k!='file64'); sys.exit(v.validate(sys.argv[1],None,True))" $bundle.FullName

    & ./live-recorder/mpc-plugin/Build-Key37.ps1 -Python $Python -Zig $zigPath
    & $Python tools/release_packages.py --target $Target --out $destination
} finally {
    Pop-Location
}
