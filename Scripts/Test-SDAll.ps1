param([switch]$SkipBuild,[switch]$Capture,[switch]$Package,[switch]$Measure)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$id=(Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine=(Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$editor=Join-Path $engine 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
function Invoke-SDMapTest([string]$Name,[string]$Map,[string]$Options,[string]$Match){
    $log=Join-Path $root "Saved/Logs/$Name.log"
    $argsLine='"{0}/Enchanter.uproject" /Game/Maps/{1} -game -Multiprocess -unattended -nullrhi -nosound -nop4 {2} -abslog="{3}"' -f $root,$Map,$Options,$log
    $proc=Start-Process $editor -ArgumentList $argsLine -WindowStyle Hidden -PassThru
    if(!$proc.WaitForExit(180000)){$proc.Kill();throw "Timeout $Name"}
    if($proc.ExitCode -or !(Select-String $Match -Path $log)){throw "Failed $Name. See $log"}
    Write-Output "$Name passed"
}
& "$PSScriptRoot/Test-SD.ps1" -SkipBuild:$SkipBuild
Invoke-SDMapTest SDAsync SD_M0 '-SDExitAfterProbe -SDAsyncCook' 'SD M0 rev=2 center=-90\.00cm .*tiles=1 hash=81701159'
Invoke-SDMapTest SDCross SD_NetworkGround '-SDCrossTest' 'SD cross zone .*passed=1'
& "$PSScriptRoot/Test-SDAuthoring.ps1"
& "$PSScriptRoot/Test-SDContact.ps1"
& "$PSScriptRoot/Test-SDMobility.ps1"
& "$PSScriptRoot/Test-SDNet.ps1" -ExerciseRecovery
& "$PSScriptRoot/Test-SDNet.ps1" -BlueprintActors -Port 17839
& "$PSScriptRoot/Test-SDRecovery.ps1"
& "$PSScriptRoot/Test-SDExpansion.ps1" -Network
& "$PSScriptRoot/Test-SDTravel.ps1" -Network
if($Capture){& "$PSScriptRoot/Capture-SD.ps1"}
if($Package){
    & "$PSScriptRoot/Package-SD.ps1"
    & "$PSScriptRoot/Test-SDNet.ps1" -Packaged -ExerciseRecovery
    & "$PSScriptRoot/Test-SDExpansion.ps1" -Packaged -Network
}
if($Measure){& "$PSScriptRoot/Measure-SD.ps1" -Trace}
