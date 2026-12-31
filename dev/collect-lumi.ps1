# Collect just the diagnostic files. No recordings, credentials, private app databases or media.
param([string]$Card="E:",[string]$Sdk=$env:ANDROID_HOME,[switch]$Trial)
$ErrorActionPreference='Stop'
if(!$Sdk){$Sdk=if(Test-Path 'C:\Android\sdk\platform-tools\adb.exe'){'C:\Android\sdk'}else{'D:\Android\sdk'}}
$adb=Join-Path $Sdk 'platform-tools\adb.exe'
$dir=Join-Path $PSScriptRoot ("..\.local\lumi-tests\" + (Get-Date -Format 'yyyyMMdd-HHmmss'))
New-Item -ItemType Directory -Path $dir | Out-Null
if($Card -notmatch '^[A-Za-z]:$'){throw "Pass a drive, e.g. -Card E:"}
$vol=Get-Volume -DriveLetter $Card.Substring(0,1) -ErrorAction SilentlyContinue
if($vol -and $vol.FileSystemLabel -eq 'LUMIX' -and (Test-Path -LiteralPath "$Card\S5_DK.LOG")){
    Copy-Item -LiteralPath "$Card\S5_DK.LOG" -Destination $dir
    if(Test-Path -LiteralPath "$Card\MODS\AIMIC.S5P"){
        (Get-FileHash -LiteralPath "$Card\MODS\AIMIC.S5P").Hash | Set-Content -LiteralPath "$dir\plugin.sha256"
    }
    Get-Content -LiteralPath "$dir\S5_DK.LOG" |Select-String '\[AIMIC\]'|Select-Object -Last 20|ForEach-Object Line
}else{ Write-Warning 'No LUMIX card log found.' }
if(Test-Path -LiteralPath $adb){
    $log='LUMI-060.jsonl'
    $package=if($Trial){'cn.s5.voice.lumi.trial'}else{'cn.s5.voice.lumi'}
    $folder="/sdcard/Android/data/$package/files"
    foreach($name in @("$log.1",$log)){
        & $adb shell test -f "$folder/$name"
        if($LASTEXITCODE -eq 0){
            & $adb pull "$folder/$name" "$dir\$name"
            if($LASTEXITCODE -eq 0){python -X utf8 "$PSScriptRoot\read-lumi-log.py" "$dir\$name"}
        }
    }
    if(!(Test-Path -LiteralPath "$dir\$log")){ Write-Warning 'No field log found. Use the export option after disconnecting.' }
}
Write-Host "Archive: $dir"
