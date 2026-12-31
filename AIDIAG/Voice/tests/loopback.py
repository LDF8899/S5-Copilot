"""Compile Receiver and relay the camera SDK's test stream to a loopback-only TCP socket."""
import os, socket,subprocess as sp, tempfile, struct, pathlib, sys, threading, contextlib, uuid
base=pathlib.Path(__file__).resolve().parents[1]
def android_client(stack, d, port):
    sdk=pathlib.Path(os.environ.get("ANDROID_HOME","D:/Android/sdk"))
    adb=str(sdk/'platform-tools/adb.exe')
    folder='/data/local/tmp/s5voicetest_'+uuid.uuid4().hex
    check=sp.check_call
    jar=str(pathlib.Path(d)/'test.jar')
    dex=str(pathlib.Path(d)/'test.zip')
    check(['jar','cf',jar,'-C',d,'cn'])
    check(['java','-cp',str(sdk/'build-tools/28.0.3/lib/d8.jar'),'com.android.tools.r8.D8',
           '--lib',str(sdk/'platforms/android-33/android.jar'),'--min-api','26','--output',dex,jar])
    check([adb,'shell','mkdir',folder])
    stack.callback(sp.call,[adb,'shell','rmdir',folder])
    check([adb,'push',dex,folder+'/test.zip'])
    stack.callback(sp.call,[adb,'shell','rm','-f',folder+'/test.zip',folder+'/last.wav'])
    check([adb,'shell','chmod','444',folder+'/test.zip'])
    check([adb,'reverse','--no-rebind','tcp:'+port,'tcp:'+port])
    stack.callback(sp.call,[adb,'reverse','--remove','tcp:'+port])
    return sp.Popen([adb,'shell','CLASSPATH='+folder+'/test.zip','app_process','/system/bin','cn.s5.voice.Client',port,folder]+mode)
if '--field' in sys.argv:
    print("29-step mode retired. Replaying automatic sampling instead.")
mode=['playback'] if '--playback' in sys.argv else ['auto'] if '--auto' in sys.argv or '--field' in sys.argv else ['manual'] if '--manual' in sys.argv else ['ai'] if '--ai' in sys.argv else []
if '--legacy-img2' in sys.argv and mode in (['auto'],['manual']): mode.append('img2')
with tempfile.TemporaryDirectory() as d,socket.socket() as s,contextlib.ExitStack() as stack:
    s.bind(("127.0.0.1",0));s.listen(1);s.settimeout(15)
    sp.run(["javac","--release","8","-encoding","UTF-8","-d",d,str(base/"android/src/Receiver.java"),str(base/"android/src/PlaybackPacket.java"),str(base/"android/src/SpeechAudio.java"),str(base/"tests/Client.java")],check=True)
    port=str(s.getsockname()[1])
    client=android_client(stack,d,port) if '--android' in sys.argv else sp.Popen(["java","-cp",d,"cn.s5.voice.Client",port,d]+mode)
    c,_=s.accept()
    with c:
        c.settimeout(45)
        cmd=["wsl.exe","-d","Ubuntu","--","bash","-c","exec ~/s5diag350/hostmic"] if sys.platform=="win32" else [str(pathlib.Path.home()/"s5diag350/hostmic")]
        if os.environ.get("S5_HOSTMIC"):
            cmd=[os.environ["S5_HOSTMIC"]]
            if sys.platform=="win32" and cmd[0].startswith("/"):
                cmd=["wsl.exe","-d",os.environ.get("S5_WSL_DISTRO","Ubuntu"),"--",*cmd]
        if mode==['playback']:
            cmd[-1]=str(pathlib.PurePosixPath(cmd[-1]).with_name('playback_test'))
            cmd.append('--runtime')
        host=sp.Popen(cmd,stdin=sp.PIPE,stdout=sp.PIPE,bufsize=0)
        def feed():
            try:
                while True:
                    b=c.recv(16)
                    if not b: break
                    host.stdin.write(b)
            except (OSError,ValueError): pass
            finally: host.stdin.close()
        t=threading.Thread(target=feed,daemon=True);t.start()
        try:
            while True:
                b=host.stdout.read(1501)
                if not b:break
                c.sendall(b)
            assert host.wait(timeout=10)==0
            if mode!=["playback"]: c.sendall(b"S5V1"+struct.pack("<II",3,65536)+b"partial")
            c.shutdown(socket.SHUT_WR)
            assert client.wait(timeout=8)==0
        finally:
            if host.poll() is None:host.kill()
            if client.poll() is None:client.kill()
