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
                });
            }catch(EOFException expected){}
        }
        if(clips!=2 || new File(d,"last.wav").length()!=2248*512+44 ||
           d.listFiles((dir,name)->name.endsWith(".part")).length!=0)throw new AssertionError();
        System.out.println("PASS incomplete third frame kept second file intact");
    }
}
