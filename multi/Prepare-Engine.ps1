$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$engine = Join-Path $PSScriptRoot '../deps/schema-rs'
if (!(Test-Path -LiteralPath (Join-Path $engine 'Cargo.toml'))) {
    throw 'Initialize the schema-rs Git submodule before building the Key 37 plug-in.'
}
foreach ($name in @('schema-rs-color.patch', 'schema-rs-drivers.patch')) {
    $patch = Join-Path $PSScriptRoot $name
    & git -C $engine apply --reverse --check -- $patch 2>$null
    if ($LASTEXITCODE -eq 0) { continue }
    & git -C $engine apply --check -- $patch
    if ($LASTEXITCODE -ne 0) {
        throw "The Key 37 engine patch $name conflicts with the schema-rs checkout."
    }
    & git -C $engine apply -- $patch
    if ($LASTEXITCODE -ne 0) {
        throw "Could not apply the Key 37 engine patch $name."
    }
}
