param([string]$EngineRoot)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$project = Join-Path $root 'Enchanter.uproject'
if (!$EngineRoot) {
    $id = (Get-Content -LiteralPath $project -Raw | ConvertFrom-Json).EngineAssociation
    $EngineRoot = (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
}
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$failed = @()
foreach ($case in 'Entry','SD_AuthoringGround','SD_Landscape_SDWork','Pier','Scatter') {
    $map = if ($case -in 'Pier','Scatter') { 'SD_AuthoringGround' } else { $case }
    $target = if ($map -eq 'Entry') { '/Engine/Maps/Entry' } else { "/Game/Maps/$map -game" }
    $test = if ($map -eq 'Entry') { 'Strata.Editor.Authoring' } else { 'Strata.Terrain.GroundProbes' }
    if ($case -eq 'Pier') { $test = 'Strata.Structure.Pier' }
    if ($case -eq 'Scatter') { $test = 'Strata.Terrain.Scatter' }
    $log = Join-Path $root "Saved/Logs/SDAuthoring-$case.log"
    $options = '"{0}" {1} -Multiprocess -NoAssetRegistryCache -NullRHI -Unattended -NoP4 -NoSound -NoLiveCoding "-ExecCmds=Automation RunTests {2};Quit" "-TestExit=Automation Test Queue Empty" -Abslog="{3}"' -f $project,$target,$test,$log
    $process = Start-Process -FilePath $editor -ArgumentList $options -WindowStyle Hidden -PassThru
    if (!$process.WaitForExit(180000)) {
        $process.Kill()
        $failed += "$map timed out"
        continue
    }
    $result = Select-String -LiteralPath $log -SimpleMatch -Pattern "Path={$test}",' rays='
    $result.Line
    if ($process.ExitCode -ne 0 -or !($result.Line -match 'Test Completed.*Result=\{Success\}')) {
        $failed += $log
    }
}
if ($failed.Count) { throw "Strata authoring regression failed $failed" }
