"""Run offline fixture checks against the matching build.ps1 -Dev APK via adb."""
import os, contextlib, pathlib, subprocess as sp, tempfile, uuid
base=pathlib.Path(__file__).resolve().parents[1]
sdk=pathlib.Path(os.environ.get("ANDROID_HOME","D:/Android/sdk"))
adb=str(sdk/"platform-tools/adb.exe")
api=str(sdk/"platforms/android-33/android.jar")
b=sdk/"build-tools/28.0.3"
folder='/data/local/tmp/s5voiceapi_'+uuid.uuid4().hex
check=sp.check_call
with tempfile.TemporaryDirectory() as d,contextlib.ExitStack() as stack:
    jar=str(pathlib.Path(d)/'test.jar')
    dex=str(pathlib.Path(d)/'test.zip')
    check(["javac","-encoding","UTF-8","-source","8","-target","8","-bootclasspath",api+";"+str(b/"core-lambda-stubs.jar"),"-d",d,*map(str,(base/"android/src").glob("*.java")),str(base/"tests/ApiTest.java")])
    check(["jar","cf",jar,"-C",d,"cn/s5/voice/ApiTest.class"])
    check(["java","-cp",str(b/"lib/d8.jar"),"com.android.tools.r8.D8","--lib",api,"--min-api","26","--output",dex,jar])
    check([adb,"shell","mkdir",folder])
    stack.callback(sp.call,[adb,"shell","rmdir",folder])
    stack.callback(sp.call,[adb,"shell","rm","-f",folder+"/test.zip",folder+"/test.apk",folder+"/dummy.wav"])
    check([adb,"push",dex,folder+"/test.zip"])
    check([adb,"push",str(base.parents[1]/"build/S5Voice-dev.apk"),folder+"/test.apk"])
    check([adb,"shell","chmod","444",folder+"/test.zip",folder+"/test.apk"])
    check([adb,"shell","CLASSPATH="+folder+"/test.zip:"+folder+"/test.apk","app_process","/system/bin","cn.s5.voice.ApiTest",folder])
