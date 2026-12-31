package cn.s5.voice;
import java.io.*;
import java.nio.*;
import java.util.Arrays;

/** PB03 transport. Only enable with a matching camera capability and explicit consent. */
final class PlaybackPacket {
    final int token,generation,number;
    final byte[] image,pcm;
    private boolean answered;
    private PlaybackPacket(int t,int g,int n,byte[] p,byte[] a){
        token=t;generation=g;number=n;image=p;pcm=a;
    }
    static PlaybackPacket read(DataInputStream in)throws IOException{
        if(!"PBR1".equals(Receiver.word(in)))throw new IOException("非回放请求");
        return readBody(in);
    }
    static PlaybackPacket readBody(DataInputStream in)throws IOException{
        byte[] header=new byte[16];in.readFully(header);
        ByteBuffer h=ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN);
        int token=h.getInt(),generation=h.getInt(),size=h.getInt(),audio=h.getInt();
        if(token==0||generation==0||size<56||size>12328||audio<16384||audio>1152000||audio%512!=0)
            throw new IOException("回放请求长度或编号异常");
        byte[] frame=new byte[size];in.readFully(frame);
        ByteBuffer data=ByteBuffer.wrap(frame).order(ByteOrder.LITTLE_ENDIAN);
        int number=data.getInt(32);
        if(number<1000001||number>9999999||number%10000==0||data.getInt(36)!=1||
           data.getShort(40)!=(short)0xd8ff||data.getShort(size-2)!=(short)0xd9ff)
            throw new IOException("回放照片无效");
        byte[] pcm=new byte[audio];in.readFully(pcm);
        return new PlaybackPacket(token,generation,number,frame,pcm);
    }
    synchronized byte[] answer(int activeToken,int activeGeneration,String text)throws IOException{
        if(answered||activeToken!=token||activeGeneration!=generation)throw new IOException("照片或提问已变化");
        byte[] body=Receiver.display(text);
        if(body.length==0||body.length>1024)throw new IOException("点评长度无效");
        answered=true;
        return ByteBuffer.allocate(12+body.length).order(ByteOrder.LITTLE_ENDIAN)
            .putInt(0x31414250).putInt(token).putInt(generation).put(body).array();
    }
    synchronized void discard(){answered=true;Arrays.fill(image,(byte)0);Arrays.fill(pcm,(byte)0);}
}
