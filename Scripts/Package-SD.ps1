param(
    [ValidateSet('Development','Shipping','Server')][string[]]$Targets=@('Development','Shipping','Server'),
    [switch]$SkipBuild,
    [switch]$Minimal
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$project=Join-Path $root 'Enchanter.uproject'
$id=(Get-Content $project -Raw | ConvertFrom-Json).EngineAssociation
$engine=Join-Path (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id 'Engine'
$maps='/Game/Maps/SD_M0'
if (!$Minimal) {
    $maps=(Get-ChildItem "$root/Content/Maps/SD_*.umap" | ForEach-Object { '/Game/Maps/'+$_.BaseName }) -join '+'
    $maps+='+/Game/Enchanter/Lvl_Test'
}
foreach($target in $Targets) {
    $server=$target -eq 'Server'
    $dir=Join-Path $root "Saved/SDPackages/$target"
    $options=@('BuildCookRun',"-project=$project",'-noP4','-unattended','-utf8output','-skipbuildeditor',
        '-platform=Win64','-cook',"-map=$maps",'-stage','-pak','-archive',"-archivedirectory=$dir",'-nozenstore','-nocompileeditor')
    if(!$SkipBuild){$options+='-build'}
    elseif(Test-Path "$engine/Binaries/DotNET/AutomationTool/AutomationTool.dll"){
        $options+=@('-nocompileuat','-nocompile')
    }
    if($server){$options+=@('-server','-noclient','-serverplatform=Win64','-serverconfig=Development')}
    else {$options+="-clientconfig=$target"}
    & "$engine/Build/BatchFiles/RunUAT.bat" @options
    if($LASTEXITCODE){throw "UAT $target failed ($LASTEXITCODE)"}
    & "$PSScriptRoot/Test-SDPackage.ps1" -Target $target
}
