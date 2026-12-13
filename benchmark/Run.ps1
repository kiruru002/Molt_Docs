param(
    [Parameter(Mandatory)][string]$EngineDir,
    [Parameter(Mandatory)][string]$MoltProject
)
$ErrorActionPreference = 'Stop'
$exe = Join-Path $EngineDir 'Binaries\Win64\UnrealEditor.exe'
$workspace = Join-Path (Split-Path $MoltProject) 'Molt'
$release = Join-Path $workspace 'game.release.wasm'
$dev = Join-Path $workspace 'game.wasm'
foreach ($file in @($exe,$MoltProject,$release,$dev)) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" }
}
$hold = "$release.$([guid]::NewGuid()).hold"
function Invoke-SpeedProbe([string]$Mode, [int]$Tag) {
    $project = $MoltProject
    $class = '/Script/MoltGame.SpeedProbe'

    $folder = Split-Path $project
    $log = Join-Path $folder "Saved\Logs\Speed-$Tag-$Mode.log"
    if (Test-Path -LiteralPath $log) { throw "Archive existing log first: $log" }
    if ($Mode -eq 'dev') { Move-Item -LiteralPath $release -Destination $hold }
    try {
        $arguments = @(('"' + $project + '"'), '/Engine/Maps/Entry', '-game', '-nullrhi', '-NoSound', '-Unattended', '-NoSplash', '-NoVSync', '-NoLiveCoding', '-SpeedTest', ('-abslog="' + $log + '"'), ('-ExecCmds="Bench.RunSpeed ' + $class + '"'))
        $pr = Start-Process -FilePath $exe -WindowStyle Hidden -WorkingDirectory $folder -ArgumentList $arguments -PassThru
        $pr.PriorityClass = 'AboveNormal'
        if (!$pr.WaitForExit(300000)) { throw "Timeout $log" }
        $rows = (Select-String -LiteralPath $log -Pattern 'PROBE row ').Count
        if ($pr.ExitCode -ne 0 -or $rows -ne 45 -or !(Select-String -LiteralPath $log -Pattern 'PROBE finished 1' -Quiet)) { throw "Failed $log" }
        Write-Output "$Tag $Mode OK"
    } finally {
        if ($Mode -eq 'dev') { Move-Item -LiteralPath $hold -Destination $release }
    }
}
Invoke-SpeedProbe dev 1
Invoke-SpeedProbe release 1
Invoke-SpeedProbe release 2
Invoke-SpeedProbe dev 2
Invoke-SpeedProbe dev 3
Invoke-SpeedProbe release 3
