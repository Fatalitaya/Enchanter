param(
    [ValidateSet('SD_NetworkWP','SD_NetworkGround')][string]$Map='SD_NetworkWP',
    [switch]$Network,
    [int]$Port=19856,
    [int]$TimeoutSeconds=150
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$id=(Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine=(Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$editor=Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$children=[Collections.Generic.List[Diagnostics.Process]]::new()
function Start-SDTravel([string]$Options,[string]$Log) {
    $opts='"{0}/Enchanter.uproject" {1} -Multiprocess -nullrhi -nosound -unattended -nop4 -NoLiveCoding -FORCELOGFLUSH -abslog="{2}" -ModelContextProtocolPort={3}' -f $root,$Options,$Log,($Port+1+$children.Count)
    $peer=Start-Process $editor -ArgumentList $opts -WindowStyle Hidden -PassThru
    $children.Add($peer)
    return $peer
}
try {
    $log="$root/Saved/Logs/SDTravel-$Map-$PID.log"
    $clientLog="$root/Saved/Logs/SDTravelClient-$Map-$PID.log"
    if ($Network) {
        $net='-PktLag=50 -PktLoss=5'
        $server=Start-SDTravel "/Game/Maps/$Map -server -port=$Port -SDTravelTest $net" $log
        $deadline=[DateTime]::UtcNow.AddSeconds(100)
        while (!(Test-Path $log) -or !(Select-String -Path $log -SimpleMatch "IpNetDriver listening on port $Port")) {
            if ($server.HasExited -or [DateTime]::UtcNow -gt $deadline) { throw "Server not ready $log" }
            Start-Sleep -Milliseconds 300
        }
        # NullRHI easily exceeds 1,000 client moves/s and exhausts the 96-move
        # prediction history within the simulated RTT. Use the 60 Hz target.
        $client=Start-SDTravel "127.0.0.1:$Port -game $net `"-ExecCmds=t.MaxFPS 60`"" $clientLog
    } else {
        $server=Start-SDTravel "/Game/Maps/$Map -game -UseFixedTimeStep -FPS=60 -SDTravelTest" $log
    }
    if (!$server.WaitForExit(1000*$TimeoutSeconds)) { throw "Timed out $log" }
    $wp=[int]($Map -eq 'SD_NetworkWP')
    (Select-String -Path $log -SimpleMatch 'SD travel').Line
    if ($server.ExitCode -or !(Select-String -Path $log -SimpleMatch "SD travel wp=$wp completed=8 passed=1")) { throw "Travel failed $log" }
    if ($Network) {
        foreach ($peerLog in @($log,$clientLog)) {
            foreach ($flag in @('PktLag set to 50','PktLoss set to 5')) {
                if (!(Select-String -Path $peerLog -SimpleMatch $flag)) { throw "Missing $flag in $peerLog" }
            }
            if (Select-String -Path $peerLog -Pattern 'SDCookMesh .* NOT Supported|could not resolve the new relative movement base') {
                throw "Unresolved movement base in $peerLog"
            }
        }
        $acks=@(Select-String -Path $log -Pattern 'SD travel remote ack stop=(\d+) signature=([0-9a-f]{8})')
        $landings=@(Select-String -Path $clientLog -Pattern 'SD travel client landed signature=([0-9a-f]{8})')
        if ($acks.Count -ne 6 -or $landings.Count -ne 6) { throw "Arrival count mismatch $clientLog" }
        foreach ($i in 0..5) {
            if ($acks[$i].Matches[0].Groups[1].Value -ne "$i" -or $acks[$i].Matches[0].Groups[2].Value -ne $landings[$i].Matches[0].Groups[1].Value) {
                throw "Client and server disagree at $i"
            }
        }
    }
} finally {
    foreach ($proc in $children) {
        if (!$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() }
        $proc.Dispose()
    }
}

