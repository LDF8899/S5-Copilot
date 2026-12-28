package cn.s5.voice;

import java.io.*;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.net.Socket;

/** Shared by the Android app and host integration test. No microphone permissions. */
public final class Receiver {
    static synchronized void commit(File tmp, File target) throws IOException {
        if(tmp.renameTo(target)) return; // atomic replacement on Android
        // Windows test JVM refuses replacement if the filename already exists.
        File old=new File(target.getParentFile(),"previous.wav");
        if(!target.exists() || old.exists() || !target.renameTo(old))
            throw new IOException("无法保存录音");
        if(!tmp.renameTo(target)) {
            if(!old.renameTo(target)) throw new IOException("上一条录音保存在 previous.wav");
            throw new IOException("无法替换录音");
        }
        if(!old.delete()) throw new IOException("无法清理上一条录音");
    }
    public interface Events {
        void event(String state, int size);
        void saved(File file, int id, int bytes);
    }
    static void put(OutputStream out,String text) throws IOException {
        out.write(text.getBytes(StandardCharsets.US_ASCII));
        out.flush();
    }
    static String word(DataInputStream in) throws IOException {
        byte[] w=new byte[4]; in.readFully(w);
        return new String(w, StandardCharsets.US_ASCII);
    }
    static byte[] wav(int length) {
        ByteBuffer h=ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN);
        h.putInt(0x46464952).putInt(length+36).putInt(0x45564157).putInt(0x20746d66);
        h.putInt(16).putShort((short)1).putShort((short)1).putInt(48000).putInt(96000);
        h.putShort((short)2).putShort((short)16).putInt(0x61746164).putInt(length);
        return h.array();
    }
    public static void receive(Socket sock, File directory, String code, Events events) throws IOException {
        if(!code.matches("[0-9]{6}")) throw new IOException("配对码错误");
        sock.setTcpNoDelay(true);
        sock.setSoTimeout(65000);
        DataInputStream in=new DataInputStream(new BufferedInputStream(sock.getInputStream()));
        OutputStream out=sock.getOutputStream();
        put(out,"S5AI"+code);
        events.event("check",0);
        if(!"RDY1".equals(word(in))) throw new IOException("相机未确认");
        sock.setSoTimeout(30000);
        events.event("ready",0);
        int previous=0;
        byte[] buf=new byte[8192];
        while(true) {
            String tag=word(in);
            if("PING".equals(tag)) { put(out,"PONG");continue; }
            if(!"S5V1".equals(tag)) throw new IOException("传输格式错误");
            int id=Integer.reverseBytes(in.readInt()), bytes=Integer.reverseBytes(in.readInt());
            if(id==previous || bytes<32*512 || bytes>1152000 || bytes%512!=0)
                throw new IOException("录音长度或序号异常");
            events.event("voice",bytes);
            File tmp=File.createTempFile("clip-", ".part", directory);
            try {
                try(FileOutputStream file=new FileOutputStream(tmp)) {
                    file.write(wav(bytes));
                    for(int left=bytes;left>0;) {
                        int n=Math.min(left,buf.length);
                        in.readFully(buf,0,n);
                        file.write(buf,0,n);
                        left-=n;
                    }
                    file.getFD().sync();
                }
                File target=new File(directory,"last.wav");
                commit(tmp,target);
                previous=id;
                events.saved(target,id,bytes);
                put(out,"OKAY");
            } finally { if(tmp.exists()) tmp.delete(); }
        }
    }
}
