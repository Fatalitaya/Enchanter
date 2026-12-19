$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$id = (Get-Content "$root/Enchanter.uproject" -Raw | ConvertFrom-Json).EngineAssociation
$engine = (Get-ItemProperty 'HKCU:\Software\Epic Games\Unreal Engine\Builds').$id
$failed = @()
foreach ($mode in 'Server','Development','Shipping') {
    $target = if ($mode -eq 'Server') { 'EnchanterServer' } else { 'Enchanter' }
    $config = if ($mode -eq 'Shipping') { 'Shipping' } else { 'Development' }
    $files = Get-ChildItem "$root/Plugins/StrataDestruction/Source" -Recurse -Filter '*.cpp' |
        Where-Object { $_.FullName -notmatch 'SDEditor|\.spec\.' -and ($mode -ne 'Server' -or $_.FullName -notmatch 'SDPresentation') } |
        ForEach-Object { "-SingleFile=$($_.FullName)" }
    $log = "$root/Saved/SDCompile$mode.txt"
    & "$engine/Engine/Build/BatchFiles/Build.bat" $target Win64 $config "-Project=$root/Enchanter.uproject" -WaitMutex @files > $log
    if ($LASTEXITCODE) { $failed += $mode }
    Get-Content $log -Tail 5
}
if ($failed.Count) { throw "Failed targets $failed" }