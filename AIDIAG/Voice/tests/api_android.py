"""Run offline fixture checks against the matching build.ps1 -Dev APK via adb."""
import os, sys, contextlib, pathlib, subprocess as sp, tempfile, uuid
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
    stack.callback(sp.call,[adb,"shell","rm","-f",folder+"/test.zip",folder+"/test.apk",folder+"/dummy.wav",folder+"/dummy.wav.1",folder+"/meter.jsonl"])
    check([adb,"push",dex,folder+"/test.zip"])
    apk="Lumi-field.apk" if "--field" in sys.argv else "S5Voice-dev.apk"
    if "--trial" in sys.argv: apk="Lumi-trial.apk"
    check([adb,"push",str(base.parents[1]/"build"/apk),folder+"/test.apk"])
    check([adb,"shell","chmod","444",folder+"/test.zip",folder+"/test.apk"])
    extra=[]
    if "--meter" in sys.argv:
        import json
        source=pathlib.Path(sys.argv[sys.argv.index("--meter")+1])
        data={}
        for line in source.read_text(encoding="utf-8-sig").splitlines():
            row=json.loads(line)
            if row["type"]=="sample" and 9<=row["index"]<=14:
                data[row["index"]]={k:row["ctx"][k] for k in ("z","tvx","av","isox","prog","st","wm","fps","af")}
        fixture=pathlib.Path(d)/"meter.jsonl"
        fixture.write_text("".join(json.dumps(data[i])+"\n" for i in range(9,15)),encoding="utf8")
        extra=[folder+"/meter.jsonl"]
        check([adb,"push",str(fixture),extra[0]])
    check([adb,"shell","CLASSPATH="+folder+"/test.zip:"+folder+"/test.apk","app_process","/system/bin","cn.s5.voice.ApiTest",folder]+extra)
