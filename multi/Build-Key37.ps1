param([string]$Python = 'python', [string]$Zig = 'zig')

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Push-Location (Split-Path $PSScriptRoot)
try {
    & ./multi/Prepare-Engine.ps1
    $env:PYTHONUTF8 = '1'
    $build = New-Item -ItemType Directory -Force '.build'
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $build.FullName 'zig-global'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $build.FullName 'zig-local'
    $zig = (Get-Command $Zig -CommandType Application).Source
    $env:SCHEMA_KEY37_ZIG = $zig
    rustc arm-zig-driver.rs -o .build/arm-cc.exe
    Copy-Item .build/arm-cc.exe .build/arm-ar.exe
    $env:CC_armv7_unknown_linux_gnueabihf = (Resolve-Path .build/arm-cc.exe).Path
    $env:AR_armv7_unknown_linux_gnueabihf = (Resolve-Path .build/arm-ar.exe).Path
    $env:CARGO_TARGET_ARMV7_UNKNOWN_LINUX_GNUEABIHF_LINKER = $env:CC_armv7_unknown_linux_gnueabihf
    $env:RUSTFLAGS = '-C relocation-model=pic -C target-cpu=cortex-a17'
    $env:CARGO_PROFILE_RELEASE_OPT_LEVEL = '1'
    cargo build --locked --release --lib --target armv7-unknown-linux-gnueabihf --manifest-path multi/worker/Cargo.toml --target-dir .build/rust
    & $zig c++ -std=c++17 multi/session_test.cpp -o multi/session_test.exe
    & multi/session_test.exe
    & $zig c++ -std=c++17 multi/usb_dmx_output_test.cpp -o .build/usb-dmx-output-test.exe
    & .build/usb-dmx-output-test.exe
    foreach ($test in @('native_controls_test', 'editor_selection_test', 'ble_packet_test')) {
        & $zig c++ -std=c++17 -UNDEBUG "multi/pad-pocket/$test.cpp" -o ".build/$test.exe"
        & ".build/$test.exe"
    }
    & $zig c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 '-std=c++17' -O2 multi/pad-pocket/main.cpp -ldl -o .build/schema-pad-pocket
    & $zig c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 '-std=c++17' -O2 multi/pad-pocket/ble_lights.cpp -ldl -o .build/schema-pocket-lights
    & $Python sdk/tools/build.py multi/plugin --target arm32 --no-validate --zig $zig
    $manifest = Get-Content multi/plugin/plugin.json -Raw -Encoding utf8 | ConvertFrom-Json
    $package = (Get-Item -LiteralPath "multi/plugin/build/$($manifest.manufacturer) - VST - $($manifest.name)").FullName
    Copy-Item .build/schema-pad-pocket (Join-Path $package 'Content/schema-pad-pocket')
    Copy-Item .build/schema-pocket-lights (Join-Path $package 'Content/schema-pocket-lights')
    $launcher = (Get-Content -Raw multi/pad-pocket/run-pocket.sh).Replace("`r`n", "`n")
    [System.IO.File]::WriteAllText((Join-Path $package 'Content/run-pocket.sh'), $launcher)
    & $Python lighting/patch_mpc_skin.py $package --session
    $library = Join-Path $package 'VST/schema-session-arm32.so'
    & $zig c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 '-std=c++17' -O2 -fPIC -shared -fvisibility=hidden -Wall -Wextra -DSCHEMA_SESSION_ARM -Isdk/framework '-Wl,--version-script=sdk/tools/exports.map' '-Wl,-s' '-Wl,-z,defs' '-Wl,-z,nodelete' multi/plugin/src/Session.cpp .build/rust/armv7-unknown-linux-gnueabihf/release/libschema_session_worker.a -ldl -lpthread -lm -o $library
    & $zig c++ -std=c++17 lighting/usb_dmx_relay_test.cpp -o multi/relay-test.exe
    & multi/relay-test.exe
    & $zig c++ -target arm-linux-gnueabihf.2.31 -mcpu=cortex_a17 '-std=c++17' -O2 lighting/usb_dmx_relay.cpp -o multi/schema-usb-dmx-relay
    & $Python -c "import sys; sys.path.insert(0,'sdk/tools'); import validate as v; v.REQUIRED_PLUGIN_KEYS=tuple(k for k in v.REQUIRED_PLUGIN_KEYS if k!='file64'); sys.exit(v.validate(sys.argv[1],None,True))" $package
} finally {
    Pop-Location
}
