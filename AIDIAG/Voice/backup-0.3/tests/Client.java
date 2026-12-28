package cn.s5.voice;
import java.net.*;
import java.io.*;
import java.nio.file.*;
import java.util.Arrays;

public class Client {
    static int clips;
    public static void main(String[] args) throws Exception {
        File d=new File(args[1]);
        try(Socket s=new Socket("127.0.0.1",Integer.parseInt(args[0]))){
            try {
                Receiver.receive(s,d,"123456",new Receiver.Events(){
                    public void event(String s,int n){System.out.println(s+" "+n);}
                    public void saved(File file,int id,int n){
                        try{
                            byte[] b=Files.readAllBytes(file.toPath());
                            int wanted=(++clips==1?1500:2248)*512;
                            if(clips>2||id!=clips||n!=wanted||b.length!=44+n||
                                !Arrays.equals(Arrays.copyOf(b,44),Receiver.wav(n)))throw new AssertionError();
                            for(int i=0;i<n/2;i++){
                                int sample=(short)((b[44+2*i]&255)|(b[45+2*i]<<8));
                                if(sample!=i%30000-15000)throw new AssertionError("sample "+i);
                            }
                            System.out.println("PASS clip "+id+" ("+n+" bytes)");
                        }catch(Exception ex){throw new RuntimeException(ex);}
                    }
                },args.length==3?new Receiver.Assistant(){
                    public byte[] speech(String text) {
                        byte[] data=new byte[345600];
                        for(int k=0;k<data.length;k+=2){data[k]=100;data[k+1]=3;}
                        byte[] out=SpeechAudio.convert(data,24000,1,0,data.length);
                        if(out.length!=691200)throw new AssertionError();
                        return out;
                    }
                    public Receiver.Reply ask(File file){
                        if(clips==2)return new Receiver.Reply(true,"网络暂不可用");
                        StringBuilder b=new StringBuilder("建议\n  快门 1/250 秒。");
                        for(int i=0;i<100;i++)b.append('光');
                        return new Receiver.Reply(false,b.toString());
                    }
                    public void delivered(Receiver.Reply answer){
                        System.out.println("PASS returned "+(answer.error?"error":"answer")+" acknowledged by camera code");
                    }
                }:null);
            }catch(EOFException expected){}
        }
        if(clips!=2 || new File(d,"last.wav").length()!=2248*512+44 ||
           d.listFiles((dir,name)->name.endsWith(".part")).length!=0)throw new AssertionError();
        System.out.println("PASS incomplete third frame kept second file intact");
    }
}
