param([int]$Port = 17829, [switch]$BlueprintActors, [switch]$ExerciseRecovery, [switch]$Packaged)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$id = (Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine = (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$editor = Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$children = [Collections.Generic.List[Diagnostics.Process]]::new()
function Start-SDPeer([string]$Name, [string]$Options, [string]$Pattern) {
    $log = "$root/Saved/Logs/$Name-$PID.log"
    $arguments = '"{0}/Enchanter.uproject" {1} -Multiprocess -nullrhi -nosound -unattended -nop4 -NoLiveCoding -abslog="{2}" -FORCELOGFLUSH -PktLag=50 -PktLoss=5 -ModelContextProtocolPort={3}' -f $root,$Options,$log,($Port+1+$children.Count)
    $exe=$editor
    if ($Packaged) {
        $exe=if ($Name -eq 'SDServer') {
            "$root/Saved/SDPackages/Server/WindowsServer/Enchanter/Binaries/Win64/EnchanterServer.exe"
        } else {
            "$root/Saved/SDPackages/Development/Windows/Enchanter/Binaries/Win64/Enchanter.exe"
        }
        $arguments=$arguments.Replace(('"{0}/Enchanter.uproject" ' -f $root),'')
    }
    $proc = Start-Process $exe -ArgumentList $arguments -WindowStyle Hidden -PassThru
    $children.Add($proc)
    for ($i=0; $i -lt 180; $i++) {
        if ($proc.HasExited) { break }
        if (Test-Path $log) {
            if (Select-String -Path $log -Pattern 'NetDriverCreateFailure|LoadMap: failed to Listen|PendingConnectionFailure') {
                throw "Network initialization or login failed. See $log"
            }
            $found = Select-String -Path $log -Pattern $Pattern
            if ($found) { return $log }
        }
        Start-Sleep -Milliseconds 500
    }
    throw "Peer failed or timed out. See $log"
}
try {
    $map = if ($BlueprintActors) { 'SD_BlueprintGround' } else { 'SD_ProofGround' }
    $zone = if ($BlueprintActors) { 'BP_SD_Terrain_C_\d+' } else { 'Ground' }
    $structure = if ($ExerciseRecovery -and !$BlueprintActors) { '-SDNetStructureTest' } else { '' }
    $server = Start-SDPeer SDServer "/Game/Maps/$map -server -port=$Port -SDNetTest $structure" "SD $zone rev=2"
    $pattern = "SD $zone rev=3 center=-126\.00cm .*hash=([0-9A-Fa-f]+)"
    $recovery = if ($ExerciseRecovery) { '-SDRepairTest' } else { '' }
    $first = Start-SDPeer SDClientA "127.0.0.1:$Port -game $recovery" $pattern
    if (!(Select-String -Path $first -Pattern "SD $zone rev=2")) { throw 'First client skipped initial version' }
    $late = Start-SDPeer SDClientB "127.0.0.1:$Port -game" $pattern
    $logs = @($server,$first,$late)
    if ($ExerciseRecovery) {
        if (!(Select-String -Path $first -Pattern 'SD recovered region')) { throw 'First client did not exercise recovery' }
        $rubble = 'SD rubble Wall hash=([0-9A-Fa-f]+)'
        if ($structure) {
            foreach ($log in $logs) {
                for ($i=0; $i -lt 60 -and !(Select-String -Path $log -Pattern $rubble); ++$i) {
                    Start-Sleep -Milliseconds 250
                }
                if (!(Select-String -Path $log -Pattern $rubble)) { throw "No settled wall in $log" }
            }
        }
        $client = $children[1]
        if (!$client.HasExited) { $client.Kill(); $client.WaitForExit() }
        $returning = Start-SDPeer SDReconnect "127.0.0.1:$Port -game -SDRepairTest" $pattern
        if (!(Select-String -Path $returning -Pattern 'SD recovered region')) { throw 'Reconnect recovery not observed' }
        $logs += $returning
        if ($structure) {
            $poses = foreach ($log in $logs) {
                $line = Select-String -Path $log -Pattern $rubble | Select-Object -Last 1
                if (!$line) { throw "Missing replicated rubble in $log" }
                Write-Host $line.Line
                $line.Matches[0].Groups[1].Value
            }
            if (($poses | Select-Object -Unique).Count -ne 1) { throw 'Rubble pose mismatch' }
        }
    }
    $hashes = foreach ($log in $logs) {
        foreach ($flag in @('PktLag set to 50','PktLoss set to 5')) {
            if (!(Select-String -Path $log -SimpleMatch $flag)) { throw "Missing $flag in $log" }
        }
        $line = Select-String -Path $log -Pattern $pattern | Select-Object -Last 1
        if (!$line) { throw "Missing snapshot in $log" }
        Write-Host $line.Line
        $line.Matches[0].Groups[1].Value
    }
    if (($hashes | Select-Object -Unique).Count -ne 1) { throw 'Snapshot mismatch' }
} finally {
    foreach ($proc in $children) {
        if (!$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() }
        $proc.Dispose()
    }
}
