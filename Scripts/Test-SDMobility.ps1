param([string]$Map='/Game/Maps/SD_ProofGround',[int]$TimeoutSeconds=120)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$id = (Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine = (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$editor = Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$log = "$root/Saved/Logs/SDMobility-$PID.log"
$options = '"{0}/Enchanter.uproject" {1} -game -SDMobilityTest -Multiprocess -nullrhi -nosound -unattended -nop4 -NoLiveCoding -ModelContextProtocolPort=19522 -FORCELOGFLUSH -abslog="{2}" -UseFixedTimeStep -FPS=60' -f $root,$Map,$log
$proc = Start-Process $editor -ArgumentList $options -WindowStyle Hidden -PassThru
try {
    if (!$proc.WaitForExit($TimeoutSeconds*1000)) { throw "Timeout $log" }
    $lines = Select-String -Path $log -SimpleMatch 'SD mobility'
    $lines.Line
    if ($proc.ExitCode -or !($lines.Line -match 'SD mobility result vehicle=1 ai=1 gap=1')) { throw "Mobility test failed $log" }
} finally {
    if (!$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() }
    $proc.Dispose()
}
