param([string]$Output = (Join-Path $PSScriptRoot 'mpc-capture.exe'))
$ErrorActionPreference = 'Stop'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vcvars = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find 'VC\Auxiliary\Build\vcvars64.bat' | Select-Object -First 1
if (!$vcvars) { throw 'Install the Visual Studio C++ Build Tools and Windows SDK.' }
$directory = Split-Path -Parent ([IO.Path]::GetFullPath($Output))
New-Item -Path $directory -ItemType Directory -Force | Out-Null
$Output = [IO.Path]::GetFullPath($Output)
$build = Join-Path $directory 'build-mpc-capture.cmd'
@"
@echo off
call "$vcvars" >nul
if errorlevel 1 exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /Fe:"$Output" /Fo:"$Output.obj" "$PSScriptRoot\mpc_capture.cpp" /link d3d11.lib dxgi.lib windowsapp.lib user32.lib
"@ | Set-Content -LiteralPath $build -Encoding ascii
& cmd.exe /d /c $build
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
