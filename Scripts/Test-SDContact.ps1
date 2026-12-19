param([int]$TimeoutSeconds=180,[int]$Port=19525)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$id=(Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine=(Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$editor=Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$log="$root/Saved/Logs/SDContact-$PID.log"
$options='"{0}/Enchanter.uproject" /Game/Maps/SD_ProofGround -game -Multiprocess -nullrhi -nosound -unattended -nop4 -NoLiveCoding -ModelContextProtocolPort={1} -FORCELOGFLUSH -abslog="{2}" -UseFixedTimeStep -FPS=60 "-ExecCmds=Automation RunTests Strata.Terrain.C02;Quit" "-TestExit=Automation Test Queue Empty"' -f $root,$Port,$log
$proc=Start-Process $editor -ArgumentList $options -WindowStyle Hidden -PassThru
try {
    if (!$proc.WaitForExit($TimeoutSeconds*1000)) { throw "C02 timed out. See $log" }
    (Select-String -Path $log -Pattern 'SD C02|C02 phase|Result=.*Strata.Terrain.C02').Line
    if ($proc.ExitCode) { throw "C02 failed. See $log" }
    foreach ($pattern in @('SD C02 asleep=1 awake=1 fall=.*raised=.*protected=.*ready=1','Result=\{Success\}.*Strata\.Terrain\.C02','TEST COMPLETE. EXIT CODE: 0')) {
        if (!(Select-String -Path $log -Pattern $pattern)) { throw "Missing $pattern in $log" }
    }
} finally {
    if (!$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() }
    $proc.Dispose()
}
