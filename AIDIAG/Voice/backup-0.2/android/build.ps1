param([string]$Sdk="D:\Android\sdk")
$ErrorActionPreference='Stop'
Set-Location $PSScriptRoot
$b=Join-Path $Sdk 'build-tools\28.0.3'
$j=Join-Path $Sdk 'platforms\android-28\android.jar'
$dest=Join-Path $PSScriptRoot '..\dist'
$work=Join-Path $env:TEMP ("s5voice-"+[Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Force -Path $dest,"$work\classes","$work\dex" | Out-Null
function Invoke-BuildTool($exe,[string[]]$params){
 & $exe @params
 if ($LASTEXITCODE -ne 0) {throw "Build failed $exe"}
}
Invoke-BuildTool javac (@('-encoding','UTF-8','-source','8','-target','8','-bootclasspath',"$j;$b\core-lambda-stubs.jar",'-d',"$work\classes") + @(Get-ChildItem src -Filter '*.java' -File | ForEach-Object FullName))
Invoke-BuildTool jar @('cf',"$work\app.jar",'-C',"$work\classes",'.')
Invoke-BuildTool java @('-cp',"$b\lib\d8.jar",'com.android.tools.r8.D8','--lib',$j,'--min-api','23','--output',"$work\dex","$work\app.jar")
Invoke-BuildTool "$b\aapt.exe" @('package','-f','-M','AndroidManifest.xml','-I',$j,'-F',"$work\app.apk")
Push-Location "$work\dex"
try { Invoke-BuildTool "$b\aapt.exe" @('add',"$work\app.apk",'classes.dex') } finally {Pop-Location}
Invoke-BuildTool "$b\zipalign.exe" @('-f','4',"$work\app.apk","$work\aligned.apk")
$ks=Join-Path $env:USERPROFILE '.android\s5voice-test.jks'
if(!(Test-Path $ks)){
 New-Item -ItemType Directory -Force -Path (Split-Path $ks) | Out-Null
 Invoke-BuildTool keytool @('-genkeypair','-keystore',$ks,'-alias','voice','-storepass','android','-keypass','android','-keyalg','RSA','-keysize','2048','-validity','3650','-dname','CN=S5 Voice Local Test')
}
Invoke-BuildTool java @('-jar',"$b\lib\apksigner.jar",'sign','--ks',$ks,'--ks-pass','pass:android','--out',"$dest\S5Voice.apk","$work\aligned.apk")
Invoke-BuildTool java @('-jar',"$b\lib\apksigner.jar",'verify','--verbose',"$dest\S5Voice.apk")
Invoke-BuildTool "$b\aapt.exe" @('dump','permissions',"$dest\S5Voice.apk")



