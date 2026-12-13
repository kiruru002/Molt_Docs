param(
    [Parameter(Mandatory)][string]$MoltRoot,
    [string]$ExtraRoot,
    [string]$ExtraClass,
    [ValidateSet('Development','Shipping','Both')][string]$Configuration='Both',
    [int]$Rounds=5,
    [int]$First=1,
    [string]$OutputName='Measured'
)
$ErrorActionPreference = 'Stop'
function Invoke-GameProbe([string]$Kind,[string]$Config,[int]$Round) {
    $root = $MoltRoot
    $class = switch ($Kind) {
        'CPP' { '/Script/MoltSpeedTest.NativeSpeedProbe' }
        'BP' { '/Game/BP_SpeedProbe.BP_SpeedProbe_C' }
        'W2C' { '/Script/MoltGame.SpeedProbe' }
        'Extra' { $root = $ExtraRoot; $ExtraClass }
    }
    $name = Split-Path $root -Leaf
    $stage = Join-Path $root "Saved\StagedBuilds\Windows\$name"
    $file = if ($Config -eq 'Shipping') { "$name-Win64-Shipping.exe" } else { "$name.exe" }
    $exe = Join-Path $stage "Binaries\Win64\$file"
    $out = Join-Path $root "Saved\$OutputName\$Config"
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $log = Join-Path $out "Reference-$Round-$Kind.log"
    if (Test-Path -LiteralPath $log) { throw "Archive previous measurement first: $log" }
    $argsGame = @('/Engine/Maps/Entry','-nullrhi','-NoSound','-Unattended','-NoSplash','-NoVSync','-SpeedTest',"-ProbeClass=$class")
    $started = [DateTime]::UtcNow.AddSeconds(-1)
    $proc = Start-Process -FilePath $exe -WindowStyle Hidden -WorkingDirectory (Split-Path $exe) -ArgumentList $argsGame -PassThru
    $proc.PriorityClass = 'AboveNormal'
    if (!$proc.WaitForExit(180000)) { throw "Timed out: $file $Kind pid=$($proc.Id)" }
    $paths = @("$stage\Saved", "$env:LOCALAPPDATA\$name\Saved", "$root\Saved")
    $found = @($paths | ForEach-Object {
        Get-Item -LiteralPath (Join-Path $_ "Reference-$($proc.Id).txt") -ErrorAction SilentlyContinue
    } | Where-Object LastWriteTimeUtc -ge $started)
    if ($found.Count -ne 1) { throw "Report count $($found.Count) for $file $Kind pid=$($proc.Id) exit=$($proc.ExitCode)" }
    $raw = Get-Content -LiteralPath $found[0].FullName
    if ($proc.ExitCode -ne 0 -or $raw[0] -ne "BUILD $Config CLASS $class WORLD Entry" -or $raw[-1] -ne 'PROBE finished 1' -or @($raw -match '^PROBE row ').Count -ne 45) {
        throw "Invalid $file $Kind $($found[0].FullName) - $($raw[0]) $($raw[-1])"
    }
    Copy-Item -LiteralPath $found[0].FullName -Destination $log
    $busy = @(Get-Process -Name cl,link,rustc -ErrorAction SilentlyContinue).Count
    Write-Output "$Config $Round $Kind OK compilerProcessesAtExit=$busy"
}
$cases = @('CPP','W2C','BP')
if ($ExtraRoot -and $ExtraClass) { $cases += 'Extra' }
$builds = if ($Configuration -eq 'Both') { @('Development','Shipping') } else { @($Configuration) }
for ($round = $First; $round -lt $First + $Rounds; $round++) {
    for ($i=0; $i -lt $cases.Count; $i++) {
        $kind = $cases[($round - 1 + $i) % $cases.Count]
        for ($j=0; $j -lt $builds.Count; $j++) {
            $config = $builds[($round - 1 + $i + $j) % $builds.Count]
            Invoke-GameProbe $kind $config $round
        }
    }
}
