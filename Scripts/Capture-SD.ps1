param([int]$Width=1280,[int]$Height=720)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$project=Join-Path $root 'Enchanter.uproject'
$id=(Get-Content $project -Raw|ConvertFrom-Json).EngineAssociation
$editor=Join-Path (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
foreach($mode in 'Collision','Clean','Full'){
    $log=Join-Path $root "Saved/Logs/SDCapture-$mode.log"
    $arg='"{0}" /Game/Maps/SD_ProofGround -game -Multiprocess -unattended -NoSound -RenderOffscreen -windowed -ResX={1} -ResY={2} -UseFixedTimeStep -FPS=30 -SDCapture={3} -abslog="{4}"' -f $project,$Width,$Height,$mode,$log
    if($mode -ne 'Full'){$arg+=' -SDNoDust'}
    $started=Get-Date
    $proc=Start-Process $editor -ArgumentList $arg -WindowStyle Hidden -PassThru
    if(!$proc.WaitForExit(240000)){$proc.Kill();throw "$mode timeout"}
    $images=@(Get-ChildItem "$root/Saved/SDCapture/$mode" -Filter '*.png' | Where-Object LastWriteTime -ge $started)
    if($proc.ExitCode -or $images.Count -ne 90 -or !(Select-String -Path $log -Pattern 'SD collapsed Wall') -or
        !(Select-String -Path $log -Pattern 'SD range cover=1 capsuleGap=1')){
        throw "$mode capture incomplete. See $log"
    }
    Write-Output "$mode 90 frames"
}
