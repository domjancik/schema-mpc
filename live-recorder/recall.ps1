param([ValidateSet('Page','Start','Stop','Mark','Status')][string]$Action = 'Page')
$ErrorActionPreference = 'Stop'
$url = 'http://127.0.0.1:19108'
function Get-Recorder {
    try { Invoke-RestMethod "$url/api/status" -TimeoutSec 1 }
    catch { $null }
}
$status = Get-Recorder
if (!$status -and $Action -in 'Page','Start') {
    $root = 'E:\Schéma Live Sessions'
    if (!(Test-Path 'E:\')) { throw 'The capture drive E: is unavailable.' }
    New-Item -ItemType Directory -Path $root -Force | Out-Null
    $python = (Get-Command python -CommandType Application | Select-Object -First 1).Source
    $arguments = @(('"' + (Join-Path $PSScriptRoot 'recorder.py') + '"'),
                   '--midi', '"MPC Key 37 MIDI"', '--osc-bind', '0.0.0.0',
                   '--osc-peer', '192.168.1.245', '--zoom-activity', '--zoom-disabled', '1,2',
                   '--dmx-listen', '0.0.0.0:19110', '--dmx-peer', '192.168.1.245')
    $remoteToken = Join-Path $PSScriptRoot 'recorder-remote-token.txt'
    $midiDevices = Join-Path $PSScriptRoot 'midi-devices.json'
    if (Test-Path -LiteralPath $midiDevices -PathType Leaf) {
        $arguments += @('--midi-devices-config', ('"' + $midiDevices + '"'))
    }
    if (Test-Path -LiteralPath $remoteToken -PathType Leaf) {
        $arguments += @('--remote-token-file', ('"' + $remoteToken + '"'),
                        '--remote-bind', '0.0.0.0', '--remote-peer', '192.168.1.245',
                        '--preview-fps', '1')
    }
    $live = Get-ChildItem -LiteralPath $root -Directory | Sort-Object Name -Descending |
        Where-Object {
            !(Test-Path (Join-Path $_.FullName 'stop-take')) -and
            @(Get-ChildItem -LiteralPath $_.FullName -Filter '*progress*' -File |
                Where-Object LastWriteTime -gt (Get-Date).AddSeconds(-8)).Count -ge 1
        } | Select-Object -First 1
    if ($live) { $arguments += @('--adopt', ('"' + $live.FullName + '"')) }
    $daemon = Start-Process -FilePath $python -ArgumentList $arguments -WindowStyle Hidden -PassThru
    for ($i = 0; $i -lt 30 -and !$status -and !$daemon.HasExited; $i++) {
        Start-Sleep -Milliseconds 200
        $status = Get-Recorder
    }
}
if (!$status) { throw 'The recorder service is unavailable.' }
if ($Action -in 'Start','Stop','Mark') {
    Invoke-RestMethod "$url/api/$($Action.ToLowerInvariant())" -Method Post -Headers @{ Origin = $url } | Out-Null
}
if ($Action -eq 'Status') { $status | ConvertTo-Json -Depth 5 }
else { $url }
