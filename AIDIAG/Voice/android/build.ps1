param([string]$Sdk=$env:ANDROID_HOME,[switch]$Dev,[switch]$Field,[switch]$Trial)
if($Trial){$Field=$true}
if($Field){$Dev=$true}
$ErrorActionPreference='Stop'
if(!$Sdk){$Sdk=if(Test-Path "$env:LOCALAPPDATA\Android\Sdk\platforms\android-33\android.jar"){"$env:LOCALAPPDATA\Android\Sdk"}else{"D:\Android\sdk"}}
Set-Location $PSScriptRoot
$b=Join-Path $Sdk 'build-tools\28.0.3'
$j=Join-Path $Sdk 'platforms\android-33\android.jar'
$dest=Join-Path $PSScriptRoot '..\dist'
if($Dev){$dest=Join-Path $PSScriptRoot '..\..\..\build'}
$apk=if($Dev){"$dest\S5Voice-dev.apk"}else{"$dest\S5Voice.apk"}
if($Field){$apk="$dest\Lumi-field.apk"}
if($Trial){$apk="$dest\Lumi-trial.apk"}
$work=Join-Path $env:TEMP ("s5voice-"+[Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $dest,"$work\classes","$work\dex" | Out-Null
function Invoke-BuildTool($exe,[string[]]$params){
 & $exe @params
 if ($LASTEXITCODE -ne 0) {throw "Build failed $exe"}
}
Invoke-BuildTool javac (@('-encoding','UTF-8','-source','8','-target','8','-bootclasspath',"$j;$b\core-lambda-stubs.jar",'-d',"$work\classes") + @(Get-ChildItem src -Filter '*.java' -File | ForEach-Object FullName))
Invoke-BuildTool jar @('cf',"$work\app.jar",'-C',"$work\classes",'.')
Invoke-BuildTool java @('-cp',"$b\lib\d8.jar",'com.android.tools.r8.D8','--lib',$j,'--min-api','23','--output',"$work\dex","$work\app.jar")
$manifest='AndroidManifest.xml'
if($Dev){
    $xml=Get-Content -LiteralPath $manifest -Raw -Encoding UTF8
    $xml=$xml.Replace('package="cn.s5.voice"','package="cn.s5.voice.dev"').Replace('android:name=".','android:name="cn.s5.voice.').Replace('android:label="S5 语音"','android:label="S5 语音 Dev"')
    if(!$xml.Contains('package="cn.s5.voice.dev"')){throw "Invalid development package"}
    if($Field){
        $xml=$xml.Replace('package="cn.s5.voice.dev"','package="cn.s5.voice.lumi"').Replace('android:label="S5 语音 Dev"','android:label="噜咪"')
        $xml=$xml.Replace('android:versionCode="4"','android:versionCode="13"').Replace('android:versionName="0.4"','android:versionName="0.7.6"')
        if($Trial){
            $xml=$xml.Replace('package="cn.s5.voice.lumi"','package="cn.s5.voice.lumi.trial"').Replace('android:label="噜咪"','android:label="噜咪体验版"')
        }
    }
    $manifest="$work\AndroidManifest.xml"
    [IO.File]::WriteAllText($manifest,$xml,[Text.UTF8Encoding]::new($false))
}
Invoke-BuildTool "$b\aapt.exe" @('package','-f','-M',$manifest,'-S','res','-I',$j,'-F',"$work\app.apk")
Push-Location "$work\dex"
try { Invoke-BuildTool "$b\aapt.exe" @('add',"$work\app.apk",'classes.dex') } finally {Pop-Location}
Invoke-BuildTool "$b\zipalign.exe" @('-f','4',"$work\app.apk","$work\aligned.apk")
$ks=Join-Path $env:USERPROFILE '.android\s5voice-test.jks'
if($Dev){$ks=Join-Path $env:USERPROFILE '.android\s5voice-dev.jks'}
if(!(Test-Path $ks)){
 New-Item -ItemType Directory -Force -Path (Split-Path $ks) | Out-Null
 Invoke-BuildTool keytool @('-genkeypair','-keystore',$ks,'-alias','voice','-storepass','android','-keypass','android','-keyalg','RSA','-keysize','2048','-validity','3650','-dname','CN=S5 Voice Local Test')
}
Invoke-BuildTool java @('-jar',"$b\lib\apksigner.jar",'sign','--ks',$ks,'--ks-pass','pass:android','--out',$apk,"$work\aligned.apk")
Invoke-BuildTool java @('-jar',"$b\lib\apksigner.jar",'verify','--verbose',$apk)
Invoke-BuildTool "$b\aapt.exe" @('dump','permissions',$apk)
Write-Host "APK: $apk"



