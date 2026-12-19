param([ValidateSet('Development','Shipping','Server')][string]$Target='Development')
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$server=$Target -eq 'Server'
$dir=Join-Path $root "Saved/SDPackages/$Target"
$folder=if($server){'WindowsServer'}else{'Windows'}
$app=if($server){'EnchanterServer.exe'}elseif($target -eq 'Shipping'){'Enchanter-Win64-Shipping.exe'}else{'Enchanter.exe'}
$binary=Join-Path $dir "$folder/Enchanter/Binaries/Win64/$app"
$log=Join-Path $root "Saved/Logs/SDPackage-$target.log"
$userDir=Join-Path $dir ("Probe-"+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $userDir | Out-Null
if ($target -eq 'Shipping') {
    # Shipping ignores the positional URL. Scope the boot map to the disposable test profile.
    $ini=Join-Path $userDir 'Saved/Config/Windows'
    New-Item -ItemType Directory -Path $ini | Out-Null
    @('[/Script/EngineSettings.GameMapsSettings]','GameDefaultMap=/Game/Maps/SD_M0') |
        Set-Content -Encoding Ascii -LiteralPath (Join-Path $ini 'Engine.ini')
}
$run=Start-Process -FilePath $binary -ArgumentList ('/Game/Maps/SD_M0 -SDExitAfterProbe -unattended -nullrhi -nosound -abslog="{0}" -UserDir="{1}"' -f $log,$userDir) -PassThru -WindowStyle Hidden
if(!$run.WaitForExit(180000)){$run.Kill();throw "$target M0 timed out"}
if($run.ExitCode){throw "$target M0 failed ($($run.ExitCode))"}
$receipt=@(Get-ChildItem -LiteralPath $userDir -Filter SDM0.txt -Recurse)
if($receipt.Count -ne 1 -or !(Select-String -LiteralPath $receipt[0].FullName -Pattern '^rev=2 center=-90\.00cm .*tiles=1 hash=81701159$')){
    throw "Missing or invalid M0 probe in $userDir"
}
Get-Content -LiteralPath $receipt[0].FullName
if($target -ne 'Shipping' -and !(Select-String -Path $log -Pattern 'SD M0 rev=2 center=-90.00cm')){throw "Failed M0 $target collision check"}
Write-Output "$target M0 process passed"
