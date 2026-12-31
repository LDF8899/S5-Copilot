"""Offline PB03 C -> Java -> C smoke test. No camera, phone or network."""
import pathlib, subprocess as sp, sys, tempfile
root=pathlib.Path(__file__).resolve().parents[1]
voice=root/'AIDIAG/Voice'
cmd=['build/playback_test','--packet']
if sys.platform=='win32':cmd=['wsl.exe','-d','Ubuntu','--',*cmd]
with tempfile.TemporaryDirectory() as d:
    sp.run(['javac','--release','8','-encoding','UTF-8','-d',d,
            *(voice/'android/src'/file for file in ['PlaybackPacket.java','Receiver.java','SpeechAudio.java']),
            voice/'tests/PlaybackPacketTest.java'],check=True)
    host=sp.Popen(cmd,cwd=root,stdin=sp.PIPE,stdout=sp.PIPE)
    try:
        sp.run(['java','-cp',d,'cn.s5.voice.PlaybackPacketTest'],stdin=host.stdout,
               stdout=host.stdin,timeout=12,check=True)
        host.stdin.close()
        if host.wait(timeout=5):raise RuntimeError('camera rejected response')
        print('PASS PB03 C -> Java -> C: synthetic IMG2 header, all 8192 mixed PCM samples, stale/duplicate rejection')
    finally:
        if host.poll() is None:host.kill();host.wait()
