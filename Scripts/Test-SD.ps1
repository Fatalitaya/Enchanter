param([string]$EngineRoot, [switch]$SkipBuild)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$project = Join-Path $root 'Enchanter.uproject'
if (!$EngineRoot) {
    $id = (Get-Content $project -Raw | ConvertFrom-Json).EngineAssociation
    $EngineRoot = (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
}
$engine = Join-Path $EngineRoot 'Engine'
$editor = Join-Path $engine 'Binaries/Win64/UnrealEditor-Cmd.exe'
if (!$SkipBuild) {
    & "$engine/Build/BatchFiles/Build.bat" EnchanterEditor Win64 Development "-Project=$project" -WaitMutex
    if ($LASTEXITCODE) { throw 'Editor build failed' }
}
function Invoke-SDCheck([string]$Name, [string]$Options, [string[]]$Expected) {
    $log = Join-Path $root "Saved/Logs/$Name.log"
    $arguments = '"{0}" {1} -Multiprocess -nullrhi -nosound -unattended -nop4 -NoLiveCoding -abslog="{2}"' -f $project,$Options,$log
    $process = Start-Process $editor -ArgumentList $arguments -WindowStyle Hidden -PassThru
    if (!$process.WaitForExit(180000)) {
        $process.Kill()
        throw "Timed out. See $log"
    }
    if ($process.ExitCode) { throw "UE failed. See $log" }
    foreach ($pattern in $Expected) {
        $result = Select-String -Path $log -Pattern $pattern
        if (!$result) { throw "Missing $pattern in $log" }
        $result.Line
    }
}
Invoke-SDCheck SDTests '/Engine/Maps/Entry "-ExecCmds=Automation RunTests StrataDestruction;Quit" "-TestExit=Automation Test Queue Empty"' @(
    'Result=\{Success\}.*StrataDestruction.Core.G01',
    'Result=\{Success\}.*StrataDestruction.Runtime.Commit',
    'Result=\{Success\}.*StrataDestruction.Core.S01',
    'Result=\{Success\}.*StrataDestruction.Net.Snapshot',
    'Result=\{Success\}.*StrataDestruction.Core.G02',
    'TEST COMPLETE. EXIT CODE: 0'
)
Invoke-SDCheck SDProbe '/Game/Maps/SD_M0 -game -SDExitAfterProbe' @(
    'SD M0 rev=1 center=-?0\.00cm',
    'SD M0 rev=2 center=-90\.00cm'
)
Invoke-SDCheck SDProof '/Game/Maps/SD_ProofGround -game -SDProofTest' @(
    'SD Ground rev=2 center=-90\.00cm',
    'SD Ground rev=3 center=-126\.00cm',
    'SD proof rays=21 duplicate=ok',
    'SD Ground rev=4 .*tiles=2',
    'SD collapsed Wall'
)
Invoke-SDCheck SDBlueprintProbe '/Game/Maps/SD_BlueprintGround -game -SDProofTest' @(
    'SD BP_SD_Terrain_C_.*rev=3 center=-126\.00cm',
    'SD proof rays=21 duplicate=ok',
    'SD collapsed BP_SD_Building_C_'
)
Invoke-SDCheck SDActorTest '/Game/Maps/SD_BlueprintGround -game "-ExecCmds=Automation RunTests Enchanter.Strata.BlueprintActors;Quit" "-TestExit=Automation Test Queue Empty"' @(
    'Result=\{Success\}.*Enchanter.Strata.BlueprintActors',
    'TEST COMPLETE. EXIT CODE: 0'
)
Invoke-SDCheck YardThrowTest '/Game/Enchanter/Lvl_Test -game "-ExecCmds=Automation RunTests Enchanter.Yard.Grenade;Quit" "-TestExit=Automation Test Queue Empty"' @(
    'Yard throw',
    'Yard blast .*damaged=[1-9][0-9]* craterQueued=1',
    'Result=\{Success\}.*Enchanter.Yard.Grenade',
    'TEST COMPLETE. EXIT CODE: 0'
)