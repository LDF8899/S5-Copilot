package cn.s5.voice;
import java.io.*;
import java.util.Arrays;

/** Pipe a synthetic request emitted by the C worker through the phone decoder. */
public final class PlaybackPacketTest {
    public static void main(String[] args)throws Exception{
        DataInputStream input=new DataInputStream(System.in);
        PlaybackPacket p=PlaybackPacket.read(input);
        if(p.number!=1200950||p.pcm.length!=16384||p.image.length!=56)throw new AssertionError();
        for(int i=0;i<p.pcm.length/2;i++){
            short value=(short)((p.pcm[2*i]&255)|(p.pcm[2*i+1]<<8));
            if(value!=i-15000)throw new AssertionError("mixed PCM "+i);
        }
        try{p.answer(p.token,p.generation+1,"old");throw new AssertionError();}catch(IOException ok){}
        byte[] reply=p.answer(p.token,p.generation,"OK");
        try{p.answer(p.token,p.generation,"repeat");throw new AssertionError();}catch(IOException ok){}
        p.discard();
        if(!Arrays.equals(p.image,new byte[56])||!Arrays.equals(p.pcm,new byte[16384]))throw new AssertionError();
        System.out.write(reply);System.out.flush();
    }
}
