param(
  [Parameter(Mandatory)][int]$CapturePid,
  [Parameter(Mandatory)][string]$Folder
)
$ErrorActionPreference = 'Stop'
$video = Join-Path $Folder 'c922.mkv'
$escaped = [regex]::Escape($video)
$targets = @(Get-CimInstance Win32_Process -Filter "ProcessId = $CapturePid OR ParentProcessId = $CapturePid" |
    Where-Object { $_.Name -eq 'ffmpeg.exe' -and $_.CommandLine -match $escaped -and $_.CommandLine -match 'c922 Pro Stream Webcam' })
if (!$targets.Count) { throw 'Cannot establish ownership of the camera encoder.' }
foreach ($target in ($targets | Sort-Object ParentProcessId -Descending)) {
    $encoder = Get-Process -Id $target.ProcessId -ErrorAction SilentlyContinue
    if ($encoder -and !$encoder.HasExited) {
        Stop-Process -InputObject $encoder
        if (!$encoder.WaitForExit(10000)) { throw 'Camera encoder did not stop.' }
    }
}
if (!(Test-Path -LiteralPath $video) -or (Get-Item -LiteralPath $video).Length -eq 0) {
    throw 'Camera encoder stopped without a readable file.'
}
