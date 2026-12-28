package cn.s5.voice;
import java.nio.*;
final class SpeechAudio {
    private static int u16(byte[] a,int i){return (a[i]&255)|((a[i+1]&255)<<8);}
    static byte[] wave(byte[] a){
        ByteBuffer b=ByteBuffer.wrap(a).order(ByteOrder.LITTLE_ENDIAN);
        if(a.length<44||b.getInt(0)!=0x46464952||b.getInt(8)!=0x45564157)
            throw new IllegalArgumentException();
        int channels=0,hz=0;
        for(int i=12;i<=a.length-8;){
            int id=b.getInt(i),size=b.getInt(i+4);i+=8;
            if(size<0||size>a.length-i)throw new IllegalArgumentException();
            if(id==0x20746d66&&size>=16&&u16(a,i)==1&&u16(a,i+14)==16){
                channels=u16(a,i+2);hz=b.getInt(i+4);
            }
            if(id==0x61746164)return convert(a,hz,channels,i,size);
            i+=size+(size&1);
        }
        throw new IllegalArgumentException();
    }
    static int sample(byte[] a,int i,int ch){
        int v=(short)u16(a,i);
        return ch==1?v:(v+(short)u16(a,i+2))/2;
    }
    static byte[] convert(byte[] a,int hz,int ch,int off,int size){
        if(hz<8000||hz>48000||(ch!=1&&ch!=2)||off<0||size<4||size>a.length-off||size%(2*ch)!=0)
            throw new IllegalArgumentException();
        int n=size/(2*ch), total=(int)Math.min(20*48000L,(long)n*48000/hz);
        byte[] out=new byte[total*2];
        for(int k=0;k<total;k++){
            long p=(long)k*hz;int i=(int)(p/48000),f=(int)(p%48000);
            int x=sample(a,off+i*2*ch,ch),y=sample(a,off+Math.min(i+1,n-1)*2*ch,ch);
            int v=(int)(((long)x*(48000-f)+(long)y*f)/48000);
            v=v*Math.min(240,Math.min(k,total-1-k))/240;
            out[2*k]=(byte)v;out[2*k+1]=(byte)(v>>8);
        }
        return out;
    }
    /* Seek a quiet gap between 2.55 and 2.97 seconds. */
    static int part(byte[] a,int pos){
        if(a.length-pos<=288000)return a.length-pos;
        int best=281600,min=Integer.MAX_VALUE;
        for(int cut=285696;cut>=244864;cut-=512){
            int level=0;
            for(int j=cut-256;j<cut+256;j+=2)level+=Math.abs((short)u16(a,pos+j));
            if(level<min){best=cut;min=level;}
        }
        return best;
    }
}
