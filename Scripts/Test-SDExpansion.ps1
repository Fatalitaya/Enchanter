param(
    [ValidateSet('SD_Landslide','SD_LooseLayer','SD_SDF','SD_ChaosHeightfield')]
    [string[]]$Maps = @('SD_Landslide','SD_LooseLayer','SD_SDF','SD_ChaosHeightfield'),
    [switch]$Network,
    [switch]$Packaged,
    [int]$Port = 18996,
    [int]$TimeoutSeconds = 150
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$id = (Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine = (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$editor = Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$cases = @{SD_Landslide=0;SD_LooseLayer=1;SD_SDF=2;SD_ChaosHeightfield=3}
$slot = 'M5_' + [Guid]::NewGuid().ToString('N')
$failures = @()
function Start-SDExpansionPeer([string]$Arguments,[string]$LogPath,[int]$McpPort) {
    $opts = '"{0}/Enchanter.uproject" {1} -Multiprocess -nullrhi -nosound -unattended -nop4 -NoLiveCoding -FORCELOGFLUSH -abslog="{2}" -ModelContextProtocolPort={3}' -f $root,$Arguments,$LogPath,$McpPort
    $exe=$editor
    if ($Packaged) {
        $exe=if ($Arguments -match ' -server ') {
            "$root/Saved/SDPackages/Server/WindowsServer/Enchanter/Binaries/Win64/EnchanterServer.exe"
        } else {
            "$root/Saved/SDPackages/Development/Windows/Enchanter/Binaries/Win64/Enchanter.exe"
        }
        $opts=$opts.Replace(('"{0}/Enchanter.uproject" ' -f $root),'')
    }
    Start-Process $exe -ArgumentList $opts -WindowStyle Hidden -PassThru
}
function Get-SDExpansionHash([string]$LogPath) {
    $pattern = "SD Expansion .*backend=$backend rev=\d+ stage=\d+ hash=([0-9A-Fa-f]+)"
    $match = Select-String -Path $LogPath -Pattern $pattern | Select-Object -Last 1
    if (!$match) { throw "Missing state in $LogPath" }
    return $match.Matches[0].Groups[1].Value
}
function Invoke-SDExpansionProbe([string]$Mode,[string]$Arguments) {
    $log = "$root/Saved/Logs/M5-$map-$Mode-$PID.log"
    $proc = Start-SDExpansionPeer "$Arguments -SDExpansionTest" $log ($Port+1)
    try {
        if (!$proc.WaitForExit($TimeoutSeconds*1000)) { throw "Timeout $log" }
        if ($proc.ExitCode -or !(Select-String -Path $log -SimpleMatch "SD Expansion probe backend=$backend saveCollision=ok")) { throw "Collision probe failed $log" }
        if (Select-String -Path $log -Pattern 'triangle fallback|Fatal error|Ensure condition failed') { throw "Unexpected fallback or ensure $log" }
        if ($Mode -eq 'Restore' -and !(Select-String -Path $log -SimpleMatch 'SD Expansion recovered')) { throw "Did not restore $log" }
        $hash = Get-SDExpansionHash $log
        Write-Host "$map $Mode hash=$hash"
        return $hash
    } finally {
        if (!$proc.HasExited) { $proc.Kill(); $proc.WaitForExit() }
        $proc.Dispose()
    }
}
foreach ($map in $Maps) {
    $backend = $cases[$map]
    $server = $null
    try {
        $launch = "/Game/Maps/$map -game -SDSaveSlot=$slot -UseFixedTimeStep -FPS=60"
        $initial = Invoke-SDExpansionProbe 'First' $launch
        if ((Invoke-SDExpansionProbe 'Restore' $launch) -ne $initial) { throw "$map restore mismatch" }
        if ($Network) {
            $serverLog = "$root/Saved/Logs/M5-$map-Server-$PID.log"
            $net = '-PktLag=50 -PktLoss=5'
            $server = Start-SDExpansionPeer "/Game/Maps/$map -server -port=$Port $net" $serverLog ($Port+2)
            $deadline = [DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
            while (!(Test-Path $serverLog) -or !(Select-String -Path $serverLog -SimpleMatch "backend=$backend rev=2")) {
                if ($server.HasExited -or [DateTime]::UtcNow -gt $deadline) { throw "Server failed $serverLog" }
                Start-Sleep -Milliseconds 250
            }
            $client = Invoke-SDExpansionProbe 'LateJoin' "127.0.0.1:$Port -game $net"
            if ($client -ne $initial -or (Get-SDExpansionHash $serverLog) -ne $initial) { throw "$map replication mismatch" }
            foreach ($flag in @('PktLag set to 50','PktLoss set to 5')) {
                if (!(Select-String -Path $serverLog -SimpleMatch $flag)) { throw "Missing $flag in $serverLog" }
            }
        }
    } catch {
        $failures += $_.Exception.Message
        Write-Warning $_.Exception.Message
    } finally {
        if ($server) {
            if (!$server.HasExited) { $server.Kill(); $server.WaitForExit() }
            $server.Dispose()
        }
    }
}
if ($failures.Count) { throw ($failures -join [Environment]::NewLine) }


