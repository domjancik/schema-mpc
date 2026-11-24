$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$engine = Join-Path $PSScriptRoot '../deps/schema-rs'
$patch = Join-Path $PSScriptRoot 'schema-rs-color.patch'
if (!(Test-Path -LiteralPath (Join-Path $engine 'Cargo.toml'))) {
    throw 'Initialize the schema-rs Git submodule before building the Key 37 plug-in.'
}
& git -C $engine apply --reverse --check -- $patch 2>$null
if ($LASTEXITCODE -eq 0) {
    return
}
& git -C $engine apply --check -- $patch
if ($LASTEXITCODE -ne 0) {
    throw 'The Key 37 engine patch conflicts with the schema-rs checkout.'
}
& git -C $engine apply -- $patch
if ($LASTEXITCODE -ne 0) {
    throw 'Could not apply the Key 37 engine patch.'
}
