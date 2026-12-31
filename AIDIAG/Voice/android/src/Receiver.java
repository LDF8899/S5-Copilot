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
        default void picture(byte[] y)throws IOException {throw new IOException("未启用单张预览");}
        default void meter(String json) throws IOException {throw new IOException("未启用测光");}
        default void snapshot(String json,int id,int bytes){}
    }
    public interface Assistant {
        default boolean playbackEnabled(){return false;}
        default void playbackStarted(){}
        default Reply review(File wav,byte[] image)throws IOException{
            throw new IOException("未启用回放点评");
        }
        default void voiceStarted() throws IOException {}
        Reply ask(File wav, String context) throws IOException;
        void delivered(Reply reply);
        byte[] speech(String text) throws IOException;
    }
    public static final class Reply {
        final boolean error;
        final String text;
        Reply(boolean failed,String message){error=failed;text=message;}
    }
    static byte[] display(String text) {
        StringBuilder out=new StringBuilder(90);
        boolean space=false;
        for(int i=0;i<text.length();i++){
            char c=text.charAt(i);
            if(Character.isWhitespace(c)){space=out.length()>0;continue;}
            if(Character.isSurrogate(c)||Character.isISOControl(c)||
               Character.getType(c)==Character.FORMAT||c=='*'||c=='`')continue;
            if(space){out.append(' ');space=false;}
            out.append(c);
            if(out.length()>90){out.setLength(89);out.append('…');break;}
        }
        return (out.length()>0?out.toString():"请查看手机上的回答").getBytes(StandardCharsets.UTF_8);
    }
    static void put(OutputStream out,String text) throws IOException {
        out.write(text.getBytes(StandardCharsets.US_ASCII));
        out.flush();
    }
    static String word(DataInputStream in) throws IOException {
        byte[] w=new byte[4]; in.readFully(w);
        return new String(w, StandardCharsets.US_ASCII);
    }
    static void sendReply(OutputStream out,int id,Reply answer)throws IOException{
        byte[] body=display(answer.text);
        ByteBuffer frame=ByteBuffer.allocate(10+body.length).order(ByteOrder.LITTLE_ENDIAN);
        frame.put((answer.error?"ERR2":"ANS2").getBytes(StandardCharsets.US_ASCII));
        frame.putInt(id).putShort((short)body.length).put(body);
        out.write(frame.array());out.flush();
    }
    static byte[] wav(int length) {
        ByteBuffer h=ByteBuffer.allocate(44).order(ByteOrder.LITTLE_ENDIAN);
        h.putInt(0x46464952).putInt(length+36).putInt(0x45564157).putInt(0x20746d66);
        h.putInt(16).putShort((short)1).putShort((short)1).putInt(48000).putInt(96000);
        h.putShort((short)2).putShort((short)16).putInt(0x61746164).putInt(length);
        return h.array();
    }
    public static void receive(Socket sock, File directory, String code, Events events) throws IOException {
        receive(sock,directory,code,events,null);
    }
    public static void receive(Socket sock, File directory, String code, Events events, Assistant assistant) throws IOException {
        receive(sock,directory,code,events,assistant,false,false);
    }
    public static void receive(Socket sock, File directory, String code, Events events, Assistant assistant, boolean meter,boolean automatic) throws IOException {
        receive(sock,directory,code,events,assistant,meter,automatic,false);
    }
    static String meterHello(boolean automatic,boolean testImg2){
        // v5 enables a synchronous camera SD scan on the UI scheduler. Host fixtures only.
        return testImg2?(automatic?"S5L5":"S5M5"):(automatic?"S5L4":"S5M4");
    }
    static void receive(Socket sock, File directory, String code, Events events, Assistant assistant, boolean meter,boolean automatic,boolean testImg2) throws IOException {
        if((automatic&&!meter)||(meter&&assistant==null))throw new IOException("测光模式错误");
        if(!code.matches("[0-9]{6}"))throw new IOException("配对码错误");
        sock.setTcpNoDelay(true);
        sock.setSoTimeout(65000);
        DataInputStream in=new DataInputStream(new BufferedInputStream(sock.getInputStream()));
        OutputStream out=sock.getOutputStream();
        boolean playback=meter&&!testImg2&&assistant.playbackEnabled();
        put(out,(playback?(automatic?"S5L6":"S5M6"):meter?meterHello(automatic,testImg2):assistant==null?"S5A3":"S5Q3")+code);
        events.event("check",0);
        if(!(assistant==null?"RDY1":"RDY2").equals(word(in))) throw new IOException("相机未确认");
        sock.setSoTimeout(30000);
        events.event("ready",0);
        int previous=0;
        String context="";
        byte[] buf=new byte[8192];
        while(true) {
            String tag=word(in);
            if("PING".equals(tag)) { put(out,"PONG");events.event("ping",0);continue; }
            if("PBR1".equals(tag)){
                if(!playback||!context.isEmpty())throw new IOException("未协商回放点评");
                assistant.playbackStarted();
                PlaybackPacket packet=PlaybackPacket.readBody(in);
                File tmp=null;
                try{
                    if(packet.token==previous)throw new IOException("重复的点评请求");
                    previous=packet.token;
                    tmp=File.createTempFile("review-", ".part", directory);
                    try(FileOutputStream file=new FileOutputStream(tmp)){
                        file.write(wav(packet.pcm.length));file.write(packet.pcm);
                    }
                    put(out,"ASK2");
                    Reply result=assistant.review(tmp,packet.image);
                    sendReply(out,previous,result);
                    if(!"DONE".equals(word(in)))throw new IOException("回放回答未确认");
                    assistant.delivered(result);
                    events.event("complete",0);
                }finally{
                    packet.discard();
                    if(tmp!=null&&tmp.exists()&&!tmp.delete())throw new IOException("无法清理点评录音");
                }
                continue;
            }
            if("IMG2".equals(tag)){
                int n=Integer.reverseBytes(in.readInt());
                if(!testImg2||!meter||!context.isEmpty()||n<56||n>12328)throw new IOException("预览格式错误");
                byte[] frame=new byte[n];in.readFully(frame);
                events.picture(frame);continue;
            }
            if("CTX1".equals(tag)||"DIA1".equals(tag)) {
                int n=Integer.reverseBytes(in.readInt());
                if(n<2 || n>2048 || !context.isEmpty()) throw new IOException("相机数据长度异常");
                byte[] raw=new byte[n]; in.readFully(raw);
                if("DIA1".equals(tag)){
                    if(!automatic)throw new IOException("未启用自动诊断");
                    events.meter(new String(raw,StandardCharsets.UTF_8));continue;
                }
                context=new String(raw, StandardCharsets.UTF_8);
                continue;
            }
            if(!"S5V1".equals(tag)) throw new IOException("传输格式错误");
            int id=Integer.reverseBytes(in.readInt()), bytes=Integer.reverseBytes(in.readInt());
            if(id==previous || bytes<32*512 || bytes>1152000 || bytes%512!=0)
                throw new IOException("录音长度或序号异常");
            if(assistant!=null)assistant.voiceStarted();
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
                events.snapshot(context,id,bytes);
                if(assistant==null) {put(out,"OKAY");context="";continue;}
                put(out,"ASK2");
                Reply answer=assistant.ask(target,context);
                context="";
                byte[] body=display(answer.text);
                sendReply(out,id,answer);
                events.event("reply",body.length);
                String decision=word(in);
                if(!"DONE".equals(decision)&&!"SAY2".equals(decision))throw new IOException("回答未确认");
                assistant.delivered(answer);
                if("SAY2".equals(decision)){
                    byte[] pcm=answer.error?new byte[0]:assistant.speech(new String(body,StandardCharsets.UTF_8));
                    events.event("speech",pcm.length);
                    int pos=0;
                    for(int part=0;;part++){
                        int length=part>=8?0:SpeechAudio.part(pcm,pos,part);
                        int blocks=(length+127)/128;
                        ByteBuffer chunk=ByteBuffer.allocate(10+blocks*128).order(ByteOrder.LITTLE_ENDIAN);
                        chunk.putInt(0x32584f56).putInt(id).putShort((short)blocks).put(pcm,pos,length);
                        out.write(chunk.array());out.flush();
                        String ack=word(in);
                        if("DONE".equals(ack))break;
                        if(length==0||!"NEXT".equals(ack))throw new IOException("朗读数据未确认");
                        pos=SpeechAudio.afterPause(pcm,pos+length);
                    }
                }
                events.event("complete",0);
            } finally { if(tmp.exists()) tmp.delete(); }
        }
    }
}
