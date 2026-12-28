"""Run a temporary, separately named loopback-only build. Never access production app data."""
import os, pathlib, tempfile, shutil, subprocess as sp, socket, struct, time, contextlib
base=pathlib.Path(__file__).resolve().parents[1]
adb=str(pathlib.Path(os.environ.get("ANDROID_HOME","D:/Android/sdk"))/"platform-tools/adb.exe")
pkg="cn.s5.voice.bgcheck"
def call(*args):
    return sp.check_output([adb,*args],encoding="utf8",errors="replace").strip()
def edit(path, *pairs):
    src=path.read_text(encoding="utf8")
    for a,b in pairs:
        assert a in src
        src=src.replace(a,b)
    path.write_text(src,encoding="utf8")
assert not call("shell","pm","list","packages",pkg)
with tempfile.TemporaryDirectory() as tmp,socket.socket() as server,contextlib.ExitStack() as cleanup:
    server.bind(("127.0.0.1",0));server.listen(1);server.settimeout(20)
    port=str(server.getsockname()[1])
    d=pathlib.Path(tmp)/"android"
    shutil.copytree(base/"android",d)
    edit(d/"AndroidManifest.xml",('package="cn.s5.voice"',f'package="{pkg}"'),
         ('android:name=".','android:name="cn.s5.voice.'),
         ('android:label="S5 语音"','android:label="S5 Link Test" android:testOnly="true"'))
    edit(d/"src/LinkService.java",('Network w=direct?ap.open():wifi();',''),('w.bindSocket(s);',''),
         ('"192.168.54.1",53515','"127.0.0.1",'+port))
    edit(d/"src/Main.java",('link.observer=Main.this::renderLink;lastClip=-1;renderLink();',
         '''link.observer=Main.this::renderLink;lastClip=-1;renderLink();
            if(!link.online)startLink(true);
            else if(link.clips==2)link.end("已断开");'''),
         ('online=l.online;','online=l.online;if(l.status.equals("已连接"))moveTaskToBack(true);'),
         ('stopAudio();super.onStop();','stopAudio();super.onStop();android.util.Log.i("S5BGCHECK","stopped-"+android.os.Process.myPid());'))
    sp.check_call(["pwsh","-NoProfile","-File",str(d/"build.ps1")],stdout=sp.DEVNULL)
    assert "Success" in call("install","-t",str(d.parent/"dist/S5Voice.apk"))
    cleanup.callback(call,"uninstall",pkg)
    call("reverse","--no-rebind","tcp:"+port,"tcp:"+port)
    cleanup.callback(call,"reverse","--remove","tcp:"+port)
    def launch():call("shell","am","start","-W","-n",pkg+"/cn.s5.voice.Main")
    launch()
    c,_=server.accept()
    with c:
        c.settimeout(8)
        def read(n):
            data=b""
            while len(data)<n:
                b=c.recv(n-len(data))
                if not b: raise EOFError()
                data+=b
            return data
        assert read(10).startswith(b"S5Q2")
        c.sendall(b"RDY2")
        time.sleep(2)
        pid=call("shell","pidof",pkg)
        assert pid and "stopped-"+pid in call("logcat","-d","-s","S5BGCHECK")
        state=call("shell","dumpsys","activity","services",pkg)
        assert "isForeground=true" in state and "startRequested=true" in state
        print("PASS Activity stopped, foreground service still active",flush=True)
        for seq in (1,2):
            for _ in range(2):
                c.sendall(b"PING");assert read(4)==b"PONG";time.sleep(4)
            c.sendall(b"S5V1"+struct.pack("<II",seq,32768)+bytes(32768))
            assert read(4)==b"ASK2"
            tag,num,n=struct.unpack("<4sIH",read(10))
            assert tag==b"ANS2" and seq==num and read(n).decode().startswith("本地测试")
            c.sendall(b"DONE")
            print("PASS background PING/PONG and local answer",seq,flush=True)
        time.sleep(.5)
        launch()
        assert c.recv(1)==b""
        time.sleep(.8)
        state=call("shell","dumpsys","activity","services",pkg)
        assert "isForeground=true" not in state
        print("PASS reattach, two clips retained in service state, explicit disconnect and foreground release")
