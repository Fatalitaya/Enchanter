param(
    [ValidateRange(0,3600)][int]$Warmup=30,[ValidateRange(1,3600)][int]$Duration=120,[ValidateRange(1,100)][int]$Repeats=3,
    [ValidateSet('Baseline','Steady','Burst','Chain','Scatter')]
    [string[]]$Scenarios=@('Baseline','Steady','Burst','Chain','Scatter'),
    [switch]$NullRHI,[switch]$Trace,[string]$Executable,[switch]$Dedicated
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$project=Join-Path $root 'Enchanter.uproject'
$prefix=''
if($Dedicated){
    $NullRHI=$true
    if(!$Executable){$Executable=Join-Path $root 'Saved/SDPackages/Server/WindowsServer/Enchanter/Binaries/Win64/EnchanterServer.exe'}
}
if(!$Executable){
    $id=(Get-Content $project -Raw | ConvertFrom-Json).EngineAssociation
    $Executable=Join-Path (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
    $prefix='"{0}" ' -f $project
}
$folder=Join-Path $root ("Saved/SDMetrics/"+(Get-Date -Format 'yyyyMMdd-HHmmss')+"-$PID")
New-Item -ItemType Directory -Path $folder | Out-Null
$machine=[ordered]@{
    cpu=(Get-CimInstance Win32_Processor).Name
    gpu=(Get-CimInstance Win32_VideoController).Name
    binary=$Executable
    build=(Get-FileHash $Executable).Hash
    git=(git -C $root rev-parse HEAD)
    warmup=$Warmup
    duration=$Duration
    repeats=$Repeats
    scenarios=$Scenarios
    deltaDefinition='Per-run percentile minus corresponding baseline percentile (ms); missing timings left blank'
    scatter='64 requests per second, synthetic, one process'
    render=!$NullRHI
    dedicated=[bool]$Dedicated
    resolution='1280x720'
}
$machine | ConvertTo-Json | Set-Content "$folder/machine.json"
function Get-SDDelta($Value,$Reference){
    if($null -ne $Value -and $null -ne $Reference){return [math]::Round($Value-$Reference,4)}
}
$baselines=@{}
# Run the reference first when requested. A filtered run without it reports only absolute timings.
foreach($case in @('Baseline','Steady','Burst','Chain','Scatter')){
    if($Scenarios -notcontains $case){continue}
    for($i=1;$i -le $Repeats;$i++){
        $label="$case-$i"
        $log=Join-Path $folder "$label.log"
        $options=$prefix+('/Game/Maps/SD_PerformanceGround -game -Multiprocess -windowed -ResX=1280 -ResY=720 -RenderOffscreen -nosound -unattended -nop4 -SDLoad={0} -SDWarmup={1} -SDDuration={2} -abslog="{3}"' -f $case,$Warmup,$Duration,$log)
        if($Trace){$options+=' -trace=cpu,frame,gpu,bookmark,net -tracefile="'+$folder+'/'+$label+'.utrace"'}
        if($NullRHI){$options+=' -nullrhi'}
        if($Dedicated){
            $options=$options.Replace(' -game ',' -server -port=18277 -ini:Engine:[/Script/OnlineSubsystemUtils.IpNetDriver]:NetServerMaxTickRate=30 ')
        }
        $proc=Start-Process -FilePath $Executable -ArgumentList $options -PassThru -WindowStyle Hidden
        if(!$proc.WaitForExit(($Duration+$Warmup+240)*1000)){$proc.Kill();throw "$label timeout"}
        $lines=Get-Content $log
        $summary=$lines | Select-String "SD load=$case issued=(\d+) accepted=(\d+)" | Select-Object -Last 1
        if(!$summary){throw "Failed $label, see $log"}
        $metrics=@{}
        foreach($m in [regex]::Matches($summary.Line,'(\w+)=(-?\d+(?:\.\d+)?)')){
            $value=[double]::Parse($m.Groups[2].Value,[cultureinfo]::InvariantCulture)
            if($value -ge 0){$metrics[$m.Groups[1].Value]=$value}
        }
        foreach($key in 'issued','accepted','committed','unchanged','failed','rejected','pending','peak','oldestMs','gtSamples','gpuSamples'){
            if(!$metrics.ContainsKey($key)){throw "Missing $key for $label. Rebuild SDScenario and inspect $log"}
        }
        if($case -eq 'Baseline'){$baselines[$i]=$metrics}
        $base=$baselines[$i]
        $expected=switch($case){Baseline{0} Burst{80} Scatter{64*$Duration} default{20*$Duration}}
        $result=[pscustomobject]@{
            Case=$case;Run=$i;Issued=$metrics.issued;Accepted=$metrics.accepted;Committed=$metrics.committed
            Rejected=$metrics.rejected;NoChange=$metrics.unchanged;Failed=$metrics.failed;Pending=$metrics.pending
            PeakOutstanding=$metrics.peak;OldestMs=$metrics.oldestMs
            CommitP95Ms=$metrics.commit95;CommitP99Ms=$metrics.commit99
            GTSamples=$metrics.gtSamples;GPUSamples=$metrics.gpuSamples
            TerrainSamples=$metrics.samples;TerrainP95Ms=$metrics.terrain95;TerrainP99Ms=$metrics.terrain99
            SampleHz=[Math]::Round($metrics.samples/$Duration,2)
            GTP95Ms=$metrics.gt95;GTP99Ms=$metrics.gt99;GPUP95Ms=$metrics.gpu95;GPUP99Ms=$metrics.gpu99
            GTDeltaP95Ms=Get-SDDelta $metrics.gt95 $base.gt95
            GTDeltaP99Ms=Get-SDDelta $metrics.gt99 $base.gt99
            GPUDeltaP95Ms=Get-SDDelta $metrics.gpu95 $base.gpu95
            GPUDeltaP99Ms=Get-SDDelta $metrics.gpu99 $base.gpu99
        }
        $result | Export-Csv "$folder/results.csv" -Append -NoTypeInformation
        $result
        if($proc.ExitCode -or $metrics.pending -or $metrics.failed -or $metrics.issued -ne $expected -or
           $metrics.issued -ne ($metrics.accepted+$metrics.rejected) -or
           $metrics.accepted -ne ($metrics.committed+$metrics.unchanged)){
            throw "Incomplete $label, see $log"
        }
        if(!$NullRHI -and (!$metrics.gtSamples -or !$metrics.gpuSamples)){
            Write-Warning "Frame timing unavailable for one or both counters in $label"
        }
    }
}
