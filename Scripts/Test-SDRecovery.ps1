param([int]$Port = 19337, [ValidateSet('All','Physics','Replay','Save')][string]$Case = 'All')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$id = (Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine = (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$editor = Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$slot = "SDTest_$([Guid]::NewGuid().ToString('N'))"
function Invoke-StrataProbe([string]$Name, [string]$Options, [string[]]$Expected, [switch]$StopAfterMatch) {
    $log = "$root/Saved/Logs/SD$Name-$PID.log"
    $map = if ($Name -eq 'Replay') { 'SD_BlueprintGround' } else { 'SD_ProofGround' }
    $argsLine = '"{0}/Enchanter.uproject" /Game/Maps/{4} -game -Multiprocess -nullrhi -unattended -nosound -nop4 -NoLiveCoding -abslog="{1}" -FORCELOGFLUSH -ModelContextProtocolPort={2} {3}' -f $root,$log,$Port,$Options,$map
    $proc = Start-Process $editor -ArgumentList $argsLine -WindowStyle Hidden -PassThru
    try {
        for ($i=0; $i -lt 240; ++$i) {
            if ($proc.WaitForExit(500)) { break }
            if ($StopAfterMatch -and (Test-Path $log) -and (Select-String -Path $log -Pattern $Expected[-1])) { break }
        }
        if (!$StopAfterMatch -and (!$proc.HasExited -or $proc.ExitCode)) { throw "Test timed out or failed. See $log" }
        foreach ($pattern in $Expected) {
            $match = Select-String -Path $log -Pattern $pattern
            if (!$match) { throw "Missing $pattern in $log" }
            $match.Line
        }
    } finally {
        if (!$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() }
        $proc.Dispose()
    }
}
if ($Case -in 'Physics','All') {
    Invoke-StrataProbe Physics '-SDPhysicsTest -UseFixedTimeStep -FPS=60' @('SD P01 pass=1')
}
if ($Case -in 'Replay','All') {
    # Start from a finite seek so the replay driver restores the initial replicated state.
    Invoke-StrataProbe Replay ('-SDReplayTest={0} "-ExecCmds=demo.GotoTimeInSeconds 0.1,t.MaxFPS 60"' -f $slot) @('SD replay backward=2','SD replay pass=1')
}
if ($Case -in 'Save','All') {
    Invoke-StrataProbe Save "-SDSaveSlot=$slot -SDProofTest" @('SD Ground rev=4 ','SD collapsed Wall')
    $saved = Get-ChildItem "$root/Saved/Strata/$slot" -Filter 'Terrain_Ground-*.sdj' -Recurse
    if (@($saved).Count -ne 1) { throw "Expected one terrain journal for $slot" }
    $file = [IO.File]::Open($saved.FullName,[IO.FileMode]::Append)
    try { $file.WriteByte(42) } finally { $file.Dispose() }
    Invoke-StrataProbe Restore "-SDSaveSlot=$slot" @('SD restored part Wall .*fallen=1','SD recovered Terrain_Ground','SD Ground rev=4 ') -StopAfterMatch
}
